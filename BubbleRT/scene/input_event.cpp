#include "input_event.h"

void InputEvent::set_modifiers(int p_mask) {
	shift_pressed = (p_mask & 1) != 0;
	ctrl_pressed = (p_mask & 2) != 0;
	alt_pressed = (p_mask & 4) != 0;
}

void InputEvent::copy_modifiers(const InputEvent *p_from) {
	shift_pressed = p_from->shift_pressed;
	ctrl_pressed = p_from->ctrl_pressed;
	alt_pressed = p_from->alt_pressed;
}

bool InputEvent::is_action(const String &p_action) const {
	const InputEventKey *key = Object::cast_to<InputEventKey>(this);
	if (!key || !key->get_keycode() || ctrl_pressed || alt_pressed) {
		return false;
	}
	static const struct {
		const char *action;
		int key;
	} actions[] = { { "ui_accept", KEY_ENTER }, { "ui_accept", KEY_SPACE }, { "ui_select", KEY_SPACE },
		{ "ui_cancel", KEY_ESCAPE }, { "ui_left", KEY_LEFT }, { "ui_right", KEY_RIGHT }, { "ui_up", KEY_UP },
		{ "ui_down", KEY_DOWN }, { "ui_page_up", KEY_PAGEUP }, { "ui_page_down", KEY_PAGEDOWN }, { "ui_home", KEY_HOME },
		{ "ui_end", KEY_END } };
	int code = key->get_keycode();
	if (p_action == "ui_focus_next" || p_action == "ui_focus_prev") {
		return code == KEY_TAB && shift_pressed == (p_action == "ui_focus_prev");
	}
	for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); i++) {
		if (code == actions[i].key && p_action == actions[i].action) {
			return true;
		}
	}
	return false;
}

void InputEvent::_bind_methods() {
	UI_BIND_BOOL(InputEvent, shift_pressed);
	UI_BIND_BOOL(InputEvent, ctrl_pressed);
	UI_BIND_BOOL(InputEvent, alt_pressed);
	ClassDB::bind_method(D_METHOD("is_pressed"), &InputEvent::is_pressed);
	ClassDB::bind_method(D_METHOD("is_echo"), &InputEvent::is_echo);
	ClassDB::bind_method(D_METHOD("is_action", "action"), &InputEvent::is_action);
	ClassDB::bind_method(D_METHOD("is_action_pressed", "action"), &InputEvent::is_action_pressed);
}

void InputEventKey::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_pressed", "pressed"), &InputEventKey::set_pressed);
	ClassDB::bind_method(D_METHOD("set_echo", "echo"), &InputEventKey::set_echo);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "pressed"), "set_pressed", "is_pressed");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "echo"), "set_echo", "is_echo");
	UI_BIND(InputEventKey, Variant::INT, keycode);
	UI_BIND(InputEventKey, Variant::INT, unicode);
}

Ref<InputEventMouse> InputEventMouse::localized(const Vector2 &p_origin) const {
	return Ref<InputEventMouse>();
}

void InputEventMouse::_bind_methods() {
	UI_BIND(InputEventMouse, Variant::VECTOR2, position);
	UI_BIND(InputEventMouse, Variant::VECTOR2, global_position);
	UI_BIND(InputEventMouse, Variant::INT, button_mask);
}

static void copy_mouse(InputEventMouse *p_to, const InputEventMouse *p_from, const Vector2 &p_origin) {
	p_to->copy_modifiers(p_from);
	p_to->set_position(p_from->get_position() - p_origin);
	p_to->set_global_position(p_from->get_global_position());
	p_to->set_button_mask(p_from->get_button_mask());
}

Ref<InputEventMouse> InputEventMouseButton::localized(const Vector2 &p_origin) const {
	Ref<InputEventMouseButton> out = memnew(InputEventMouseButton);
	copy_mouse(out.ptr(), this, p_origin);
	out->button_index = button_index;
	out->pressed = pressed;
	out->double_click = double_click;
	out->factor = factor;
	return out;
}

void InputEventMouseButton::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_pressed", "pressed"), &InputEventMouseButton::set_pressed);
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "pressed"), "set_pressed", "is_pressed");
	UI_BIND(InputEventMouseButton, Variant::INT, button_index);
	UI_BIND_BOOL(InputEventMouseButton, double_click);
	UI_BIND(InputEventMouseButton, Variant::FLOAT, factor);
}

Ref<InputEventMouse> InputEventMouseMotion::localized(const Vector2 &p_origin) const {
	Ref<InputEventMouseMotion> out = memnew(InputEventMouseMotion);
	copy_mouse(out.ptr(), this, p_origin);
	out->relative = relative;
	return out;
}

void InputEventMouseMotion::_bind_methods() {
	UI_BIND(InputEventMouseMotion, Variant::VECTOR2, relative);
}
