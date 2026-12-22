// input_event.h - what controls get from the mouse and the keyboard, as Godot's InputEvents.
#ifndef FZ_INPUT_EVENT_H
#define FZ_INPUT_EVENT_H

#include "../core/ref_counted.h"
#include "ui_macros.h"

// Godot's key codes. Letters and digits are their (capital) ASCII codes.
enum Key {
	KEY_NONE = 0,
	KEY_SPACE = 32,
	KEY_A = 'A',
	KEY_C = 'C',
	KEY_V = 'V',
	KEY_X = 'X',
	KEY_Y = 'Y',
	KEY_Z = 'Z',
	KEY_ESCAPE = 4194305,
	KEY_TAB = 4194306,
	KEY_BACKSPACE = 4194308,
	KEY_ENTER = 4194309,
	KEY_INSERT = 4194311,
	KEY_DELETE = 4194312,
	KEY_PAUSE = 4194313,
	KEY_HOME = 4194317,
	KEY_END = 4194318,
	KEY_LEFT = 4194319,
	KEY_UP = 4194320,
	KEY_RIGHT = 4194321,
	KEY_DOWN = 4194322,
	KEY_PAGEUP = 4194323,
	KEY_PAGEDOWN = 4194324,
	KEY_SHIFT = 4194325,
	KEY_CTRL = 4194326,
	KEY_ALT = 4194328,
	KEY_CAPSLOCK = 4194329,
	KEY_F1 = 4194332,
	KEY_KP_MULTIPLY = 4194433,
	KEY_KP_DIVIDE = 4194434,
	KEY_KP_SUBTRACT = 4194435,
	KEY_KP_PERIOD = 4194436,
	KEY_KP_ADD = 4194437,
	KEY_KP_0 = 4194438
};

enum MouseButton {
	MOUSE_BUTTON_NONE,
	MOUSE_BUTTON_LEFT,
	MOUSE_BUTTON_RIGHT,
	MOUSE_BUTTON_MIDDLE,
	MOUSE_BUTTON_WHEEL_UP,
	MOUSE_BUTTON_WHEEL_DOWN
};

class InputEvent : public RefCounted {
	FZCLASS(InputEvent, RefCounted)
	bool shift_pressed, ctrl_pressed, alt_pressed;

protected:
	static void _bind_methods();

public:
	InputEvent() :
			shift_pressed(false), ctrl_pressed(false), alt_pressed(false) {}
	UI_FIELD_BOOL(shift_pressed, )
	UI_FIELD_BOOL(ctrl_pressed, )
	UI_FIELD_BOOL(alt_pressed, )
	virtual bool is_pressed() const { return false; }
	virtual bool is_echo() const { return false; }
	void set_modifiers(int p_mask); // 1 shift, 2 ctrl, 4 alt.
	void copy_modifiers(const InputEvent *p_from);
	// Actions of the user interface: "ui_accept", "ui_cancel", "ui_left", "ui_focus_next", ...
	bool is_action(const String &p_action) const;
	bool is_action_pressed(const String &p_action) const { return is_pressed() && is_action(p_action); }
};

// A key, or typed text: then keycode is 0 and unicode is the character.
class InputEventKey : public InputEvent {
	FZCLASS(InputEventKey, InputEvent)
	bool pressed, echo;
	int keycode, unicode;

protected:
	static void _bind_methods();

public:
	InputEventKey() :
			pressed(false), echo(false), keycode(0), unicode(0) {}
	virtual bool is_pressed() const { return pressed; }
	virtual bool is_echo() const { return echo; }
	void set_pressed(bool p_pressed) { pressed = p_pressed; }
	void set_echo(bool p_echo) { echo = p_echo; }
	UI_FIELD(int, keycode, )
	UI_FIELD(int, unicode, )
};

class InputEventMouse : public InputEvent {
	FZCLASS(InputEventMouse, InputEvent)
	Vector2 position; // In the control that gets the event.
	Vector2 global_position; // In the window.
	int button_mask; // 1 left, 2 right, 4 middle.

protected:
	static void _bind_methods();

public:
	InputEventMouse() :
			button_mask(0) {}
	UI_FIELD(Vector2, position, )
	UI_FIELD(Vector2, global_position, )
	UI_FIELD(int, button_mask, )
	// A copy with the position moved by -p_origin.
	virtual Ref<InputEventMouse> localized(const Vector2 &p_origin) const;
};

class InputEventMouseButton : public InputEventMouse {
	FZCLASS(InputEventMouseButton, InputEventMouse)
	int button_index;
	bool pressed, double_click;
	float factor; // How far the wheel turned.

protected:
	static void _bind_methods();

public:
	InputEventMouseButton() :
			button_index(0), pressed(false), double_click(false), factor(1) {}
	virtual bool is_pressed() const { return pressed; }
	void set_pressed(bool p_pressed) { pressed = p_pressed; }
	UI_FIELD(int, button_index, )
	UI_FIELD_BOOL(double_click, )
	UI_FIELD(float, factor, )
	virtual Ref<InputEventMouse> localized(const Vector2 &p_origin) const;
};

class InputEventMouseMotion : public InputEventMouse {
	FZCLASS(InputEventMouseMotion, InputEventMouse)
	Vector2 relative;

protected:
	static void _bind_methods();

public:
	InputEventMouseMotion() {}
	UI_FIELD(Vector2, relative, )
	virtual Ref<InputEventMouse> localized(const Vector2 &p_origin) const;
};

#endif
