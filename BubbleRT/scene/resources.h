// resources.h - the UI's shared data, as Godot's: Texture2D, Font, the StyleBoxes and Theme,
// and ResourceLoader, which reads them from .png, .ttf, .otf and .tres files.
#ifndef FZ_RESOURCES_H
#define FZ_RESOURCES_H

#include "../core/ref_counted.h"
#include "../io/io_manager.h"
#include "image.h"
#include "ui_macros.h"

class Resource : public RefCounted {
	FZCLASS(Resource, RefCounted)
	String resource_path;
	String resource_name;

protected:
	static void _bind_methods();
	void emit_changed();

public:
	Resource() {}
	UI_FIELD(String, resource_path, )
	UI_FIELD(String, resource_name, )
};

class Texture2D : public Resource {
	FZCLASS(Texture2D, Resource)
	Image image;
	Ref<RefCounted> handle; // The RendererTexture, made when first drawn.
	bool failed;

protected:
	static void _bind_methods();
	static Variant _create_from_rgba(int p_width, int p_height, const String &p_rgba);
	bool _load_png_bind(const String &p_bytes) { return load_png(p_bytes); }

public:
	Texture2D() :
			failed(false) {}
	void set_image(const Image &p_image);
	// Without the changed signal, for textures made while drawing.
	void init_image(const Image &p_image) { image = p_image; }
	const Image &get_image() const { return image; }
	bool load_png(const String &p_bytes);
	int get_width() const { return image.width; }
	int get_height() const { return image.height; }
	Vector2 get_size() const { return Vector2((float)image.width, (float)image.height); }
	// The Renderer extension's texture, or NULL if it cannot be made.
	Object *get_handle();
	void draw(const Rect2 &p_rect, const Color &p_modulate = Color(1, 1, 1, 1));
};

// A font file's data, or an installed font by name. Sizes are in pixels.
class Font : public Resource {
	FZCLASS(Font, Resource)
	struct Size {
		Ref<RefCounted> handle;
		int ascent, descent;
		int advances[256]; // -1 until asked for.
	};
	String data;
	String font_name;
	int font_weight;
	bool font_italic;
	mutable OrderedHashMap<int, Size *> sizes;

	void _clear();
	Size *_get_size(int p_size) const;

protected:
	static void _bind_methods();

public:
	Font();
	virtual ~Font();
	static String get_default_name(); // The system's font for user interfaces.
	UI_FIELD(String, data, _clear())
	UI_FIELD(String, font_name, _clear())
	UI_FIELD(int, font_weight, _clear())
	UI_FIELD_BOOL(font_italic, _clear())
	int get_ascent(int p_size) const { return _get_size(p_size)->ascent; }
	int get_descent(int p_size) const { return _get_size(p_size)->descent; }
	int get_height(int p_size) const { return get_ascent(p_size) + get_descent(p_size); }
	int get_char_advance(int p_codepoint, int p_size) const;
	int get_string_width(const String &p_text, int p_size) const;
	Vector2 get_string_size(const String &p_text, int p_size) const {
		return Vector2((float)get_string_width(p_text, p_size), (float)get_height(p_size));
	}
	Object *get_handle(int p_size) const { return _get_size(p_size)->handle.ptr(); }
};

// Sides are numbered as in Godot.
enum Side {
	SIDE_LEFT,
	SIDE_TOP,
	SIDE_RIGHT,
	SIDE_BOTTOM
};

// Per-side properties are named m_prefix + "left" and so on; finds the side, or -1.
int side_from_property(const String &p_property, const char *p_prefix);

class StyleBox : public Resource {
	FZCLASS(StyleBox, Resource)

protected:
	float content_margin[4]; // Negative: the style's own margin.
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	virtual float _get_style_margin(int p_side) const { return 0; }

public:
	StyleBox();
	void set_content_margin(int p_side, float p_offset);
	void set_content_margin_all(float p_offset);
	float get_content_margin(int p_side) const;
	float get_margin(int p_side) const;
	Vector2 get_minimum_size() const;
	Vector2 get_offset() const { return Vector2(get_margin(SIDE_LEFT), get_margin(SIDE_TOP)); }
	// The part of p_rect inside the margins.
	Rect2 get_inner_rect(const Rect2 &p_rect) const;
	virtual void draw(const Rect2 &p_rect) const {}
};

class StyleBoxEmpty : public StyleBox {
	FZCLASS(StyleBoxEmpty, StyleBox)
public:
	StyleBoxEmpty() {}
};

class StyleBoxFlat : public StyleBox {
	FZCLASS(StyleBoxFlat, StyleBox)
	Color bg_color, border_color;
	bool draw_center;
	int border_width[4];
	int corner_radius[4]; // Top left, top right, bottom right, bottom left.
	float expand_margin[4];
	mutable Ref<Texture2D> baked;
	mutable float patch[4];

	void _style_changed();

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	virtual float _get_style_margin(int p_side) const { return (float)border_width[p_side]; }

public:
	StyleBoxFlat();
	UI_FIELD(Color, bg_color, _style_changed())
	UI_FIELD(Color, border_color, _style_changed())
	UI_FIELD_BOOL(draw_center, _style_changed())
	void set_border_width(int p_side, int p_width);
	int get_border_width(int p_side) const;
	void set_border_width_all(int p_width);
	void set_corner_radius(int p_corner, int p_radius);
	int get_corner_radius(int p_corner) const;
	void set_corner_radius_all(int p_radius);
	void set_expand_margin_all(float p_size);
	virtual void draw(const Rect2 &p_rect) const;
};

class StyleBoxTexture : public StyleBox {
	FZCLASS(StyleBoxTexture, StyleBox)
	Ref<Texture2D> texture;
	Rect2 region_rect;
	Color modulate_color;
	bool draw_center;
	float texture_margin[4];
	float expand_margin[4];

protected:
	static void _bind_methods();
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;
	virtual float _get_style_margin(int p_side) const { return texture_margin[p_side]; }

public:
	StyleBoxTexture();
	UI_FIELD(Ref<Texture2D>, texture, emit_changed())
	UI_FIELD(Rect2, region_rect, emit_changed())
	UI_FIELD(Color, modulate_color, emit_changed())
	UI_FIELD_BOOL(draw_center, emit_changed())
	void set_texture_margin(int p_side, float p_size);
	float get_texture_margin(int p_side) const;
	void set_texture_margin_all(float p_size);
	virtual void draw(const Rect2 &p_rect) const;
};

class StyleBoxLine : public StyleBox {
	FZCLASS(StyleBoxLine, StyleBox)
	Color color;
	int thickness;
	bool vertical;

protected:
	static void _bind_methods();
	virtual float _get_style_margin(int p_side) const {
		return (p_side == SIDE_LEFT || p_side == SIDE_RIGHT) == vertical ? thickness / 2.0f : 0;
	}

public:
	StyleBoxLine() :
			thickness(1), vertical(false) {}
	UI_FIELD(Color, color, emit_changed())
	UI_FIELD(int, thickness, emit_changed())
	UI_FIELD_BOOL(vertical, emit_changed())
	virtual void draw(const Rect2 &p_rect) const;
};

// Diagonal stripes that scroll over another StyleBox, for progress bars.
class StyleBoxBarberPole : public StyleBox {
	FZCLASS(StyleBoxBarberPole, StyleBox)
	Ref<StyleBox> base;
	Color stripe_color;
	float stripe_inset, stripe_period, scroll_speed;

protected:
	static void _bind_methods();
	virtual float _get_style_margin(int p_side) const { return base.is_valid() ? base->get_margin(p_side) : 0; }

public:
	StyleBoxBarberPole() :
			stripe_color(1, 1, 1, 0.4f), stripe_inset(3), stripe_period(12), scroll_speed(40) {}
	UI_FIELD(Ref<StyleBox>, base, emit_changed())
	UI_FIELD(Color, stripe_color, emit_changed())
	UI_FIELD(float, stripe_inset, emit_changed())
	UI_FIELD(float, stripe_period, emit_changed())
	UI_FIELD(float, scroll_speed, emit_changed())
	virtual void draw(const Rect2 &p_rect) const;
};

// Named colors, constants, fonts, font sizes, icons and styles for each type of control.
class Theme : public Resource {
	FZCLASS(Theme, Resource)

public:
	enum DataType {
		DATA_TYPE_COLOR,
		DATA_TYPE_CONSTANT,
		DATA_TYPE_FONT,
		DATA_TYPE_FONT_SIZE,
		DATA_TYPE_ICON,
		DATA_TYPE_STYLEBOX,
		DATA_TYPE_MAX
	};

private:
	typedef OrderedHashMap<StringName, Variant> Items;
	OrderedHashMap<StringName, Items> items[DATA_TYPE_MAX];
	OrderedHashMap<StringName, StringName> variations;
	Ref<Font> default_font;
	int default_font_size;

protected:
	static void _bind_methods();
	// "Type/colors/name", as in .tres files.
	bool _set(const StringName &p_name, const Variant &p_value);
	bool _get(const StringName &p_name, Variant &r_ret) const;

#define THEME_ITEM(m_name, m_type, m_data, m_cast)                                                          \
	void set_##m_name(const StringName &p_name, const StringName &p_theme_type, const m_type &p_value) {    \
		set_item(m_data, p_name, p_theme_type, Variant(p_value));                                           \
	}                                                                                                       \
	m_type get_##m_name(const StringName &p_name, const StringName &p_theme_type) const {                   \
		const Variant *v = find_item(m_data, p_name, p_theme_type);                                         \
		return v ? m_cast : m_type();                                                                       \
	}                                                                                                       \
	bool has_##m_name(const StringName &p_name, const StringName &p_theme_type) const {                     \
		return find_item(m_data, p_name, p_theme_type) != NULL;                                             \
	}                                                                                                       \
	void clear_##m_name(const StringName &p_name, const StringName &p_theme_type) {                         \
		clear_item(m_data, p_name, p_theme_type);                                                           \
	}

public:
	Theme() :
			default_font_size(-1) {}

	void set_item(int p_data_type, const StringName &p_name, const StringName &p_theme_type, const Variant &p_value);
	const Variant *find_item(int p_data_type, const StringName &p_name, const StringName &p_theme_type) const;
	void clear_item(int p_data_type, const StringName &p_name, const StringName &p_theme_type);

	THEME_ITEM(color, Color, DATA_TYPE_COLOR, v->as_color())
	THEME_ITEM(constant, int, DATA_TYPE_CONSTANT, v->as_int32())
	THEME_ITEM(font, Ref<Font>, DATA_TYPE_FONT, Ref<Font>(*v))
	THEME_ITEM(font_size, int, DATA_TYPE_FONT_SIZE, v->as_int32())
	THEME_ITEM(icon, Ref<Texture2D>, DATA_TYPE_ICON, Ref<Texture2D>(*v))
	THEME_ITEM(stylebox, Ref<StyleBox>, DATA_TYPE_STYLEBOX, Ref<StyleBox>(*v))
#undef THEME_ITEM

	UI_FIELD(Ref<Font>, default_font, theme_changed())
	UI_FIELD(int, default_font_size, theme_changed())
	// p_type looks up what it lacks in p_base (see Control.theme_type_variation).
	void set_type_variation(const StringName &p_type, const StringName &p_base);
	StringName get_type_variation_base(const StringName &p_type) const;
	void merge_with(const Ref<Theme> &p_other);
	void theme_changed();
	// Whether its text is dark, on light backgrounds.
	bool is_light() const;
};

// The theme of controls that have none, picked by name from the bubblert library.
class ThemeDB : public Object {
	FZCLASS(ThemeDB, Object)

protected:
	static void _bind_methods();

public:
	ThemeDB() {}
	// The default theme; loads the "System" one at first. Null when there is none.
	static Ref<Theme> get_default_theme();
	static void set_default_theme(const Ref<Theme> &p_theme);
	// "System", "Light", "Dark", or one with an accent: "Dark Red". Null if there is none.
	static Ref<Theme> load_named(const String &p_name);
	static bool use_theme(const String &p_name);
	static Array get_theme_names();
	// What a complete theme has for each control, without files.
	static Ref<Theme> get_fallback_theme(bool p_light);
	// Icons drawn by code: "checked", "arrow", ... or null.
	static Ref<Texture2D> get_builtin_icon(const String &p_name, bool p_light, const Color &p_accent);
	// Counts theme changes, so windows know to lay out again.
	static int get_generation();
	static void bump_generation();
	static void cleanup();
};

class ResourceLoader : public Object {
	FZCLASS(ResourceLoader, Object)

protected:
	static void _bind_methods();

public:
	typedef Ref<IoManager> (*ProviderFunc)();

	ResourceLoader() {}
	// Where paths such as app://icon.png are looked up. Without one, p_provider is asked once.
	static void set_io(const Ref<IoManager> &p_io);
	static void set_provider(ProviderFunc p_provider);
	static bool load_bytes(const String &p_path, String &r_bytes);

	// A resource by path, shared by everyone who loads it. A failure prints an error (unless
	// p_quiet) and gives null.
	static Ref<Resource> load_resource(const String &p_path, bool p_quiet = false);
	static Ref<Resource> parse_tres(const String &p_text, const String &p_path);
	static Ref<Resource> _load_bind(const String &p_path) { return load_resource(p_path); }
	static bool _exists_bind(const String &p_path);
	static void cleanup();
};

#endif
