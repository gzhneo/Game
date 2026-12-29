/*
**	Copyright (C) 2026 GZH Neo
**	Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
**	(Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
*/

// SdlDeviceTests.cpp -- tests of the SDL window package on the video driver given with --driver
// (dummy, offscreen, x11). On x11 real input and a real dialog are driven with xdotool.

#include <vulkan/vulkan.h>

#include <SDL3/SDL.h>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "GameClient/KeyDefs.h"
#include "GameClient/PosixWindowCalls.h"
#include "SdlDevice/Common/SdlAppWindow.h"
#include "SdlDevice/Common/SdlProgram.h"
#include "SdlDevice/Common/SdlSystem.h"
#include "SdlDevice/GameClient/SdlCursorFile.h"
#include "SdlDevice/GameClient/SdlEvents.h"
#include "SdlDevice/GameClient/SdlKeyQueue.h"
#include "SdlDevice/GameClient/SdlMouseQueue.h"
#include "SdlDevice/GameClient/SdlTextSession.h"

namespace
{

int s_checks = 0;
int s_failures = 0;

#define CHECK(condition) check((condition), #condition, __LINE__)

bool check(bool ok, const char *text, int line)
{
	++s_checks;
	if (!ok)
	{
		++s_failures;
		printf("FAIL line %d: %s\n", line, text);
	}
	return ok;
}

using SdlDevice::MouseKind;
using SdlDevice::MouseMessage;

// Collects what the events become, through the queues the engine's devices use.
struct Sink : SdlDevice::InputSink
{
	SdlDevice::MouseQueue mouseQueue;
	SdlDevice::KeyQueue keys;
	std::vector<std::uint32_t> text;
	std::vector<bool> focus;
	int closes = 0;
	int keymaps = 0;

	void mouse(const MouseMessage &message) override { mouseQueue.push(message); }
	void key(unsigned char dik, bool down) override { keys.key(dik, down); }
	void character(std::uint32_t codePoint) override { text.push_back(codePoint); }
	void focusChanged(bool focused) override { focus.push_back(focused); }
	void closeRequested() override { ++closes; }
	void keymapChanged() override { ++keymaps; }

	std::vector<MouseIO> mouseEvents()
	{
		std::vector<MouseIO> list;
		MouseMessage message;
		while (mouseQueue.pop(message))
		{
			MouseIO io = {};
			SdlDevice::MouseQueue::translate(message, 7, io);
			list.push_back(io);
		}
		return list;
	}

	std::vector<KeyboardIO> keyEvents()
	{
		std::vector<KeyboardIO> list;
		for (;;)
		{
			KeyboardIO io = {};
			keys.pop(io);
			if (io.key == KEY_NONE)
				return list;
			list.push_back(io);
		}
	}
};

void pushKey(SDL_Scancode scancode, bool down, SDL_Keymod mod = SDL_KMOD_NONE, bool repeat = false,
	SDL_Keycode key = SDLK_UNKNOWN)
{
	SDL_Event event = {};
	event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
	event.key.scancode = scancode;
	event.key.key = key != SDLK_UNKNOWN ? key : SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
	event.key.mod = mod;
	event.key.down = down;
	event.key.repeat = repeat;
	SDL_PushEvent(&event);
}

void pushText(const char *text)
{
	SDL_Event event = {};
	event.type = SDL_EVENT_TEXT_INPUT;
	event.text.text = text;
	SDL_PushEvent(&event);
}

void pushMotion(float x, float y, float dx = 0.0f, float dy = 0.0f)
{
	SDL_Event event = {};
	event.type = SDL_EVENT_MOUSE_MOTION;
	event.motion.x = x;
	event.motion.y = y;
	event.motion.xrel = dx;
	event.motion.yrel = dy;
	SDL_PushEvent(&event);
}

void pushButton(Uint8 button, bool down, float x, float y)
{
	SDL_Event event = {};
	event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	event.button.button = button;
	event.button.down = down;
	event.button.x = x;
	event.button.y = y;
	SDL_PushEvent(&event);
}

void pushWheel(float x, float y, float mouseX, float mouseY)
{
	SDL_Event event = {};
	event.type = SDL_EVENT_MOUSE_WHEEL;
	event.wheel.x = x;
	event.wheel.y = y;
	event.wheel.mouse_x = mouseX;
	event.wheel.mouse_y = mouseY;
	SDL_PushEvent(&event);
}

void pushSimple(Uint32 type)
{
	SDL_Event event = {};
	event.type = type;
	SDL_PushEvent(&event);
}

// Events of the window system itself (shown, focus, exposed) before a test step.
void settle(SdlDevice::EventTranslator &events)
{
	for (int i = 0; i < 10; ++i)
	{
		Sink ignored;
		events.pump(ignored);
		SDL_Delay(10);
	}
	events.reset();
}

void testKeys(SdlDevice::EventTranslator &events)
{
	Sink sink;
	pushKey(SDL_SCANCODE_A, true);
	pushKey(SDL_SCANCODE_A, true, SDL_KMOD_NONE, true);	// auto repeat
	pushKey(SDL_SCANCODE_A, false);
	pushKey(SDL_SCANCODE_UP, true);
	pushKey(SDL_SCANCODE_KP_ENTER, true);
	pushKey(SDL_SCANCODE_PRINTSCREEN, false);	// release without press
	pushKey(SDL_SCANCODE_B, false);				// release of a key that is not down
	events.pump(sink);
	const std::vector<KeyboardIO> keys = sink.keyEvents();
	if (CHECK(keys.size() == 6))
	{
		CHECK(keys[0].key == KEY_A && keys[0].state == KEY_STATE_DOWN);
		CHECK(keys[1].key == KEY_A && keys[1].state == KEY_STATE_UP);
		CHECK(keys[2].key == KEY_UP && keys[2].state == KEY_STATE_DOWN);
		CHECK(keys[3].key == KEY_KPENTER && keys[3].state == KEY_STATE_DOWN);
		CHECK(keys[4].key == KEY_SYSREQ && keys[4].state == KEY_STATE_DOWN);
		CHECK(keys[5].key == KEY_SYSREQ && keys[5].state == KEY_STATE_UP);
		CHECK(keys[0].sequence < keys[1].sequence);
	}
	CHECK(sink.text.size() == 1 && sink.text[0] == '\r');

	sink.keys.releaseAll();
	CHECK(sink.keyEvents().size() == 2);	// up and keypad enter

	// every engine key code maps back to the same physical key
	int mapped = 0;
	for (int code = 1; code < 256; ++code)
	{
		const SDL_Scancode scancode = SdlDevice::scancodeFromDik(static_cast<unsigned char>(code));
		if (scancode == SDL_SCANCODE_UNKNOWN)
			continue;
		++mapped;
		CHECK(SdlDevice::dikFromScancode(scancode) == code);
	}
	CHECK(mapped >= 100);
	CHECK(SdlDevice::dikFromScancode(SDL_SCANCODE_Q) == KEY_Q);
	CHECK(SdlDevice::dikFromScancode(SDL_SCANCODE_RALT) == KEY_RALT);
	CHECK(SdlDevice::dikFromScancode(SDL_SCANCODE_NONUSBACKSLASH) == KEY_102);
}

void testText(SdlDevice::EventTranslator &events)
{
	Sink sink;
	pushText("a\xC3\xA4\xF0\x9F\x98\x80");	// a, a umlaut, U+1F600
	events.pump(sink);
	CHECK(sink.text.size() == 3 && sink.text[0] == 'a' && sink.text[1] == 0xE4 && sink.text[2] == 0x1F600);

	sink.text.clear();
	pushKey(SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
	pushKey(SDL_SCANCODE_V, true, SDL_KMOD_LCTRL, false, SDLK_V);
	pushText("v");
	pushKey(SDL_SCANCODE_LCTRL, false);
	pushKey(SDL_SCANCODE_LALT, true, SDL_KMOD_LALT);
	pushText("x");
	pushKey(SDL_SCANCODE_LALT, false);
	pushKey(SDL_SCANCODE_RALT, true, SDL_KMOD_MODE);	// AltGr types
	pushText("@");
	pushKey(SDL_SCANCODE_RALT, false);
	events.pump(sink);
	CHECK(sink.text.size() == 2 && sink.text[0] == 0x16 && sink.text[1] == '@');
}

void testMouse(SdlDevice::EventTranslator &events);

// The text session fed by the events, as the game engine feeds its input manager.
struct TextSink : Sink
{
	SdlDevice::TextSession session;
	/// The preview while each character arrived.
	std::vector<std::wstring> previews;

	void character(std::uint32_t codePoint) override
	{
		Sink::character(codePoint);
		previews.push_back(session.composition());
	}
	void textEditing(const char *utf8, int start, int length) override { session.edit(utf8, start, length); }
	void textCandidates(const char *const *list, int count, int selected, bool horizontal) override
	{
		session.editCandidates(list, count, selected, horizontal);
	}
	bool composing() const override { return session.composing(); }
	void focusChanged(bool focused) override
	{
		Sink::focusChanged(focused);
		if (!focused)
			session.abort(SdlDevice::appWindow().handle());
	}
};

void pushEditing(const char *text, int start, int length = 0)
{
	SDL_Event event = {};
	event.type = SDL_EVENT_TEXT_EDITING;
	event.edit.text = text;
	event.edit.start = start;
	event.edit.length = length;
	SDL_PushEvent(&event);
}

void pushCandidates(const char *const *list, int count, int selected, bool horizontal)
{
	SDL_Event event = {};
	event.type = SDL_EVENT_TEXT_EDITING_CANDIDATES;
	event.edit_candidates.candidates = list;
	event.edit_candidates.num_candidates = count;
	event.edit_candidates.selected_candidate = selected;
	event.edit_candidates.horizontal = horizontal;
	SDL_PushEvent(&event);
}

void tapKey(SDL_Scancode scancode)
{
	pushKey(scancode, true);
	pushKey(scancode, false);
}

void testTextSession(SdlDevice::EventTranslator &events)
{
	SDL_Window *window = SdlDevice::appWindow().handle();
	const int first = 0;
	const int second = 0;
	TextSink sink;
	SdlDevice::TextSession &session = sink.session;
	settle(events);

	// text input runs with a field only; without one nothing is composed
	session.setTarget(window, nullptr, SdlDevice::TextFieldKind::Text);
	CHECK(!SDL_TextInputActive(window));
	session.edit("a", 1, 0);
	CHECK(!session.composing());
	session.setTarget(window, &first, SdlDevice::TextFieldKind::Text);
	CHECK(SDL_TextInputActive(window));

	// preview and cursor in code points, beyond the BMP too
	pushEditing("\xE4\xBD\xA0\xF0\xA0\x80\x80\xE5\xA5\xBD", 2);	// U+4F60 U+20000 U+597D
	events.pump(sink);
	CHECK(session.composing() && session.composition() == L"\x4F60\U00020000\x597D" && session.cursor() == 2);
	// X11 passes on only what the input method declined
	CHECK(session.holdsKeys() == (SDL_strcmp(SDL_GetCurrentVideoDriver(), "x11") != 0));
	pushEditing("abc", -1, -1);
	events.pump(sink);
	CHECK(session.composition() == L"abc" && session.cursor() == 3);
	pushEditing("abc", 99);
	events.pump(sink);
	CHECK(session.cursor() == 3);
	pushEditing("a\tb\x7F\xFF", 0);	// control characters are dropped, a broken byte is replaced
	events.pump(sink);
	CHECK(session.composition() == L"ab\xFFFD" && session.cursor() == 0);
	const std::string longText(5000, 'x');
	pushEditing(longText.c_str(), 5000);
	events.pump(sink);
	CHECK(session.composition().size() == SdlDevice::TextSession::MAX_COMPOSITION);
	CHECK(session.cursor() == static_cast<int>(SdlDevice::TextSession::MAX_COMPOSITION));

	// the typing keys belong to the input method while it composes
	pushEditing("ni", 2);
	const SDL_Scancode taken[] = { SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER, SDL_SCANCODE_ESCAPE,
		SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN,
		SDL_SCANCODE_SPACE, SDL_SCANCODE_1, SDL_SCANCODE_KP_5, SDL_SCANCODE_TAB, SDL_SCANCODE_F12, SDL_SCANCODE_A };
	for (const SDL_Scancode scancode : taken)
		tapKey(scancode);
	pushKey(SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
	pushKey(SDL_SCANCODE_V, true, SDL_KMOD_LCTRL, false, SDLK_V);
	pushKey(SDL_SCANCODE_V, false, SDL_KMOD_LCTRL);
	pushKey(SDL_SCANCODE_LCTRL, false);
	events.pump(sink);
	std::vector<KeyboardIO> keys = sink.keyEvents();
	CHECK(keys.size() == 2 && keys[0].key == KEY_LCTRL && keys[0].state == KEY_STATE_DOWN
		&& keys[1].key == KEY_LCTRL && keys[1].state == KEY_STATE_UP);
	CHECK(sink.text.empty());

	// a key held when the composition starts is released
	pushEditing("", 0);
	pushKey(SDL_SCANCODE_UP, true);
	pushEditing("n", 1);
	pushKey(SDL_SCANCODE_UP, false);
	pushEditing("", 0);
	events.pump(sink);
	keys = sink.keyEvents();
	CHECK(keys.size() == 2 && keys[1].key == KEY_UP && keys[1].state == KEY_STATE_UP);

	// the end of the composition: the keys act again at once
	CHECK(!session.composing());
	tapKey(SDL_SCANCODE_RETURN);
	tapKey(SDL_SCANCODE_ESCAPE);
	events.pump(sink);
	CHECK(sink.keyEvents().size() == 4);
	CHECK(sink.text == std::vector<std::uint32_t>{ '\r' });

	// committed text arrives once, whatever modifier the input method left behind
	sink.text.clear();
	pushKey(SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
	pushEditing("hao", 3);
	pushText("\xE5\xA5\xBD");
	pushEditing("", 0);
	pushText("ab");
	pushText("c");	// a single letter with Ctrl held is a shortcut
	pushKey(SDL_SCANCODE_LCTRL, false);
	events.pump(sink);
	CHECK(sink.text == (std::vector<std::uint32_t>{ 0x597D, 'a', 'b' }));
	sink.keyEvents();

	// a new preview that arrives before the committed text is kept
	sink.text.clear();
	sink.previews.clear();
	pushEditing("\xED\x95\x9C", 1);	// U+D55C
	pushEditing("\xEA\xB8\x80", 1);	// U+AE00
	pushText("\xED\x95\x9C");
	events.pump(sink);
	CHECK(sink.text == std::vector<std::uint32_t>{ 0xD55C } && sink.previews.size() == 1);
	CHECK(session.composition() == L"\xAE00");

	// another field, no field, the focus of the window: the composition is gone
	session.setTarget(window, &first, SdlDevice::TextFieldKind::Text);
	CHECK(session.composition() == L"\xAE00");	// the same field: untouched
	pushEditing("late", 4);	// sent by the input method for the field left
	session.setTarget(window, &second, SdlDevice::TextFieldKind::Password);
	CHECK(!session.composing() && SDL_TextInputActive(window));
	events.pump(sink);
	CHECK(!session.composing());
	pushEditing("x", 1);
	events.pump(sink);
	session.setTarget(window, nullptr, SdlDevice::TextFieldKind::Text);
	CHECK(!session.composing() && !SDL_TextInputActive(window));
	session.setTarget(window, &first, SdlDevice::TextFieldKind::Number);
	pushEditing("x", 1);
	pushSimple(SDL_EVENT_WINDOW_FOCUS_LOST);
	tapKey(SDL_SCANCODE_RETURN);
	events.pump(sink);
	CHECK(!session.composing() && SDL_TextInputActive(window));
	CHECK(sink.keyEvents().size() == 2);	// Enter acts again

	// candidates: a page with its selection, the next page, the end
	const char *page[] = { "\xE4\xBD\xA0", "\xE5\xA6\xAE", "\xF0\xA0\x80\x80" };
	const char *next[] = { "\xE5\x91\xA2", "\xE6\xB3\xA5" };
	const unsigned int revision = session.candidateRevision();
	pushCandidates(page, 3, 1, false);
	events.pump(sink);
	CHECK(session.composing() && session.candidates().size() == 3 && session.selected() == 1 && !session.horizontal());
	CHECK(session.candidates()[0] == L"\x4F60" && session.candidates()[2] == L"\U00020000");
	CHECK(session.candidateRevision() == revision + 1);
	pushCandidates(page, 3, 1, false);
	events.pump(sink);
	CHECK(session.candidateRevision() == revision + 1);	// no change
	tapKey(SDL_SCANCODE_1);	// the list takes the digit, without a preview too
	pushCandidates(next, 2, 7, true);
	events.pump(sink);
	CHECK(sink.keyEvents().empty());
	CHECK(session.candidates().size() == 2 && session.selected() == -1 && session.horizontal());
	pushCandidates(nullptr, 0, -1, false);
	events.pump(sink);
	CHECK(!session.composing() && session.candidates().empty() && session.selected() == -1);
	const char *empty[] = { nullptr };
	pushCandidates(page, 3, 0, false);
	pushCandidates(empty, 0, -1, false);
	events.pump(sink);
	CHECK(session.candidates().empty());
	pushCandidates(page, 3, 0, false);
	events.pump(sink);
	session.abort(window);
	CHECK(session.candidates().empty() && !session.composing());

	// where the input method puts its windows: in window coordinates
	const SDL_Rect field = { 200, 100, 300, 40 };
	session.setArea(window, field, 60, 2.0f);
	SDL_Rect area = {};
	int cursor = 0;
	CHECK(SDL_GetTextInputArea(window, &area, &cursor) && area.x == 100 && area.y == 50 && area.w == 150 && area.h == 20
		&& cursor == 30);

	session.setTarget(window, nullptr, SdlDevice::TextFieldKind::Text);
	CHECK(!SDL_TextInputActive(window));
}

void testMouse(SdlDevice::EventTranslator &events)
{
	Sink sink;
	pushMotion(10, 20);
	pushMotion(30, 40);					// merged into one move
	pushButton(SDL_BUTTON_LEFT, true, 30, 40);
	pushButton(SDL_BUTTON_LEFT, false, 30, 40);
	pushButton(SDL_BUTTON_LEFT, true, 31, 41);	// double click
	pushButton(SDL_BUTTON_LEFT, false, 31, 41);
	pushButton(SDL_BUTTON_LEFT, true, 31, 41);	// a third press is single
	pushButton(SDL_BUTTON_LEFT, false, 31, 41);
	pushButton(SDL_BUTTON_RIGHT, true, 100, 100);
	pushButton(SDL_BUTTON_RIGHT, false, 100, 100);
	pushButton(SDL_BUTTON_RIGHT, true, 110, 100);	// too far for a double click
	pushButton(SDL_BUTTON_MIDDLE, true, 5, 5);
	pushMotion(-5, 10);					// outside of the window
	pushWheel(0, 1.0f, 50, 60);
	pushWheel(0, 0.25f, 50, 60);
	pushWheel(-1.0f, 0, 50, 60);
	pushWheel(0, 1.0f, 5000, 60);		// outside of the window
	events.pump(sink);
	const std::vector<MouseIO> mouse = sink.mouseEvents();
	if (CHECK(mouse.size() == 14))
	{
		CHECK(mouse[0].pos.x == 30 && mouse[0].pos.y == 40 && mouse[0].leftState == MBS_Up && mouse[0].leftFrame == 0);
		CHECK(mouse[1].leftState == MBS_Down && mouse[1].leftFrame == 7);
		CHECK(mouse[2].leftState == MBS_Up && mouse[2].leftFrame == 7);
		CHECK(mouse[3].leftState == MBS_DoubleClick && mouse[3].pos.x == 31);
		CHECK(mouse[5].leftState == MBS_Down);
		CHECK(mouse[7].rightState == MBS_Down && mouse[7].pos.x == 100);
		CHECK(mouse[9].rightState == MBS_Down);
		CHECK(mouse[10].middleState == MBS_Down);
		CHECK(mouse[11].wheelPos == 120 && mouse[11].pos.x == 50 && mouse[11].pos.y == 60);
		CHECK(mouse[12].wheelPos == 30);
		CHECK(mouse[13].hWheelPos == -120);
	}

	// a second press after the double click time is single
	MouseMessage press;
	press.kind = MouseKind::LeftDown;
	press.time = 1000;
	sink.mouseQueue.push(press);
	press.time = 1600;
	sink.mouseQueue.push(press);
	const std::vector<MouseIO> late = sink.mouseEvents();
	CHECK(late.size() == 2 && late[1].leftState == MBS_Down);

	// a full queue drops instead of overwriting
	for (int i = 0; i < 300; ++i)
	{
		MouseMessage wheel;
		wheel.kind = MouseKind::Wheel;
		wheel.delta = i + 1;
		sink.mouseQueue.push(wheel);
	}
	const std::vector<MouseIO> full = sink.mouseEvents();
	CHECK(full.size() == SdlDevice::MouseQueue::CAPACITY && full.front().wheelPos == 1);
}

void testDrag()
{
	Sink sink;
	int warps = 0;
	int released = 0;
	SdlDevice::MouseQueue &queue = sink.mouseQueue;
	queue.onDragReleased([&released] { ++released; });
	queue.startDrag(400, 300, 100, 50, false, [&warps](int x, int y) { warps += x == 400 && y == 300 ? 1 : 1000; });
	MouseMessage message;
	message.kind = MouseKind::Move;
	message.x = 440;
	message.y = 300;
	queue.push(message);
	message.x = 400;				// the move caused by setting the cursor back
	queue.push(message);
	message.x = 490;				// further on: clamped to half the window
	queue.push(message);
	message.kind = MouseKind::RightUp;
	message.x = 400;
	queue.push(message);
	const std::vector<MouseIO> events = sink.mouseEvents();
	CHECK(warps == 2);
	CHECK(released == 1 && !queue.dragging());
	CHECK(events.size() == 2 && events[0].pos.x == 500 && events[1].pos.x == 500 && events[1].rightFrame == 7);

	// relative mode: the moves carry the differences
	queue.startDrag(400, 300, 100, 50, true, nullptr);
	message = MouseMessage();
	message.kind = MouseKind::Move;
	message.x = 400;
	message.y = 300;
	message.dx = -20;
	message.dy = 500;
	queue.push(message);
	const std::vector<MouseIO> relative = sink.mouseEvents();
	CHECK(relative.size() == 1 && relative[0].pos.x == 380 && relative[0].pos.y == 350);
	queue.endDrag();
}

void testWindowEvents(SdlDevice::EventTranslator &events)
{
	Sink sink;
	pushSimple(SDL_EVENT_WINDOW_FOCUS_LOST);
	pushSimple(SDL_EVENT_WINDOW_FOCUS_GAINED);
	pushSimple(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
	pushSimple(SDL_EVENT_KEYMAP_CHANGED);
	events.pump(sink);
	CHECK(sink.focus.size() == 2 && !sink.focus[0] && sink.focus[1]);
	CHECK(sink.closes == 1);
	CHECK(sink.keymaps >= 1);
}

// The window calls of the test script's real input commands.
void testWindowCalls(SdlDevice::EventTranslator &events)
{
	Sink sink;
	RECT client = {};
	CHECK(GetClientRect(ApplicationHWnd, &client) && client.right == 800 && client.bottom == 600);
	CHECK(PostMessage(ApplicationHWnd, WM_MOUSEMOVE, 0, MAKELPARAM(12, 34)));
	CHECK(PostMessage(ApplicationHWnd, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(12, 34)));
	CHECK(PostMessage(ApplicationHWnd, WM_RBUTTONUP, 0, MAKELPARAM(13, 34)));
	CHECK(PostMessage(ApplicationHWnd, WM_MOUSEWHEEL, MAKEWPARAM(0, -120), MAKELPARAM(40, 50)));
	const LPARAM arrow = 1 | (static_cast<LPARAM>(MapVirtualKey(VK_LEFT, 0)) << 16) | (1 << 24);
	CHECK(PostMessage(ApplicationHWnd, WM_KEYDOWN, VK_LEFT, arrow));
	CHECK(PostMessage(ApplicationHWnd, WM_KEYUP, VK_LEFT, arrow));
	CHECK(PostMessage(ApplicationHWnd, WM_CLOSE, 0, 0));
	HANDLE timer = nullptr;
	CHECK(CreateTimerQueueTimer(&timer, nullptr, [](void *, BOOLEAN) { PostMessage(ApplicationHWnd, WM_CLOSE, 0, 0); },
		nullptr, 20, 0, WT_EXECUTEONLYONCE));
	SDL_Delay(200);
	events.pump(sink);
	CHECK(DeleteTimerQueueTimer(nullptr, timer, INVALID_HANDLE_VALUE));
	const std::vector<MouseIO> mouse = sink.mouseEvents();
	CHECK(mouse.size() == 4 && mouse[0].pos.x == 12 && mouse[1].rightState == MBS_Down && mouse[2].pos.x == 13
		&& mouse[3].wheelPos == -120 && mouse[3].pos.x == 40);
	const std::vector<KeyboardIO> keys = sink.keyEvents();
	CHECK(keys.size() == 2 && keys[0].key == KEY_LEFT && keys[1].state == KEY_STATE_UP);
	CHECK(sink.closes == 2);
}

void testClipboard()
{
	const std::wstring text = L"\u00E4\u00F6\u00FC \u00DC\u00DF \U0001F600\nsecond line";
	CHECK(SdlDevice::setClipboardText(text));
	std::wstring back;
	CHECK(SdlDevice::clipboardText(back));
	CHECK(back == text);
	CHECK(SdlDevice::setClipboardText(std::wstring()));
	CHECK(!SdlDevice::clipboardText(back) && back.empty());
}

void testMonitorsAndWindow()
{
	const std::vector<SdlDevice::Monitor> monitors = SdlDevice::listMonitors();
	if (!CHECK(!monitors.empty()))
		return;
	CHECK(monitors[0].primary && monitors[0].width > 0 && monitors[0].height > 0);
	printf("monitor 1: \"%s\" %dx%d\n", monitors[0].name.c_str(), monitors[0].width, monitors[0].height);

	SdlDevice::Window &window = SdlDevice::appWindow();
	int width = 0;
	int height = 0;
	CHECK(window.clientSize(width, height) && width == 800 && height == 600);
	CHECK(window.monitorSize(width, height) && width == monitors[0].width);
	CHECK(window.dpi() >= 96);
	CHECK(window.placeOnMonitor(1, ""));
	CHECK(window.placeOnMonitor(0, monitors[0].name));
	CHECK(!window.placeOnMonitor(99, "no such monitor"));
	CHECK(window.setClientSize(640, 480));
	SDL_SyncWindow(window.handle());
	CHECK(window.clientSize(width, height) && width == 640 && height == 480);
	CHECK(window.setClientSize(800, 600));
	SDL_SyncWindow(window.handle());

	CHECK(GetSystemMetrics(SM_CYSCREEN) == monitors[0].height);
	CHECK(ShowWindow(ApplicationHWnd, SW_HIDE));
	CHECK(ShowWindow(ApplicationHWnd, SW_RESTORE));
}

// Without permission, or without a visible display, a message box answers by itself.
void testMessageBoxDefaults()
{
	SdlDevice::setDialogsAllowed(false);
	CHECK(MessageBoxA(nullptr, "text", "no dialog", MB_YESNO) == IDNO);
	CHECK(MessageBoxA(nullptr, "text", "no dialog", MB_ABORTRETRYIGNORE) == IDIGNORE);
	if (!SdlDevice::displayIsVisible())
	{
		SdlDevice::setDialogsAllowed(true);
		CHECK(!SdlDevice::canShowDialogs());
		CHECK(MessageBoxA(nullptr, "text", "no display", MB_OKCANCEL) == IDOK);
		SdlDevice::setDialogsAllowed(false);
	}
}

void testVulkan(const char *driver)
{
	SdlDevice::Window &window = SdlDevice::appWindow();
	const std::vector<const char *> extensions = window.vulkanInstanceExtensions();
	CHECK(extensions.size() >= 2);
	const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(window.vulkanProcAddress());
	if (!CHECK(getProc != nullptr))
		return;
	const auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(getProc(VK_NULL_HANDLE, "vkCreateInstance"));
	VkApplicationInfo application = {};
	application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	application.apiVersion = VK_API_VERSION_1_3;
	VkInstanceCreateInfo info = {};
	info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	info.pApplicationInfo = &application;
	info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
	info.ppEnabledExtensionNames = extensions.data();
	VkInstance instance = VK_NULL_HANDLE;
	if (!CHECK(createInstance(&info, nullptr, &instance) == VK_SUCCESS))
		return;
	VkSurfaceKHR surface = VK_NULL_HANDLE;
	CHECK(window.createVulkanSurface(instance, surface) && surface != VK_NULL_HANDLE);
	printf("Vulkan surface on %s with %s\n", driver, extensions.back());
	if (surface != VK_NULL_HANDLE)
		window.destroyVulkanSurface(instance, surface);
	const auto destroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(getProc(instance, "vkDestroyInstance"));
	destroyInstance(instance, nullptr);
}

// --- cursor files ---

void put16(std::vector<std::uint8_t> &out, std::uint32_t value)
{
	out.push_back(static_cast<std::uint8_t>(value));
	out.push_back(static_cast<std::uint8_t>(value >> 8));
}

void put32(std::vector<std::uint8_t> &out, std::uint32_t value)
{
	put16(out, value);
	put16(out, value >> 16);
}

/// A 32x32 cursor with `bits` per pixel: the left half red, the right half masked out.
std::vector<std::uint8_t> makeCursor(std::uint32_t bits, int hotX, int hotY)
{
	std::vector<std::uint8_t> image;
	put32(image, 40);
	put32(image, 32);
	put32(image, 64);
	put16(image, 1);
	put16(image, bits);
	for (int i = 0; i < 6; ++i)
		put32(image, 0);
	if (bits <= 8)
	{
		for (std::uint32_t i = 0; i < (1u << bits); ++i)
			put32(image, i == 1 ? 0x00FF0000u : 0u);	// index 1 red
	}
	for (int y = 0; y < 32; ++y)
	{
		if (bits == 8)
		{
			for (int x = 0; x < 32; ++x)
				image.push_back(x < 16 ? 1 : 0);
		}
		else
		{
			for (int x = 0; x < 32; ++x)
				put32(image, x < 16 ? 0xFFFF0000u : 0u);
		}
	}
	for (int y = 0; y < 32; ++y)
	{
		put16(image, 0);		// opaque left half
		put16(image, 0xFFFF);	// masked right half
	}

	std::vector<std::uint8_t> file;
	put16(file, 0);
	put16(file, 2);
	put16(file, 1);
	file.push_back(32);
	file.push_back(32);
	file.push_back(0);
	file.push_back(0);
	put16(file, static_cast<std::uint32_t>(hotX));
	put16(file, static_cast<std::uint32_t>(hotY));
	put32(file, static_cast<std::uint32_t>(image.size()));
	put32(file, 22);
	file.insert(file.end(), image.begin(), image.end());
	return file;
}

void putChunk(std::vector<std::uint8_t> &out, const char *id, const std::vector<std::uint8_t> &body)
{
	out.insert(out.end(), id, id + 4);
	put32(out, static_cast<std::uint32_t>(body.size()));
	out.insert(out.end(), body.begin(), body.end());
	if (body.size() & 1)
		out.push_back(0);
}

std::vector<std::uint8_t> makeAnimatedCursor()
{
	std::vector<std::uint8_t> header;
	const std::uint32_t values[9] = { 36, 2, 3, 0, 0, 0, 0, 6, 3 };	// 2 images, 3 steps, 6/60 s
	for (std::uint32_t value : values)
		put32(header, value);
	std::vector<std::uint8_t> sequence;
	put32(sequence, 0);
	put32(sequence, 1);
	put32(sequence, 0);
	std::vector<std::uint8_t> frames = { 'f', 'r', 'a', 'm' };
	putChunk(frames, "icon", makeCursor(32, 3, 4));
	putChunk(frames, "icon", makeCursor(8, 3, 4));

	std::vector<std::uint8_t> content = { 'A', 'C', 'O', 'N' };
	putChunk(content, "anih", header);
	putChunk(content, "seq ", sequence);
	putChunk(content, "LIST", frames);
	std::vector<std::uint8_t> file;
	putChunk(file, "RIFF", content);
	return file;
}

void testCursorFiles(bool createCursors)
{
	using SdlDevice::CursorFrame;
	std::vector<CursorFrame> frames;
	for (std::uint32_t bits : { 8u, 32u })
	{
		const std::vector<std::uint8_t> file = makeCursor(bits, 5, 6);
		CHECK(SdlDevice::parseCursorFile(file.data(), file.size(), 32, frames));
		if (CHECK(frames.size() == 1 && frames[0].width == 32 && frames[0].height == 32))
		{
			CHECK(frames[0].hotX == 5 && frames[0].hotY == 6 && frames[0].durationMs == 0);
			CHECK(frames[0].rgba[0] == 255 && frames[0].rgba[1] == 0 && frames[0].rgba[3] == 255);
			CHECK(frames[0].rgba[31 * 4 + 3] == 0);
		}
	}
	const std::vector<std::uint8_t> animated = makeAnimatedCursor();
	CHECK(SdlDevice::parseCursorFile(animated.data(), animated.size(), 32, frames));
	CHECK(frames.size() == 3 && frames[0].durationMs == 100 && frames[1].rgba[0] == 255);
	if (createCursors)
	{
		for (int pixels : { 0, 48 })
		{
			SDL_Cursor *cursor = SdlDevice::createCursor(frames, pixels);
			CHECK(cursor != nullptr);
			if (cursor != nullptr)
			{
				CHECK(SDL_SetCursor(cursor));
				SDL_DestroyCursor(cursor);
			}
		}
	}

	// damaged files are rejected or read within their bounds (checked under AddressSanitizer)
	for (std::size_t size = 0; size < animated.size(); size += 7)
	{
		const std::vector<std::uint8_t> cut(animated.begin(), animated.begin() + static_cast<std::ptrdiff_t>(size));
		SdlDevice::parseCursorFile(cut.data(), cut.size(), 32, frames);
	}
	const std::vector<std::uint8_t> still = makeCursor(8, 1, 1);
	std::uint32_t random = 12345;
	for (int round = 0; round < 3000; ++round)
	{
		std::vector<std::uint8_t> damaged = round % 2 ? animated : still;
		for (int i = 0; i < 4; ++i)
		{
			random = random * 1103515245u + 12345u;
			const std::size_t at = (random >> 8) % (i < 3 && damaged.size() > 200 ? 200 : damaged.size());
			damaged[at] = static_cast<std::uint8_t>(random >> 3);
		}
		SdlDevice::parseCursorFile(damaged.data(), damaged.size(), 32, frames);
	}
	CHECK(!SdlDevice::parseCursorFile("RIFF", 4, 32, frames));
}

void testProgram()
{
	const char *attended[] = { "game", "-win", "-xres", "1024" };
	const char *unattended[] = { "game", "-win", "-testScript", "x.gzhtest" };
	const char *saved = getenv("GZH_NO_DIALOGS");
	const std::string savedValue = saved != nullptr ? saved : "";
	unsetenv("GZH_NO_DIALOGS");
	CHECK(!SdlDevice::isUnattendedRun(4, attended));
	CHECK(SdlDevice::isUnattendedRun(4, unattended));
	setenv("GZH_NO_DIALOGS", "1", 1);
	CHECK(SdlDevice::isUnattendedRun(4, attended));
	if (saved != nullptr)
		setenv("GZH_NO_DIALOGS", savedValue.c_str(), 1);
	else
		unsetenv("GZH_NO_DIALOGS");

	CHECK(!SdlDevice::programDirectory().empty());

	char folder[] = "/tmp/sdldevicetests-XXXXXX";
	if (!CHECK(mkdtemp(folder) != nullptr))
		return;
	const std::string root = folder;
	CHECK(!SdlDevice::hasGameData(root));
	mkdir((root + "/data").c_str(), 0700);
	mkdir((root + "/data/ini").c_str(), 0700);
	CHECK(!SdlDevice::hasGameData(root));
	FILE *file = fopen((root + "/data/ini/a.ini").c_str(), "w");
	if (file != nullptr)
		fclose(file);
	CHECK(SdlDevice::hasGameData(root));
	remove((root + "/data/ini/a.ini").c_str());
	file = fopen((root + "/INIZH.BIG").c_str(), "w");
	if (file != nullptr)
		fclose(file);
	CHECK(SdlDevice::hasGameData(root));
	remove((root + "/INIZH.BIG").c_str());
	rmdir((root + "/data/ini").c_str());
	rmdir((root + "/data").c_str());
	rmdir(folder);

	const std::string name = "test-" + std::to_string(static_cast<long>(getpid()));
	SdlDevice::SingleInstance first;
	CHECK(first.acquire(name));
	const pid_t child = fork();
	if (child == 0)
	{
		SdlDevice::SingleInstance second;
		_exit(second.acquire(name) ? 1 : 0);
	}
	int status = 0;
	CHECK(child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
	first.release();
	SdlDevice::SingleInstance third;
	CHECK(third.acquire(name));
}

// --- X11: input through the X server and a dialog somebody answers ---

bool run(const std::string &command)
{
	const int result = system(command.c_str());
	return result == 0;
}

void testXInput(SdlDevice::EventTranslator &events)
{
	SdlDevice::Window &window = SdlDevice::appWindow();
	const SDL_PropertiesID properties = SDL_GetWindowProperties(window.handle());
	const long long id = static_cast<long long>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
	CHECK(id != 0);
	CHECK(SDL_StartTextInput(window.handle()));
	settle(events);

	Sink sink;
	const std::string target = std::to_string(id);
	CHECK(run("xdotool windowfocus --sync " + target));
	CHECK(run("xdotool mousemove --window " + target + " 100 120 click 1 click 1"));
	CHECK(run("xdotool mousemove --window " + target + " 200 220 click 3 click 4 click 5"));
	CHECK(run("xdotool key a Up shift+b Return"));
	// Characters the keymap lacks are typed on a key xdotool remaps for the moment: they have to be read
	// while it types.
	CHECK(run("( sleep 0.2; LC_ALL=C.UTF-8 xdotool type --delay 100 \"$(printf '\\303\\244\\360\\237\\230\\200')\" ) &"));
	for (int i = 0; i < 120; ++i)
	{
		events.pump(sink);
		SDL_Delay(10);
	}

	const std::vector<MouseIO> mouse = sink.mouseEvents();
	int downs = 0;
	int doubles = 0;
	int rights = 0;
	int wheel = 0;
	for (const MouseIO &io : mouse)
	{
		downs += io.leftState == MBS_Down && io.pos.x == 100 && io.pos.y == 120 ? 1 : 0;
		doubles += io.leftState == MBS_DoubleClick ? 1 : 0;
		rights += io.rightState == MBS_Down && io.pos.x == 200 && io.pos.y == 220 ? 1 : 0;
		wheel += io.wheelPos;
	}
	CHECK(downs == 1 && doubles == 1 && rights == 1);
	CHECK(wheel == 0 && mouse.size() >= 8);

	bool a = false;
	bool up = false;
	bool shift = false;
	bool enter = false;
	for (const KeyboardIO &io : sink.keyEvents())
	{
		a = a || (io.key == KEY_A && io.state == KEY_STATE_DOWN);
		up = up || (io.key == KEY_UP && io.state == KEY_STATE_DOWN);
		shift = shift || (io.key == KEY_LSHIFT && io.state == KEY_STATE_DOWN);
		enter = enter || (io.key == KEY_ENTER && io.state == KEY_STATE_UP);
	}
	CHECK(a && up && shift && enter);
	bool typedA = false;
	bool typedB = false;
	bool umlaut = false;
	bool astral = false;
	bool returned = false;
	for (const std::uint32_t c : sink.text)
	{
		typedA = typedA || c == 'a';
		typedB = typedB || c == 'B';
		umlaut = umlaut || c == 0xE4;
		astral = astral || c == 0x1F600;
		returned = returned || c == '\r';
	}
	if (!CHECK(typedA && typedB && umlaut && astral && returned))
	{
		printf("typed:");
		for (const std::uint32_t c : sink.text)
			printf(" %X", c);
		printf("\n");
	}

	// dead keys and the compose key, in Xlib's own input method without an input method server
	Sink composed;
	CHECK(run("( sleep 0.2; LC_ALL=C.UTF-8 xdotool key --delay 100 dead_acute e dead_tilde n Multi_key quotedbl u ) &"));
	for (int i = 0; i < 150; ++i)
	{
		events.pump(composed);
		SDL_Delay(10);
	}
	if (!CHECK(composed.text == (std::vector<std::uint32_t>{ 0xE9, 0xF1, 0xFC })))
	{
		printf("composed:");
		for (const std::uint32_t c : composed.text)
			printf(" %X", c);
		printf("\n");
	}
	SDL_StopTextInput(window.handle());

	// the cursor can be set and held
	int x = 0;
	int y = 0;
	window.warpMouse(300, 200);
	for (int i = 0; i < 10; ++i)
	{
		events.pump(sink);
		SDL_Delay(10);
	}
	CHECK(window.mousePosition(x, y) && x == 300 && y == 200);
	window.setGrab(true);
	CHECK(window.isGrabbed());
	window.setGrab(false);
	CHECK(window.canWarpMouse());
}

// A real message box, answered with the keyboard: Return takes the default button.
void testDialog()
{
	SdlDevice::setDialogsAllowed(true);
	if (!CHECK(SdlDevice::canShowDialogs()))
		return;
	const char *answer = "( for i in $(seq 100); do W=$(xdotool search --name '^sdl dialog test$' | head -1); "
		"[ -n \"$W\" ] && break; sleep 0.05; done; sleep 0.3; xdotool windowfocus --sync $W; xdotool key %s ) &";
	char command[600];
	snprintf(command, sizeof(command), answer, "Return");
	CHECK(run(command));
	const int first = MessageBoxA(nullptr, "Return takes the third button.", "sdl dialog test",
		MB_ABORTRETRYIGNORE | MB_DEFBUTTON3 | MB_ICONWARNING);
	CHECK(first == IDIGNORE);
	snprintf(command, sizeof(command), answer, "Return");
	CHECK(run(command));
	const int second = MessageBoxA(nullptr, "Return takes Yes.", "sdl dialog test", MB_YESNO);
	CHECK(second == IDYES);	// without a dialog the answer would be No
	snprintf(command, sizeof(command), answer, "Escape");
	CHECK(run(command));
	const int third = MessageBoxA(nullptr, "Escape takes Cancel.", "sdl dialog test", MB_OKCANCEL);
	CHECK(third == IDCANCEL);	// without a dialog the answer would be OK
	printf("dialog answers: %d %d %d\n", first, second, third);
	SdlDevice::setDialogsAllowed(false);
}

}	// namespace

// "Open folder" goes to xdg-open with the path as its only argument, without a shell; without that
// program the call reports failure.
void testOpenFolder()
{
	char folder[] = "/tmp/sdlopen-XXXXXX";
	if (!CHECK(mkdtemp(folder) != nullptr))
		return;
	const std::string root = folder;
	const std::string script = root + "/xdg-open";
	const std::string record = root + "/arguments";
	FILE *file = fopen(script.c_str(), "w");
	if (CHECK(file != nullptr))
	{
		fprintf(file, "#!/bin/sh\nprintf '%%s\\n' \"$#\" \"$1\" > '%s.part'\n/bin/mv '%s.part' '%s'\n", record.c_str(), record.c_str(), record.c_str());
		fclose(file);
		chmod(script.c_str(), 0700);
	}
	const char *oldPath = getenv("PATH");
	const std::string savedPath = oldPath != nullptr ? oldPath : "";
	setenv("PATH", folder, 1);
	const std::string target = root + "/a b;$HOME #x";
	CHECK(reinterpret_cast<intptr_t>(::ShellExecuteA(nullptr, "open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32);
	std::string got;
	for (int i = 0; i < 500 && got.empty(); ++i)
	{
		FILE *in = fopen(record.c_str(), "r");
		if (in != nullptr)
		{
			char buffer[1024];
			const size_t n = fread(buffer, 1, sizeof(buffer), in);
			got.assign(buffer, n);
			fclose(in);
		}
		else
			SDL_Delay(10);
	}
	CHECK(got == "1\nfile://" + root + "/a%20b;$HOME%20%23x\n");
	setenv("PATH", "/nonexistent", 1);
	CHECK(reinterpret_cast<intptr_t>(::ShellExecuteA(nullptr, "open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32);
	setenv("PATH", savedPath.c_str(), 1);
	unlink(record.c_str());
	unlink(script.c_str());
	rmdir(folder);
}

int main(int argc, char *argv[])
{
	const char *driver = "offscreen";
	for (int i = 1; i + 1 < argc; ++i)
	{
		if (strcmp(argv[i], "--driver") == 0)
			driver = argv[i + 1];
	}
	setenv("SDL_VIDEODRIVER", driver, 1);
	setenv("XDG_RUNTIME_DIR", "/tmp", 0);
	const bool x11 = strcmp(driver, "x11") == 0;
	const bool vulkan = strcmp(driver, "dummy") != 0;	// the dummy driver has no surfaces
	setlocale(LC_CTYPE, "C.UTF-8");	// as the program entry does: typed text beyond ASCII needs it
	unsetenv("XMODIFIERS");	// no input method server of the caller's session
	// No message bus of its own: SDL would have one started, and libdbus keeps memory when that fails.
	setenv("DBUS_SESSION_BUS_ADDRESS", "disabled:", 0);

	testProgram();
	testCursorFiles(false);
	testDrag();

	SdlDevice::installWindowHooks();
	CHECK(SdlDevice::initVideo());
	CHECK(strcmp(SDL_GetCurrentVideoDriver(), driver) == 0);

	SdlDevice::WindowDesc desc;
	desc.title = "SdlDeviceTests";
	desc.vulkan = vulkan;
	SdlDevice::Window &window = SdlDevice::appWindow();
	if (!CHECK(window.create(desc)))
		return 1;
	ApplicationHWnd = reinterpret_cast<HWND>(window.handle());
	CHECK(window.handle() != nullptr);
	if (!vulkan)
	{
		CHECK(window.vulkanInstanceExtensions().empty() && window.vulkanProcAddress() == nullptr);
		SdlDevice::Window refused;
		SdlDevice::WindowDesc withVulkan;
		withVulkan.vulkan = true;
		CHECK(!refused.create(withVulkan));
		ApplicationHWnd = reinterpret_cast<HWND>(window.handle());
		SdlDevice::setDialogParent(window.handle());
	}

	SdlDevice::EventTranslator events(window);
	settle(events);
	testKeys(events);
	testText(events);
	testTextSession(events);
	testMouse(events);
	testWindowEvents(events);
	testWindowCalls(events);
	testOpenFolder();
	testClipboard();
	testMonitorsAndWindow();
	testMessageBoxDefaults();
	if (vulkan)
		testVulkan(driver);
	if (x11)
	{
		testCursorFiles(true);
		testXInput(events);
		testDialog();
	}

	window.destroy();
	CHECK(window.handle() == nullptr);
	CHECK(window.create(desc));	// a second window after the first
	window.destroy();
	SdlDevice::shutdownVideo();

	printf("%s: %d checks, %d failures\n", driver, s_checks, s_failures);
	return s_failures == 0 ? 0 : 1;
}
