// test_player_win32.cpp - runs an app as the plugin does, without a browser.
//
//   test_player <runtime folder> <app.fzx> <frame.bmp> [seconds] [-- app arguments]
//
// Halfway through it clicks the middle and types "a". It writes the last frame, prints what the app
// printed, and returns the app's exit code, 98 if it was still running, or 99 if it showed nothing.
#include "player_win32.h"

#include <stdio.h>
#include <stdlib.h>

class Owner : public PlayerOwner {
public:
	virtual void player_needs_update() {}
};

static const int WIDTH = 640, HEIGHT = 400;

static std::wstring absolute(const wchar_t *p_path) {
	WCHAR path[MAX_PATH];
	DWORD n = GetFullPathNameW(p_path, MAX_PATH, path, NULL);
	return n && n < MAX_PATH ? path : p_path;
}

static void save_frame(Player *p_player, const wchar_t *p_path) {
	BITMAPINFO info = { { sizeof(BITMAPINFOHEADER), WIDTH, HEIGHT, 1, 32, BI_RGB } };
	void *pixels;
	HDC dc = CreateCompatibleDC(NULL);
	HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
	HGDIOBJ old = SelectObject(dc, bitmap);
	p_player->draw(dc);
	GdiFlush();
	DWORD size = WIDTH * HEIGHT * 4;
	BITMAPFILEHEADER header = { 0x4D42, 0, 0, 0, sizeof(header) + sizeof(info.bmiHeader) };
	header.bfSize = header.bfOffBits + size;
	FILE *f = _wfopen(p_path, L"wb");
	if (f) {
		fwrite(&header, sizeof(header), 1, f);
		fwrite(&info.bmiHeader, sizeof(info.bmiHeader), 1, f);
		fwrite(pixels, size, 1, f);
		fclose(f);
	}
	SelectObject(dc, old);
	DeleteObject(bitmap);
	DeleteDC(dc);
}

int wmain(int argc, wchar_t **argv) {
	Owner owner;
	std::vector<std::wstring> arguments;
	double seconds = 3;
	int frames = 0;
	bool clicked = false;
	std::string error;
	if (argc < 4) {
		return 2;
	}
	for (int i = 4; i < argc; i++) {
		if (wcscmp(argv[i], L"--") == 0) {
			arguments.assign(argv + i + 1, argv + argc);
			break;
		}
		seconds = _wtof(argv[i]);
	}
	std::wstring temp = make_temp_folder(), data = temp + L"-data", app = temp + L"\\app.fzx";
	if (temp.empty() || !CopyFileW(argv[2], app.c_str(), TRUE)) {
		fprintf(stderr, "Cannot copy the package.\n");
		return 2;
	}
	Player *player = Player::create(&owner, WIDTH, HEIGHT, 96);
	if (!player || !player->start(absolute(argv[1]), app, "test", data, temp, arguments, error)) {
		fprintf(stderr, "%s (Windows error %lu)\n", error.c_str(), GetLastError());
		remove_folder(temp);
		remove_folder(data);
		return 2;
	}
	DWORD start = GetTickCount();
	while (GetTickCount() - start < seconds * 1000 && player->is_running()) {
		frames += player->update();
		if (!clicked && player->is_shown() && GetTickCount() - start > seconds * 500) {
			clicked = true;
			player->send_focus(true);
			player->send_mouse(WM_MOUSEMOVE, WIDTH / 2, HEIGHT / 2, 0);
			player->send_mouse(WM_LBUTTONDOWN, WIDTH / 2, HEIGHT / 2, 0);
			player->send_mouse(WM_LBUTTONUP, WIDTH / 2, HEIGHT / 2, 0);
			player->send_key(WM_KEYDOWN, 'A', 0x001E0001, L'a');
			player->send_text(L'a');
			player->send_key(WM_KEYUP, 'A', (LPARAM)(LONG)0xC01E0001, 0);
		}
		Sleep(4);
	}
	player->update();
	if (player->is_shown()) {
		save_frame(player, argv[3]);
	}
	bool running = player->is_running();
	printf("frames %d, running %d, exit %d\n%s", frames, running, player->get_exit_code(), player->get_output().c_str());
	int result = !player->is_shown() ? 99 : running ? 98 : player->get_exit_code();
	player->stop();
	// The process ends by itself within a few seconds; then its folder goes too.
	start = GetTickCount();
	while (player->is_running() && GetTickCount() - start < 8000) {
		Sleep(10);
	}
	printf("ended after stop: %s, folder removed: %s\n", player->is_running() ? "no" : "yes",
			GetFileAttributesW(temp.c_str()) == INVALID_FILE_ATTRIBUTES ? "yes" : "no");
	player->release();
	remove_folder(data);
	return result;
}
