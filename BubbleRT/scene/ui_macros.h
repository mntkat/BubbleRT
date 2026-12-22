// ui_macros.h - shorthands for the many small properties of the scene classes.
#ifndef FZ_UI_MACROS_H
#define FZ_UI_MACROS_H

#include "../core/class_db.h"

// A field with a setter that runs m_refresh when the value changes, and a getter.
#define UI_FIELD(m_type, m_name, m_refresh)  \
	void set_##m_name(const m_type &p_value) { \
		if (m_name == p_value) {              \
			return;                           \
		}                                     \
		m_name = p_value;                     \
		m_refresh;                            \
	}                                         \
	m_type get_##m_name() const { return m_name; }

#define UI_FIELD_BOOL(m_name, m_refresh) \
	void set_##m_name(bool p_value) {    \
		if (m_name == p_value) {         \
			return;                      \
		}                                \
		m_name = p_value;                \
		m_refresh;                       \
	}                                    \
	bool is_##m_name() const { return m_name; }

#define UI_BIND_INFO(m_class, m_info, m_name)                                                 \
	ClassDB::bind_method(D_METHOD("set_" #m_name, #m_name), &m_class::set_##m_name);          \
	ClassDB::bind_method(D_METHOD("get_" #m_name), &m_class::get_##m_name);                   \
	ADD_PROPERTY(m_info, "set_" #m_name, "get_" #m_name)

#define UI_BIND(m_class, m_type, m_name) UI_BIND_INFO(m_class, PropertyInfo(m_type, #m_name), m_name)
// m_values: "Begin,Center,End", the names BXML takes for 0, 1, 2 ("Name:value" to set one).
#define UI_BIND_ENUM(m_class, m_name, m_values) \
	UI_BIND_INFO(m_class, PropertyInfo(Variant::INT, #m_name, PROPERTY_HINT_ENUM, m_values), m_name)
#define UI_BIND_RES(m_class, m_name, m_resource) \
	UI_BIND_INFO(m_class, PropertyInfo(Variant::OBJECT, #m_name, PROPERTY_HINT_RESOURCE_TYPE, m_resource), m_name)

#define UI_BIND_BOOL(m_class, m_name)                                                \
	ClassDB::bind_method(D_METHOD("set_" #m_name, #m_name), &m_class::set_##m_name); \
	ClassDB::bind_method(D_METHOD("is_" #m_name), &m_class::is_##m_name);            \
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, #m_name), "set_" #m_name, "is_" #m_name)

#endif
