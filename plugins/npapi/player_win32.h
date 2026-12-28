// player_win32.h - player.h for Windows: one app running in a sandboxed BubbleRT process, with its
// frames and its input. Knows nothing about browsers; npapi_win32.cpp does. All calls are for one thread.
#ifndef PLAYER_WIN32_H
#define PLAYER_WIN32_H

#include "bubblert_embed.h"

#include <string>
#include <vector>

class PlayerOwner {
public:
	// On another thread: something changed, so call update on the player's.
	virtual void player_needs_update() = 0;

protected:
	~PlayerOwner() {}
};

class Player {
public:
	// The area is in pixels, of which there are dpi in an inch. NULL if there is no memory for it.
	static Player *create(PlayerOwner *p_owner, int p_width, int p_height, int p_dpi);

	// runtime is the folder with BubbleRT.exe in it. site names who the app is from: apps of different
	// ones cannot get at each other's files. data is the app's user:// (made if missing), and temp a
	// folder of this player's own with the package in it, which is deleted when the app has ended.
	bool start(const std::wstring &p_runtime, const std::wstring &p_app, const std::string &p_site, const std::wstring &p_data,
			const std::wstring &p_temp, const std::vector<std::wstring> &p_arguments, std::string &r_error);
	// Asks the app to quit, and has it killed soon if it does not. The owner hears no more.
	void stop();
	void release();

	// Takes in what the app sent. Returns whether there is something new to draw.
	bool update();
	void draw(HDC p_dc);

	void resize(int p_width, int p_height, int p_dpi);
	// A WM_ message for the mouse, at a place in the area.
	void send_mouse(UINT p_message, int p_x, int p_y, int p_wheel);
	void send_key(UINT p_message, WPARAM p_key, LPARAM p_info, WCHAR p_text);
	void send_text(WCHAR p_unit);
	void send_focus(bool p_focused);
	HCURSOR get_cursor() const { return cursor; } // NULL for none

	bool is_running(); // the process is there
	bool is_shown() const { return shown; } // there has been a frame
	int get_exit_code(); // once it is not running
	std::string get_output(); // the end of what the app printed, in UTF-8

private:
	Player();
	~Player();
	void place(RECT &r_rect) const;
	void send(EmbedMessage &p_message);
	void copy();
	void tell();
	void watch();
	void read_output();
	static DWORD WINAPI watch_thread(LPVOID p_player);
	static DWORD WINAPI read_thread(LPVOID p_player);

	volatile LONG references;
	CRITICAL_SECTION lock; // owner, printed, running and exit_code
	PlayerOwner *owner;
	std::string printed;
	bool running;
	int exit_code;

	HANDLE memory, sent, received, stopping;
	HANDLE lifeline, output, process, reader;
	EmbedShared *shared;
	uint32_t written, read;
	std::wstring temp;

	int width, height, dpi;
	bool shown;
	int current; // the slot that is shown, or -1
	int frame_width, frame_height;
	double unit_width, unit_height; // the app's window, in its own units
	DWORD gesture; // when the user last pressed something
	bool gestured;
	HCURSOR cursor;
};

// Deletes a folder. Links in it are deleted, not followed.
void remove_folder(const std::wstring &p_path);
// Makes a folder of its own for a player, in the user's temporary one. Empty if that fails.
std::wstring make_temp_folder();

#endif
