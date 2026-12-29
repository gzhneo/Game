/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlCursorFile.cpp -- see SdlCursorFile.h.

#include "SdlDevice/GameClient/SdlCursorFile.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>

namespace SdlDevice
{

namespace
{
	constexpr int MAX_CURSOR_SIZE = 256;
	constexpr std::size_t MAX_STEPS = 1024;
	constexpr std::uint32_t DEFAULT_JIFFIES = 10;	// of 1/60 s, if the file names no rate

	std::uint32_t read16(const std::uint8_t *p)
	{
		return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8;
	}

	std::uint32_t read32(const std::uint8_t *p)
	{
		return read16(p) | read16(p + 2) << 16;
	}

	bool decodePng(const std::uint8_t *data, std::size_t size, CursorFrame &frame)
	{
		SDL_Surface *loaded = SDL_LoadPNG_IO(SDL_IOFromConstMem(data, size), true);
		if (loaded == nullptr)
			return false;
		SDL_Surface *rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
		SDL_DestroySurface(loaded);
		if (rgba == nullptr)
			return false;
		const bool fits = rgba->w > 0 && rgba->h > 0 && rgba->w <= MAX_CURSOR_SIZE && rgba->h <= MAX_CURSOR_SIZE;
		if (fits)
		{
			frame.width = rgba->w;
			frame.height = rgba->h;
			const std::size_t row = static_cast<std::size_t>(rgba->w) * 4;
			frame.rgba.resize(row * static_cast<std::size_t>(rgba->h));
			for (int y = 0; y < rgba->h; ++y)
				std::memcpy(frame.rgba.data() + row * static_cast<std::size_t>(y),
					static_cast<const std::uint8_t *>(rgba->pixels) + static_cast<std::size_t>(y) * static_cast<std::size_t>(rgba->pitch), row);
		}
		SDL_DestroySurface(rgba);
		return fits;
	}

	// A device independent bitmap of an icon: header, palette, color rows (bottom first), 1 bit mask.
	bool decodeBitmap(const std::uint8_t *data, std::size_t size, CursorFrame &frame)
	{
		if (size < 40)
			return false;
		const std::uint32_t header = read32(data);
		const std::int32_t width = static_cast<std::int32_t>(read32(data + 4));
		const std::int32_t height = static_cast<std::int32_t>(read32(data + 8)) / 2;	// color and mask
		const std::uint32_t bits = read16(data + 14);
		const std::uint32_t compression = read32(data + 16);
		if (header < 40 || header > size || width <= 0 || height <= 0 || width > MAX_CURSOR_SIZE || height > MAX_CURSOR_SIZE
			|| compression != 0 || (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32))
			return false;

		std::uint32_t colors = 0;
		if (bits <= 8)
		{
			colors = read32(data + 32);
			if (colors == 0 || colors > (1u << bits))
				colors = 1u << bits;
		}
		const std::size_t palette = header;
		const std::size_t pixels = palette + static_cast<std::size_t>(colors) * 4;
		const std::size_t columns = static_cast<std::size_t>(width);
		const std::size_t rows = static_cast<std::size_t>(height);
		const std::size_t stride = (columns * bits + 31) / 32 * 4;
		const std::size_t maskStride = (columns + 31) / 32 * 4;
		const std::size_t mask = pixels + stride * rows;
		if (mask > size)
			return false;
		const bool hasMask = mask + maskStride * rows <= size;

		frame.width = width;
		frame.height = height;
		frame.rgba.assign(columns * rows * 4, 0);
		bool anyAlpha = false;
		for (std::size_t y = 0; y < rows; ++y)
		{
			const std::uint8_t *row = data + pixels + stride * (rows - 1 - y);
			for (std::size_t x = 0; x < columns; ++x)
			{
				std::uint8_t *out = frame.rgba.data() + (y * columns + x) * 4;
				const std::uint8_t *color = nullptr;
				if (bits == 32 || bits == 24)
					color = row + x * (bits / 8);
				else
				{
					const std::size_t perByte = 8 / bits;
					const unsigned int shift = static_cast<unsigned int>((perByte - 1 - x % perByte) * bits);
					const unsigned int index = (static_cast<unsigned int>(row[x / perByte]) >> shift) & ((1u << bits) - 1u);
					if (index >= colors)
						return false;
					color = data + palette + static_cast<std::size_t>(index) * 4;
				}
				out[0] = color[2];	// stored as blue, green, red
				out[1] = color[1];
				out[2] = color[0];
				out[3] = bits == 32 ? color[3] : 255;
				anyAlpha = anyAlpha || (bits == 32 && color[3] != 0);
			}
		}
		// Without an alpha channel the mask says what is transparent. Inverting pixels (mask and color
		// set) have no equivalent here and are drawn opaque.
		if (bits != 32 || !anyAlpha)
		{
			for (std::size_t y = 0; y < rows; ++y)
			{
				const std::uint8_t *row = hasMask ? data + mask + maskStride * (rows - 1 - y) : nullptr;
				for (std::size_t x = 0; x < columns; ++x)
				{
					std::uint8_t *out = frame.rgba.data() + (y * columns + x) * 4;
					const bool masked = row != nullptr && (row[x / 8] & (0x80u >> (x % 8))) != 0;
					const bool black = out[0] == 0 && out[1] == 0 && out[2] == 0;
					out[3] = masked && black ? 0 : 255;
				}
			}
		}
		return true;
	}

	// One .cur or .ico file: the image closest to the wanted size.
	bool decodeIcon(const std::uint8_t *data, std::size_t size, int wantedSize, CursorFrame &frame)
	{
		if (size < 6 || read16(data) != 0)
			return false;
		const std::uint32_t type = read16(data + 2);
		const std::uint32_t count = read16(data + 4);
		if ((type != 1 && type != 2) || count == 0 || 6 + static_cast<std::size_t>(count) * 16 > size)
			return false;

		const std::uint8_t *best = nullptr;
		int bestScore = 0;
		for (std::uint32_t i = 0; i < count; ++i)
		{
			const std::uint8_t *entry = data + 6 + static_cast<std::size_t>(i) * 16;
			const int width = entry[0] != 0 ? entry[0] : MAX_CURSOR_SIZE;
			// larger images scale down better than smaller ones scale up; for equal sizes the later
			// entry wins, which by convention has more colors
			const int score = width >= wantedSize ? width - wantedSize : 1000 + wantedSize - width;
			if (best == nullptr || score <= bestScore)
			{
				best = entry;
				bestScore = score;
			}
		}
		const std::size_t length = read32(best + 8);
		const std::size_t offset = read32(best + 12);
		if (offset > size || length > size - offset || length < 8)
			return false;
		const std::uint8_t *image = data + offset;
		static const std::uint8_t pngMagic[4] = { 0x89, 'P', 'N', 'G' };
		if (!(std::memcmp(image, pngMagic, 4) == 0 ? decodePng(image, length, frame) : decodeBitmap(image, length, frame)))
			return false;
		// icons (type 1) have no hot spot
		frame.hotX = type == 2 ? static_cast<int>(read16(best + 4)) : 0;
		frame.hotY = type == 2 ? static_cast<int>(read16(best + 6)) : 0;
		if (frame.hotX >= frame.width)
			frame.hotX = frame.width - 1;
		if (frame.hotY >= frame.height)
			frame.hotY = frame.height - 1;
		return true;
	}

	struct AniData
	{
		std::vector<CursorFrame> images;
		std::vector<std::uint32_t> rates;
		std::vector<std::uint32_t> sequence;
		std::uint32_t steps = 0;
		std::uint32_t jiffies = DEFAULT_JIFFIES;
	};

	bool readChunks(const std::uint8_t *data, std::size_t size, int wantedSize, int depth, AniData &ani)
	{
		std::size_t at = 0;
		while (size - at >= 8)
		{
			const std::uint8_t *id = data + at;
			const std::size_t length = read32(data + at + 4);
			at += 8;
			if (length > size - at)
				return false;
			const std::uint8_t *body = data + at;
			if (std::memcmp(id, "anih", 4) == 0 && length >= 36)
			{
				ani.steps = read32(body + 8);
				const std::uint32_t jiffies = read32(body + 28);
				if (jiffies != 0)
					ani.jiffies = jiffies;
			}
			else if (std::memcmp(id, "rate", 4) == 0 || std::memcmp(id, "seq ", 4) == 0)
			{
				std::vector<std::uint32_t> &list = id[0] == 'r' ? ani.rates : ani.sequence;
				for (std::size_t i = 0; i + 4 <= length && list.size() < MAX_STEPS; i += 4)
					list.push_back(read32(body + i));
			}
			else if (std::memcmp(id, "LIST", 4) == 0 && length >= 4 && std::memcmp(body, "fram", 4) == 0 && depth == 0)
			{
				if (!readChunks(body + 4, length - 4, wantedSize, depth + 1, ani))
					return false;
			}
			else if (std::memcmp(id, "icon", 4) == 0 && ani.images.size() < MAX_STEPS)
			{
				CursorFrame frame;
				if (!decodeIcon(body, length, wantedSize, frame))
					return false;
				ani.images.push_back(std::move(frame));
			}
			const std::size_t padded = length + (length & 1);	// chunks start on even offsets
			at += padded < size - at ? padded : size - at;
		}
		return true;
	}
}

bool parseCursorFile(const void *data, std::size_t size, int wantedSize, std::vector<CursorFrame> &frames)
{
	frames.clear();
	const std::uint8_t *bytes = static_cast<const std::uint8_t *>(data);
	if (bytes == nullptr || size < 12)
		return false;
	if (std::memcmp(bytes, "RIFF", 4) != 0)
	{
		CursorFrame frame;
		if (!decodeIcon(bytes, size, wantedSize, frame))
			return false;
		frames.push_back(std::move(frame));
		return true;
	}
	if (std::memcmp(bytes + 8, "ACON", 4) != 0)
		return false;

	AniData ani;
	if (!readChunks(bytes + 12, size - 12, wantedSize, 0, ani) || ani.images.empty())
		return false;
	std::size_t steps = ani.steps != 0 ? ani.steps : ani.images.size();
	if (steps > MAX_STEPS)
		steps = MAX_STEPS;
	for (std::size_t step = 0; step < steps; ++step)
	{
		const std::size_t image = ani.sequence.empty() ? step
			: (step < ani.sequence.size() ? ani.sequence[step] : ani.images.size());
		if (image >= ani.images.size())
			break;
		CursorFrame frame = ani.images[image];
		const std::uint32_t jiffies = step < ani.rates.size() ? ani.rates[step] : ani.jiffies;
		const std::uint64_t ms = static_cast<std::uint64_t>(jiffies != 0 ? jiffies : 1) * 1000u / 60u;
		frame.durationMs = static_cast<std::uint32_t>(ms > 60000u ? 60000u : ms);
		frames.push_back(std::move(frame));
	}
	if (frames.size() == 1)
		frames[0].durationMs = 0;
	return !frames.empty();
}

SDL_Cursor *createCursor(const std::vector<CursorFrame> &frames, int pixels)
{
	if (frames.empty())
		return nullptr;
	std::vector<SDL_Surface *> surfaces;
	std::vector<SDL_CursorFrameInfo> infos;
	int hotX = frames[0].hotX;
	int hotY = frames[0].hotY;
	bool complete = true;
	for (const CursorFrame &frame : frames)
	{
		// all frames of an animated cursor have one size
		SDL_Surface *surface = SDL_CreateSurfaceFrom(frame.width, frame.height, SDL_PIXELFORMAT_RGBA32,
			const_cast<std::uint8_t *>(frame.rgba.data()), frame.width * 4);
		const int wanted = pixels > 0 ? pixels : frames[0].width;
		if (surface != nullptr && (frame.width != wanted || frame.height != wanted))
		{
			SDL_Surface *scaled = SDL_ScaleSurface(surface, wanted, wanted, SDL_SCALEMODE_LINEAR);
			SDL_DestroySurface(surface);
			surface = scaled;
		}
		if (surface == nullptr)
		{
			complete = false;
			break;
		}
		surfaces.push_back(surface);
		infos.push_back({ surface, frame.durationMs });
	}

	SDL_Cursor *cursor = nullptr;
	if (complete)
	{
		if (pixels > 0 && pixels != frames[0].width)
		{
			hotX = hotX * pixels / frames[0].width;
			hotY = hotY * pixels / frames[0].height;
		}
		cursor = infos.size() > 1
			? SDL_CreateAnimatedCursor(infos.data(), static_cast<int>(infos.size()), hotX, hotY)
			: SDL_CreateColorCursor(surfaces[0], hotX, hotY);
	}
	for (SDL_Surface *surface : surfaces)
		SDL_DestroySurface(surface);
	return cursor;
}

}	// namespace SdlDevice
