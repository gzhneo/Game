/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// LinuxRenderTests.cpp -----------------------------------------------------------------------------
//
// The renderer of the builds other than Windows, run for real and without game data: an SDL window,
// the Vulkan device layer (under a software rasteriser in the tests), the project's shaders compiled
// at run time with libdxcompiler.so, a texture from a TGA file, a textured triangle, a line of text,
// a change of the window size, and the images read back.
//
// Usage: LinuxRenderTests --driver x11|offscreen --shaders <Data/Shaders> --work <folder> [--font <name>]
// The work folder is created and filled (shaders, texture, images, shader cache under XDG_DATA_HOME).
// libdxcompiler.so must lie beside the program.
// ------------------------------------------------------------------------------------------------

#include "SdlDevice/Common/SdlAppWindow.h"
#include "SdlDevice/Common/SdlRenderWindow.h"

#include "WW3D2/Common/renderdevice.h"
#include "WW3D2/Common/renderwindow.h"
#include "assetmgr.h"
#include "render2d.h"
#include "render2dsentence.h"
#include "texture.h"
#include "ww3d.h"

#include <SDL3/SDL.h>

#include <vulkan/vulkan_core.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <string>
#include <vector>

extern HWND ApplicationHWnd;

namespace
{
int Checks = 0;
int Failures = 0;

void check(bool ok, const char *what)
{
	++Checks;
	if (!ok)
	{
		++Failures;
		std::printf("FAIL %s\n", what);
	}
}

struct Image
{
	int width = 0;
	int height = 0;
	std::vector<unsigned char> pixels;	// B G R, rows from the bottom as in the file
	// x, y from the top left
	const unsigned char *at(int x, int y) const { return &pixels[static_cast<size_t>(height - 1 - y) * stride() + static_cast<size_t>(x) * 3]; }
	size_t stride() const { return (static_cast<size_t>(width) * 3 + 3) / 4 * 4; }
};

bool readBmp(const std::string &path, Image &image)
{
	FILE *file = std::fopen(path.c_str(), "rb");
	if (file == nullptr)
		return false;
	unsigned char header[54];
	bool ok = std::fread(header, sizeof(header), 1, file) == 1 && header[0] == 'B' && header[1] == 'M';
	if (ok)
	{
		image.width = header[18] | header[19] << 8;
		image.height = header[22] | header[23] << 8;
		image.pixels.resize(image.stride() * static_cast<size_t>(image.height));
		ok = image.width > 0 && image.height > 0 && std::fread(image.pixels.data(), image.pixels.size(), 1, file) == 1;
	}
	std::fclose(file);
	return ok;
}

// The messages of the validation layer go to stderr; without the layer their absence would say nothing.
bool validationLayerInstalled()
{
	void *loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	if (loader == nullptr)
		return false;
	const auto enumerate = reinterpret_cast<PFN_vkEnumerateInstanceLayerProperties>(dlsym(loader, "vkEnumerateInstanceLayerProperties"));
	std::uint32_t count = 0;
	if (enumerate == nullptr || enumerate(&count, nullptr) != VK_SUCCESS)
		return false;
	std::vector<VkLayerProperties> layers(count);
	if (count == 0 || enumerate(&count, layers.data()) < 0)
		return false;
	for (const VkLayerProperties &layer : layers)
		if (std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0)
			return true;
	return false;
}

// 64 x 64, 32 bit, uncompressed: one colour.
bool writeTga(const char *path, unsigned char red, unsigned char green, unsigned char blue)
{
	FILE *file = std::fopen(path, "wb");
	if (file == nullptr)
		return false;
	unsigned char header[18] = {};
	header[2] = 2;
	header[12] = 64;
	header[14] = 64;
	header[16] = 32;
	header[17] = 8;
	bool ok = std::fwrite(header, sizeof(header), 1, file) == 1;
	const unsigned char pixel[4] = { blue, green, red, 255 };
	for (int i = 0; ok && i < 64 * 64; ++i)
		ok = std::fwrite(pixel, sizeof(pixel), 1, file) == 1;
	return std::fclose(file) == 0 && ok;
}

int countFiles(const std::string &folder, const char *suffix)
{
	int count = 0;
	std::error_code error;
	for (const auto &entry : std::filesystem::directory_iterator(folder, error))
		if (entry.path().extension() == suffix)
			++count;
	return count;
}

// One frame: a textured triangle in the left half, a line of text below it, on dark blue.
bool renderFrame(TextureClass *texture, Render2DSentenceClass &sentence, int width, int height, const char *bmp)
{
	Render2DClass::Set_Screen_Resolution(RectClass(0, 0, static_cast<float>(width), static_cast<float>(height)));
	Render2DClass triangle;
	triangle.Set_Coordinate_Range(RectClass(0, 0, static_cast<float>(width), static_cast<float>(height)));
	triangle.Set_Texture(texture);
	triangle.Add_Tri(Vector2(20, 20), Vector2(20, static_cast<float>(height) * 0.5f), Vector2(static_cast<float>(width) * 0.5f, 20),
		Vector2(0, 0), Vector2(0, 1), Vector2(1, 0), 0xFFFFFFFF);

	sentence.Reset();
	sentence.Build_Sentence(L"Text 123 WiW", nullptr, nullptr);
	sentence.Set_Location(Vector2(20, static_cast<float>(height) * 0.75f));
	sentence.Draw_Sentence(0xFFFFFFFF);

	// the first frame compiles the shaders and loads the texture, the second is read back
	for (int frame = 0; frame < 2; ++frame)
	{
		WW3D::Sync(static_cast<unsigned>(SDL_GetTicks()));
		if (WW3D::Begin_Render(true, true, Vector3(0.0f, 0.0f, 0.25f)) != WW3D_ERROR_OK)
			return false;
		triangle.Render();
		sentence.Render();
		if (frame == 1)
			RenderDevice::Request_Back_Buffer_Capture(bmp);
		if (WW3D::End_Render() != WW3D_ERROR_OK)
			return false;
		SDL_PumpEvents();
	}
	return true;
}

void checkImage(const std::string &bmp, int width, int height)
{
	Image image;
	if (!readBmp(bmp, image))
	{
		check(false, "image read back");
		return;
	}
	check(image.width == width && image.height == height, "image has the size of the window");
	if (image.width != width || image.height != height)
		return;
	const unsigned char *inside = image.at(width / 8, height / 8);
	check(inside[2] > 200 && inside[1] > 90 && inside[1] < 170 && inside[0] < 60, "triangle shows the texture's colour");
	const unsigned char *outside = image.at(width * 7 / 8, height / 8);
	check(outside[2] < 10 && outside[1] < 10 && outside[0] > 50 && outside[0] < 80, "background has the clear colour");
	int bright = 0;
	int lastColumn = 0;
	for (int y = height * 3 / 4; y < height * 3 / 4 + 40; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const unsigned char *pixel = image.at(x, y);
			if (pixel[0] > 180 && pixel[1] > 180 && pixel[2] > 180)
			{
				++bright;
				if (x > lastColumn)
					lastColumn = x;
			}
		}
	}
	std::printf("  %dx%d: %d bright text pixels up to column %d\n", width, height, bright, lastColumn);
	check(bright > 150, "text is drawn");
	check(lastColumn > 100 && lastColumn < 320, "text has the width of its characters");
}
}

int main(int argc, char **argv)
{
	std::string driver = "x11";
	std::string shaders;
	std::string work;
	std::string fontName = "Arial";
	for (int i = 1; i + 1 < argc; i += 2)
	{
		if (std::strcmp(argv[i], "--driver") == 0)
			driver = argv[i + 1];
		else if (std::strcmp(argv[i], "--shaders") == 0)
			shaders = argv[i + 1];
		else if (std::strcmp(argv[i], "--work") == 0)
			work = argv[i + 1];
		else if (std::strcmp(argv[i], "--font") == 0)
			fontName = argv[i + 1];
	}
	if (shaders.empty() || work.empty())
	{
		std::printf("usage: LinuxRenderTests --driver x11|offscreen --shaders <Data/Shaders> --work <folder>\n");
		return 2;
	}
	std::error_code error;
	std::filesystem::remove_all(work, error);
	std::filesystem::create_directories(work + "/data", error);
	shaders = std::filesystem::absolute(shaders).string();
	work = std::filesystem::absolute(work).string();
	std::filesystem::create_directory_symlink(shaders, work + "/shaders", error);
	std::filesystem::current_path(work, error);
	check(!error, "work folder");
	setenv("XDG_DATA_HOME", (work + "/data").c_str(), 1);
	// its messages reach stderr, where the caller of the test looks for them
	setenv("GZH_VULKAN_VALIDATION", "1", 1);
	check(writeTga("triangle.tga", 255, 128, 0), "texture written");
	check(validationLayerInstalled(), "validation layer installed (vulkan-validationlayers)");

	SDL_SetHint(SDL_HINT_VIDEO_DRIVER, driver.c_str());
	SdlDevice::WindowDesc desc;
	desc.title = "LinuxRenderTests";
	desc.width = 640;
	desc.height = 480;
	desc.vulkan = true;
	if (!SdlDevice::appWindow().create(desc))
	{
		std::printf("FAIL no window with Vulkan on the %s driver: %s\n", driver.c_str(), SDL_GetError());
		return 1;
	}
	ApplicationHWnd = reinterpret_cast<HWND>(SdlDevice::appWindow().handle());
	SdlDevice::installRenderWindow();

	RenderWindowSystem *windows = Render_Window_System();
	unsigned desktopWidth = 0;
	unsigned desktopHeight = 0;
	check(windows->Desktop_Size(&desktopWidth, &desktopHeight) && desktopWidth > 0, "desktop size");
	check(windows->Display_Mode_Count() > 0, "display modes");

	WW3DAssetManager *assets = new WW3DAssetManager;
	const bool initialised = WW3D::Init(ApplicationHWnd) == WW3D_ERROR_OK;
	check(initialised, "WW3D::Init");
	const bool device = initialised && WW3D::Set_Render_Device(0, 640, 480, 32, 1, true) == WW3D_ERROR_OK;
	check(device, "render device");
	if (device)
	{
		std::printf("  renderer: %s\n", RenderDevice::Get_Backend_Title());
		TextureClass *texture = assets->Get_Texture("triangle.tga", MIP_LEVELS_1);
		check(texture != nullptr, "texture");
		FontCharsClass *font = assets->Get_FontChars(fontName.c_str(), 24, true);
		check(font != nullptr, "font");
		if (texture != nullptr && font != nullptr)
		{
			std::printf("  font: cell height %d, W %d, i %d\n", font->Get_Char_Height(), font->Get_Char_Width(L'W'), font->Get_Char_Width(L'i'));
			check(font->Get_Char_Height() > 24 && font->Get_Char_Height() < 48, "cell height of a 24 point font");
			check(font->Get_Char_Width(L'W') > font->Get_Char_Width(L'i'), "character widths differ");
			{
				Render2DSentenceClass sentence;
				sentence.Set_Font(font);
				const std::string first = work + "/first.bmp";
				check(renderFrame(texture, sentence, 640, 480, first.c_str()), "first frames");
				checkImage(first, 640, 480);

				check(WW3D::Set_Device_Resolution(800, 600, 32, 1, true) == WW3D_ERROR_OK, "change to 800x600");
				unsigned width = 0;
				unsigned height = 0;
				check(windows->Client_Size(ApplicationHWnd, &width, &height) && width == 800 && height == 600, "window has 800x600 pixels");
				const std::string second = work + "/second.bmp";
				check(renderFrame(texture, sentence, 800, 600, second.c_str()), "frames after the change");
				checkImage(second, 800, 600);

				int x = 400;
				int y = 300;
				RenderDevice::Window_To_Render(x, y);
				check(x == 400 && y == 300, "window to render coordinates");
			}
		}
		REF_PTR_RELEASE(font);
		REF_PTR_RELEASE(texture);

		const unsigned char cursorPixels[16] = { 255, 255, 255, 255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255, 255 };
		void *cursor = windows->Create_Cursor(cursorPixels, 2, 2, 8, 0, 0);
		check(cursor != nullptr, "cursor");
		if (cursor != nullptr)
		{
			windows->Set_Cursor(cursor);
			windows->Set_Cursor(nullptr);
			windows->Destroy_Cursor(cursor);
		}

		char failures[512] = {};
		RenderDevice::Get_Shader_Failures(failures, sizeof(failures));
		check(failures[0] == 0, "no shader failed");
		if (failures[0] != 0)
			std::printf("  %s\n", failures);
		const int cached = countFiles(work + "/data/GZHNeo/ShaderCache", ".cso");
		std::printf("  shader cache: %d entries\n", cached);
		check(cached >= 2, "compiled shaders are in the cache of the user folder");
	}

	assets->Free_Assets();
	if (initialised)
		WW3D::Shutdown();
	delete assets;
	SdlDevice::appWindow().destroy();
	SDL_Quit();

	std::printf("LinuxRenderTests (%s): %d checks, %d failures\n", driver.c_str(), Checks, Failures);
	return Failures == 0 ? 0 : 1;
}
