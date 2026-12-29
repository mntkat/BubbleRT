#include "resources.h"

#include "../core/scene_tree.h"
#include "../project/fs.h"
#include "canvas.h"

#include <ctype.h>
#include <string.h>

// Resource

void Resource::emit_changed() {
	emit_signal("changed");
	Canvas::queue_redraw();
}

void Resource::_bind_methods() {
	UI_BIND(Resource, Variant::STRING, resource_path);
	UI_BIND(Resource, Variant::STRING, resource_name);
	ADD_SIGNAL(MethodInfo("changed"));
}

// Texture2D

void Texture2D::set_image(const Image &p_image) {
	image = p_image;
	handle.unref();
	failed = false;
	emit_changed();
}

bool Texture2D::load_png(const String &p_bytes) {
	Image decoded;
	String error;
	if (!png_decode(p_bytes, decoded, error)) {
		ERR_PRINT((get_resource_path().empty() ? String() : get_resource_path() + ": ") + error + ".");
		return false;
	}
	set_image(decoded);
	return true;
}

Variant Texture2D::_create_from_rgba(int p_width, int p_height, const String &p_rgba) {
	ERR_FAIL_COND_V_MSG(p_width <= 0 || p_height <= 0 || p_rgba.size() != (size_t)p_width * p_height * 4, Variant(),
			"The data must be width * height * 4 bytes.");
	Image img;
	img.width = p_width;
	img.height = p_height;
	img.rgba = p_rgba;
	Ref<Texture2D> texture = memnew(Texture2D);
	texture->set_image(img);
	return texture;
}

Object *Texture2D::get_handle() {
	if (handle.is_null() && !failed && image.width > 0) {
		Variant args[4] = { image.width, image.height, image.rgba, true };
		handle = Ref<RefCounted>(Render::call("create_texture", args, 4));
		if (handle.is_null()) {
			failed = true;
			ERR_PRINT("Cannot create a texture: " + Render::get_error());
		}
	}
	return handle.ptr();
}

void Texture2D::draw(const Rect2 &p_rect, const Color &p_modulate) {
	Canvas::draw_texture(this, p_rect, Rect2(Vector2(), get_size()), p_modulate);
}

void Texture2D::_bind_methods() {
	ClassDB::bind_method(D_METHOD("get_width"), &Texture2D::get_width);
	ClassDB::bind_method(D_METHOD("get_height"), &Texture2D::get_height);
	ClassDB::bind_method(D_METHOD("get_size"), &Texture2D::get_size);
	ClassDB::bind_method(D_METHOD("load_png", "bytes"), &Texture2D::_load_png_bind);
	ClassDB::bind_method(D_METHOD("get_renderer_texture"), &Texture2D::get_handle);
	ClassDB::bind_static_method("Texture2D", D_METHOD("create_from_rgba", "width", "height", "rgba"),
			&Texture2D::_create_from_rgba);
}

// Font

Font::Font() :
		font_weight(0), font_italic(false) {}

Font::~Font() {
	_clear();
}

String Font::get_default_name() {
#ifdef __APPLE__
	return "Lucida Grande";
#else
	return "Tahoma";
#endif
}

void Font::_clear() {
	for (int i = sizes.first(); i != -1; i = sizes.next(i)) {
		delete sizes.value_at(i);
	}
	sizes.clear();
	ThemeDB::bump_generation();
}

Font::Size *Font::_get_size(int p_size) const {
	int size = fz_clamp(p_size, 1, 512);
	Size **found = sizes.getptr(size);
	if (found) {
		return *found;
	}
	Size *s = new Size;
	s->ascent = size;
	s->descent = (size + 2) / 4;
	for (int i = 0; i < 256; i++) {
		s->advances[i] = -1;
	}
	if (Render::is_available()) {
		Variant args[4] = { data.empty() ? (font_name.empty() ? get_default_name() : font_name) : data, size, font_weight,
			font_italic };
		s->handle = Ref<RefCounted>(Render::call("load_font", args, 4));
		if (s->handle.is_valid()) {
			s->ascent = Render::call("font_ascent", s->handle).as_int32();
			s->descent = Render::call("font_descent", s->handle).as_int32();
		} else {
			ERR_PRINT("Cannot load a font: " + Render::get_error());
		}
	}
	sizes.insert(size, s);
	return s;
}

int Font::get_char_advance(int p_codepoint, int p_size) const {
	Size *s = _get_size(p_size);
	bool cached = p_codepoint >= 0 && p_codepoint < 256;
	if (cached && s->advances[p_codepoint] >= 0) {
		return s->advances[p_codepoint];
	}
	int advance;
	if (p_codepoint == '\t') {
		advance = get_char_advance(' ', p_size) * 4;
	} else if (s->handle.is_valid()) {
		Variant args[2] = { s->handle, p_codepoint };
		advance = Render::call("char_advance", args, 2).as_int32();
	} else {
		advance = fz_max(p_size / 2, 1); // Without a Renderer: made up, but always the same.
	}
	if (cached) {
		s->advances[p_codepoint] = advance;
	}
	return advance;
}

int Font::get_string_width(const String &p_text, int p_size) const {
	int width = 0;
	for (size_t i = 0; i < p_text.size();) {
		width += get_char_advance((int)utf8_next(p_text, i), p_size);
	}
	return width;
}

void Font::_bind_methods() {
	UI_BIND(Font, Variant::STRING, data);
	UI_BIND(Font, Variant::STRING, font_name);
	UI_BIND(Font, Variant::INT, font_weight);
	UI_BIND_BOOL(Font, font_italic);
	ClassDB::bind_method(D_METHOD("get_ascent", "font_size"), &Font::get_ascent);
	ClassDB::bind_method(D_METHOD("get_descent", "font_size"), &Font::get_descent);
	ClassDB::bind_method(D_METHOD("get_height", "font_size"), &Font::get_height);
	ClassDB::bind_method(D_METHOD("get_string_size", "text", "font_size"), &Font::get_string_size);
}

// StyleBox

int side_from_property(const String &p_property, const char *p_prefix) {
	static const char *const names[] = { "left", "top", "right", "bottom" };
	if (!str_begins_with(p_property, p_prefix)) {
		return -1;
	}
	String side = p_property.substr(strlen(p_prefix));
	for (int i = 0; i < 4; i++) {
		if (side == names[i]) {
			return i;
		}
	}
	return -1;
}

StyleBox::StyleBox() {
	for (int i = 0; i < 4; i++) {
		content_margin[i] = -1;
	}
}

void StyleBox::set_content_margin(int p_side, float p_offset) {
	ERR_FAIL_INDEX(p_side, 4);
	content_margin[p_side] = p_offset;
	emit_changed();
}

void StyleBox::set_content_margin_all(float p_offset) {
	for (int i = 0; i < 4; i++) {
		content_margin[i] = p_offset;
	}
	emit_changed();
}

float StyleBox::get_content_margin(int p_side) const {
	ERR_FAIL_INDEX_V(p_side, 4, 0);
	return content_margin[p_side];
}

float StyleBox::get_margin(int p_side) const {
	ERR_FAIL_INDEX_V(p_side, 4, 0);
	return content_margin[p_side] < 0 ? _get_style_margin(p_side) : content_margin[p_side];
}

Vector2 StyleBox::get_minimum_size() const {
	return Vector2(get_margin(SIDE_LEFT) + get_margin(SIDE_RIGHT), get_margin(SIDE_TOP) + get_margin(SIDE_BOTTOM));
}

Rect2 StyleBox::get_inner_rect(const Rect2 &p_rect) const {
	return Rect2(p_rect.position + get_offset(), (p_rect.size - get_minimum_size()).max(Vector2()));
}

bool StyleBox::_set(const StringName &p_name, const Variant &p_value) {
	int side = side_from_property(p_name.str(), "content_margin_");
	if (side < 0) {
		return false;
	}
	set_content_margin(side, (float)p_value.as_float());
	return true;
}

bool StyleBox::_get(const StringName &p_name, Variant &r_ret) const {
	int side = side_from_property(p_name.str(), "content_margin_");
	if (side < 0) {
		return false;
	}
	r_ret = content_margin[side];
	return true;
}

void StyleBox::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_content_margin", "margin", "offset"), &StyleBox::set_content_margin);
	ClassDB::bind_method(D_METHOD("get_content_margin", "margin"), &StyleBox::get_content_margin);
	ClassDB::bind_method(D_METHOD("set_content_margin_all", "offset"), &StyleBox::set_content_margin_all);
	ClassDB::bind_method(D_METHOD("get_margin", "margin"), &StyleBox::get_margin);
	ClassDB::bind_method(D_METHOD("get_minimum_size"), &StyleBox::get_minimum_size);
}

// Draws a region of a texture as a nine-patch: the corners keep their size.
static void draw_nine_patch(Texture2D *p_texture, const Rect2 &p_rect, const Rect2 &p_region, const float p_margin[4],
		bool p_center, const Color &p_color) {
	// A rectangle smaller than its corners shrinks them.
	float sx = fz_min(1.0f, p_rect.size.x / fz_max(p_margin[0] + p_margin[2], 1.0f));
	float sy = fz_min(1.0f, p_rect.size.y / fz_max(p_margin[1] + p_margin[3], 1.0f));
	Vector2 end = p_rect.get_end(), region_end = p_region.get_end();
	float dx[4] = { p_rect.position.x, p_rect.position.x + p_margin[0] * sx, end.x - p_margin[2] * sx, end.x };
	float dy[4] = { p_rect.position.y, p_rect.position.y + p_margin[1] * sy, end.y - p_margin[3] * sy, end.y };
	float tx[4] = { p_region.position.x, p_region.position.x + p_margin[0], region_end.x - p_margin[2], region_end.x };
	float ty[4] = { p_region.position.y, p_region.position.y + p_margin[1], region_end.y - p_margin[3], region_end.y };
	for (int y = 0; y < 3; y++) {
		for (int x = 0; x < 3; x++) {
			if (x == 1 && y == 1 && !p_center) {
				continue;
			}
			Canvas::draw_texture(p_texture, Rect2(dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y]),
					Rect2(tx[x], ty[y], tx[x + 1] - tx[x], ty[y + 1] - ty[y]), p_color);
		}
	}
}

// StyleBoxFlat

StyleBoxFlat::StyleBoxFlat() :
		bg_color(0.6f, 0.6f, 0.6f), border_color(0.8f, 0.8f, 0.8f), draw_center(true) {
	for (int i = 0; i < 4; i++) {
		border_width[i] = corner_radius[i] = 0;
		expand_margin[i] = patch[i] = 0;
	}
}

void StyleBoxFlat::_style_changed() {
	baked.unref();
	emit_changed();
}

void StyleBoxFlat::set_border_width(int p_side, int p_width) {
	ERR_FAIL_INDEX(p_side, 4);
	border_width[p_side] = p_width;
	_style_changed();
}

int StyleBoxFlat::get_border_width(int p_side) const {
	ERR_FAIL_INDEX_V(p_side, 4, 0);
	return border_width[p_side];
}

void StyleBoxFlat::set_border_width_all(int p_width) {
	for (int i = 0; i < 4; i++) {
		border_width[i] = p_width;
	}
	_style_changed();
}

void StyleBoxFlat::set_corner_radius(int p_corner, int p_radius) {
	ERR_FAIL_INDEX(p_corner, 4);
	corner_radius[p_corner] = p_radius;
	_style_changed();
}

int StyleBoxFlat::get_corner_radius(int p_corner) const {
	ERR_FAIL_INDEX_V(p_corner, 4, 0);
	return corner_radius[p_corner];
}

void StyleBoxFlat::set_corner_radius_all(int p_radius) {
	for (int i = 0; i < 4; i++) {
		corner_radius[i] = p_radius;
	}
	_style_changed();
}

void StyleBoxFlat::set_expand_margin_all(float p_size) {
	for (int i = 0; i < 4; i++) {
		expand_margin[i] = p_size;
	}
	_style_changed();
}

static int corner_from_property(const String &p_property) {
	static const char *const names[] = { "corner_radius_top_left", "corner_radius_top_right", "corner_radius_bottom_right",
		"corner_radius_bottom_left" };
	for (int i = 0; i < 4; i++) {
		if (p_property == names[i]) {
			return i;
		}
	}
	return -1;
}

bool StyleBoxFlat::_set(const StringName &p_name, const Variant &p_value) {
	int i;
	if ((i = side_from_property(p_name.str(), "border_width_")) >= 0) {
		border_width[i] = p_value.as_int32();
	} else if ((i = side_from_property(p_name.str(), "expand_margin_")) >= 0) {
		expand_margin[i] = (float)p_value.as_float();
	} else if ((i = corner_from_property(p_name.str())) >= 0) {
		corner_radius[i] = p_value.as_int32();
	} else {
		return false;
	}
	_style_changed();
	return true;
}

bool StyleBoxFlat::_get(const StringName &p_name, Variant &r_ret) const {
	int i;
	if ((i = side_from_property(p_name.str(), "border_width_")) >= 0) {
		r_ret = border_width[i];
	} else if ((i = side_from_property(p_name.str(), "expand_margin_")) >= 0) {
		r_ret = expand_margin[i];
	} else if ((i = corner_from_property(p_name.str())) >= 0) {
		r_ret = corner_radius[i];
	} else {
		return false;
	}
	return true;
}

void StyleBoxFlat::draw(const Rect2 &p_rect) const {
	Rect2 r = p_rect.grow_individual(expand_margin[0], expand_margin[1], expand_margin[2], expand_margin[3]);
	const int *c = corner_radius, *b = border_width;
	if (!c[0] && !c[1] && !c[2] && !c[3]) {
		Vector2 p = r.position, s = r.size;
		if (draw_center) {
			Canvas::fill_rect(Rect2(p.x + b[0], p.y + b[1], s.x - b[0] - b[2], s.y - b[1] - b[3]), bg_color);
		}
		Canvas::fill_rect(Rect2(p.x, p.y, s.x, (float)b[1]), border_color);
		Canvas::fill_rect(Rect2(p.x, p.y + s.y - b[3], s.x, (float)b[3]), border_color);
		Canvas::fill_rect(Rect2(p.x, p.y + b[1], (float)b[0], s.y - b[1] - b[3]), border_color);
		Canvas::fill_rect(Rect2(p.x + s.x - b[2], p.y + b[1], (float)b[2], s.y - b[1] - b[3]), border_color);
		return;
	}
	// Corners no larger than half the rectangle; a different limit bakes again.
	float limit = fz_max(1.0f, floorf(fz_min(r.size.x, r.size.y) / 2));
	float radii[4];
	for (int i = 0; i < 4; i++) {
		radii[i] = fz_min((float)c[i], limit);
	}
	float m[4] = { fz_max(fz_max(radii[0], radii[3]), (float)b[0]), fz_max(fz_max(radii[0], radii[1]), (float)b[1]),
		fz_max(fz_max(radii[1], radii[2]), (float)b[2]), fz_max(fz_max(radii[2], radii[3]), (float)b[3]) };
	if (baked.is_null() || memcmp(m, patch, sizeof(m)) != 0) {
		memcpy(patch, m, sizeof(m));
		// The middle is two pixels, so filtering finds the same color on both sides.
		Image img;
		img.create((int)(m[0] + m[2]) + 2, (int)(m[1] + m[3]) + 2);
		Rect2 outer(0, 0, (float)img.width, (float)img.height);
		Rect2 inner((float)b[0], (float)b[1], outer.size.x - b[0] - b[2], outer.size.y - b[1] - b[3]);
		float inner_radii[4] = { fz_max(0.0f, radii[0] - fz_max(b[0], b[1])), fz_max(0.0f, radii[1] - fz_max(b[2], b[1])),
			fz_max(0.0f, radii[2] - fz_max(b[2], b[3])), fz_max(0.0f, radii[3] - fz_max(b[0], b[3])) };
		bool bordered = b[0] || b[1] || b[2] || b[3];
		for (int y = 0; y < img.height; y++) {
			for (int x = 0; x < img.width; x++) {
				Vector2 p(x + 0.5f, y + 0.5f);
				float out = rounded_rect_coverage(p, outer, radii);
				float in = bordered ? rounded_rect_coverage(p, inner, inner_radii) : out;
				Color fill = draw_center ? bg_color : Color(border_color.r, border_color.g, border_color.b, 0);
				if (!bordered) {
					img.blend_pixel(x, y, fill, out);
					continue;
				}
				Color mixed = border_color.lerp(fill, in);
				mixed.a = border_color.a * (1 - in) + fill.a * in;
				img.blend_pixel(x, y, mixed, out);
			}
		}
		baked = Ref<Texture2D>(memnew(Texture2D));
		baked->init_image(img);
	}
	draw_nine_patch(baked.ptr(), r, Rect2(Vector2(), baked->get_size()), patch, true, Color(1, 1, 1, 1));
}

void StyleBoxFlat::_bind_methods() {
	UI_BIND(StyleBoxFlat, Variant::COLOR, bg_color);
	UI_BIND(StyleBoxFlat, Variant::COLOR, border_color);
	UI_BIND_BOOL(StyleBoxFlat, draw_center);
	ClassDB::bind_method(D_METHOD("set_border_width", "margin", "width"), &StyleBoxFlat::set_border_width);
	ClassDB::bind_method(D_METHOD("get_border_width", "margin"), &StyleBoxFlat::get_border_width);
	ClassDB::bind_method(D_METHOD("set_border_width_all", "width"), &StyleBoxFlat::set_border_width_all);
	ClassDB::bind_method(D_METHOD("set_corner_radius", "corner", "radius"), &StyleBoxFlat::set_corner_radius);
	ClassDB::bind_method(D_METHOD("get_corner_radius", "corner"), &StyleBoxFlat::get_corner_radius);
	ClassDB::bind_method(D_METHOD("set_corner_radius_all", "radius"), &StyleBoxFlat::set_corner_radius_all);
	ClassDB::bind_method(D_METHOD("set_expand_margin_all", "size"), &StyleBoxFlat::set_expand_margin_all);
}

// StyleBoxTexture

StyleBoxTexture::StyleBoxTexture() :
		modulate_color(1, 1, 1, 1), draw_center(true) {
	for (int i = 0; i < 4; i++) {
		texture_margin[i] = expand_margin[i] = 0;
	}
}

void StyleBoxTexture::set_texture_margin(int p_side, float p_size) {
	ERR_FAIL_INDEX(p_side, 4);
	texture_margin[p_side] = p_size;
	emit_changed();
}

float StyleBoxTexture::get_texture_margin(int p_side) const {
	ERR_FAIL_INDEX_V(p_side, 4, 0);
	return texture_margin[p_side];
}

void StyleBoxTexture::set_texture_margin_all(float p_size) {
	for (int i = 0; i < 4; i++) {
		texture_margin[i] = p_size;
	}
	emit_changed();
}

bool StyleBoxTexture::_set(const StringName &p_name, const Variant &p_value) {
	int i;
	if ((i = side_from_property(p_name.str(), "texture_margin_")) >= 0) {
		texture_margin[i] = (float)p_value.as_float();
	} else if ((i = side_from_property(p_name.str(), "expand_margin_")) >= 0) {
		expand_margin[i] = (float)p_value.as_float();
	} else {
		return false;
	}
	emit_changed();
	return true;
}

bool StyleBoxTexture::_get(const StringName &p_name, Variant &r_ret) const {
	int i;
	if ((i = side_from_property(p_name.str(), "texture_margin_")) >= 0) {
		r_ret = texture_margin[i];
	} else if ((i = side_from_property(p_name.str(), "expand_margin_")) >= 0) {
		r_ret = expand_margin[i];
	} else {
		return false;
	}
	return true;
}

void StyleBoxTexture::draw(const Rect2 &p_rect) const {
	if (texture.is_null()) {
		return;
	}
	Rect2 region = region_rect.has_area() ? region_rect : Rect2(Vector2(), texture->get_size());
	draw_nine_patch(texture.ptr(), p_rect.grow_individual(expand_margin[0], expand_margin[1], expand_margin[2], expand_margin[3]),
			region, texture_margin, draw_center, modulate_color);
}

void StyleBoxTexture::_bind_methods() {
	UI_BIND_RES(StyleBoxTexture, texture, "Texture2D");
	UI_BIND(StyleBoxTexture, Variant::RECT2, region_rect);
	UI_BIND(StyleBoxTexture, Variant::COLOR, modulate_color);
	UI_BIND_BOOL(StyleBoxTexture, draw_center);
	ClassDB::bind_method(D_METHOD("set_texture_margin", "margin", "size"), &StyleBoxTexture::set_texture_margin);
	ClassDB::bind_method(D_METHOD("get_texture_margin", "margin"), &StyleBoxTexture::get_texture_margin);
	ClassDB::bind_method(D_METHOD("set_texture_margin_all", "size"), &StyleBoxTexture::set_texture_margin_all);
}

// StyleBoxLine

void StyleBoxLine::draw(const Rect2 &p_rect) const {
	Rect2 r = p_rect;
	if (vertical) {
		r.position.x = floorf(r.position.x + (r.size.x - thickness) / 2);
		r.size.x = (float)thickness;
	} else {
		r.position.y = floorf(r.position.y + (r.size.y - thickness) / 2);
		r.size.y = (float)thickness;
	}
	Canvas::fill_rect(r, color);
}

void StyleBoxLine::_bind_methods() {
	UI_BIND(StyleBoxLine, Variant::COLOR, color);
	UI_BIND(StyleBoxLine, Variant::INT, thickness);
	UI_BIND_BOOL(StyleBoxLine, vertical);
}

// StyleBoxBarberPole

void StyleBoxBarberPole::draw(const Rect2 &p_rect) const {
	if (base.is_valid()) {
		base->draw(p_rect);
	}
	Rect2 inner = p_rect.grow(-stripe_inset);
	if (!Canvas::is_drawing() || !inner.has_area() || stripe_color.a <= 0) {
		return;
	}
	float period = fz_max(stripe_period, 2.0f), offset = 0;
	if (scroll_speed != 0) {
		double now = SceneTree::get_ticks_msec();
		offset = (float)Math::fposmod(now / 1000 * scroll_speed, (double)period);
		Canvas::queue_redraw_at(now + 30);
	}
	CanvasState saved = Canvas::get_state();
	Rect2 window(inner.position + saved.origin, inner.size);
	Canvas::get_state().clip = saved.clip.intersection(window);
	// Bands where x - y - offset is in [k * period, k * period + period / 2).
	float top = inner.position.y, bottom = inner.get_end().y;
	int first = (int)floorf((inner.position.x - bottom - offset) / period) - 1;
	int last = (int)ceilf((inner.get_end().x - top - offset) / period);
	for (int k = first; k <= last; k++) {
		float c = k * period + offset;
		std::vector<Vector2> band;
		band.push_back(Vector2(top + c, top));
		band.push_back(Vector2(top + c + period / 2, top));
		band.push_back(Vector2(bottom + c + period / 2, bottom));
		band.push_back(Vector2(bottom + c, bottom));
		Canvas::fill_polygon(band, stripe_color);
	}
	Canvas::set_state(saved);
}

void StyleBoxBarberPole::_bind_methods() {
	UI_BIND_RES(StyleBoxBarberPole, base, "StyleBox");
	UI_BIND(StyleBoxBarberPole, Variant::COLOR, stripe_color);
	UI_BIND(StyleBoxBarberPole, Variant::FLOAT, stripe_inset);
	UI_BIND(StyleBoxBarberPole, Variant::FLOAT, stripe_period);
	UI_BIND(StyleBoxBarberPole, Variant::FLOAT, scroll_speed);
}

// ResourceLoader

// Not destroyed at exit(), when the classes may be gone already.
static Ref<IoManager> &loader_io = *new Ref<IoManager>;
static ResourceLoader::ProviderFunc loader_provider = NULL;
static OrderedHashMap<String, Ref<Resource> > *loader_cache = NULL;

void ResourceLoader::set_io(const Ref<IoManager> &p_io) {
	loader_io = p_io;
	// Another app's files may have the same paths.
	delete loader_cache;
	loader_cache = NULL;
	ThemeDB::cleanup();
}

void ResourceLoader::set_provider(ProviderFunc p_provider) {
	loader_provider = p_provider;
}

void ResourceLoader::cleanup() {
	set_io(Ref<IoManager>());
	loader_provider = NULL;
}

bool ResourceLoader::load_bytes(const String &p_path, String &r_bytes) {
	if (p_path.find("://") == String::npos) {
		return fs_read_file(p_path, r_bytes);
	}
	if (loader_io.is_null() && loader_provider) {
		ProviderFunc provider = loader_provider;
		loader_provider = NULL;
		loader_io = provider();
	}
	return loader_io.is_valid() && loader_io->is_virtual_path(p_path) && loader_io->file_exists(p_path) &&
			loader_io->load_bytes(p_path, r_bytes);
}

bool ResourceLoader::_exists_bind(const String &p_path) {
	String bytes;
	return load_bytes(p_path, bytes);
}

Ref<Resource> ResourceLoader::load_resource(const String &p_path, bool p_quiet) {
	if (!loader_cache) {
		loader_cache = new OrderedHashMap<String, Ref<Resource> >;
	}
	Ref<Resource> *cached = loader_cache->getptr(p_path);
	if (cached) {
		return *cached;
	}
	String bytes;
	Ref<Resource> out;
	if (!load_bytes(p_path, bytes)) {
		ERR_FAIL_COND_V_MSG(!p_quiet, out, "Cannot read " + p_path + ".");
		return out;
	}
	String ext = str_to_lower(path_get_extension(p_path));
	if (ext == "png") {
		Ref<Texture2D> texture = memnew(Texture2D);
		texture->set_resource_path(p_path);
		if (texture->load_png(bytes)) {
			out = texture;
		}
	} else if (ext == "ttf" || ext == "otf") {
		Ref<Font> font = memnew(Font);
		font->set_data(bytes);
		out = font;
	} else if (ext == "tres") {
		out = parse_tres(bytes, p_path);
	} else {
		ERR_PRINT("Cannot load " + p_path + ": resources are .png, .ttf, .otf and .tres files.");
	}
	if (out.is_valid()) {
		out->set_resource_path(p_path);
		if (!loader_cache) { // Loading may have gone through set_io().
			loader_cache = new OrderedHashMap<String, Ref<Resource> >;
		}
		loader_cache->insert(p_path, out);
	}
	return out;
}

namespace {

// Godot's text resources: [section key=value ...] headers with name = value lines under them.
struct TresParser {
	const String &s;
	size_t pos;
	String path;
	OrderedHashMap<String, Variant> ext, sub;
	String error;

	TresParser(const String &p_text, const String &p_path) :
			s(p_text), pos(0), path(p_path) {}

	void skip(bool p_lines = true) {
		while (pos < s.size()) {
			char c = s[pos];
			if (c == ';') {
				while (pos < s.size() && s[pos] != '\n') {
					pos++;
				}
			} else if (c == ' ' || c == '\t' || c == '\r' || (p_lines && c == '\n')) {
				pos++;
			} else {
				break;
			}
		}
	}
	bool fail(const String &p_message) {
		if (error.empty()) {
			int line = 1;
			for (size_t i = 0; i < pos && i < s.size(); i++) {
				line += s[i] == '\n';
			}
			error = path + ":" + itos(line) + ": " + p_message;
		}
		return false;
	}
	bool take(char p_char) {
		skip();
		if (pos < s.size() && s[pos] == p_char) {
			pos++;
			return true;
		}
		return false;
	}
	String word() {
		size_t from = pos;
		while (pos < s.size() && (isalnum((unsigned char)s[pos]) || strchr("_/.-+:@", s[pos]))) {
			pos++;
		}
		return s.substr(from, pos - from);
	}
	bool string(String &r_out) {
		pos++;
		while (pos < s.size() && s[pos] != '"') {
			if (s[pos] == '\\' && pos + 1 < s.size()) {
				char c = s[++pos];
				r_out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
				pos++;
			} else {
				r_out += s[pos++];
			}
		}
		if (pos >= s.size()) {
			return fail("Unterminated string");
		}
		pos++;
		return true;
	}

	bool value(Variant &r_out) {
		skip();
		if (pos >= s.size()) {
			return fail("Expected a value");
		}
		char c = s[pos];
		if (c == '&' || c == '^') {
			c = ++pos < s.size() ? s[pos] : '\0';
		}
		if (c == '"') {
			String text;
			if (!string(text)) {
				return false;
			}
			r_out = text;
			return true;
		}
		if (c == '[') {
			pos++;
			Array items;
			while (!take(']')) {
				Variant item;
				if (!value(item)) {
					return false;
				}
				items.push_back(item);
				take(',');
			}
			r_out = items;
			return true;
		}
		if (c == '{') {
			pos++;
			Dictionary items;
			while (!take('}')) {
				Variant key, item;
				if (!value(key) || !take(':') || !value(item)) {
					return fail("Expected a dictionary");
				}
				items.set(key, item);
				take(',');
			}
			r_out = items;
			return true;
		}
		String w = word();
		if (w.empty()) {
			return fail("Unexpected character");
		}
		if (isdigit((unsigned char)w[0]) || w[0] == '-' || w[0] == '+' || w[0] == '.') {
			if (w.find_first_of(".eE") == String::npos) {
				r_out = str_to_int(w);
			} else {
				r_out = str_to_float(w);
			}
			return true;
		}
		if (w == "true" || w == "false") {
			r_out = w == "true";
			return true;
		}
		if (w == "null" || w == "nil" || w == "inf" || w == "nan") {
			r_out = Variant();
			return true;
		}
		if (!take('(')) {
			return fail("Unknown value '" + w + "'");
		}
		Array args;
		while (!take(')')) {
			Variant arg;
			if (!value(arg)) {
				return false;
			}
			args.push_back(arg);
			take(',');
		}
		float f[4] = { 0, 0, 0, 1 };
		for (int i = 0; i < 4 && i < args.size(); i++) {
			f[i] = (float)args.get(i).as_float();
		}
		if (w == "Color") {
			r_out = Color(f[0], f[1], f[2], f[3]);
		} else if (w == "Vector2") {
			r_out = Vector2(f[0], f[1]);
		} else if (w == "Vector2i") {
			r_out = Vector2i((int)f[0], (int)f[1]);
		} else if (w == "Rect2") {
			r_out = Rect2(f[0], f[1], f[2], args.size() > 3 ? f[3] : 0);
		} else if ((w == "ExtResource" || w == "SubResource") && args.size() == 1) {
			const Variant *found = (w[0] == 'E' ? ext : sub).getptr(args.get(0).as_string());
			if (!found) {
				return fail("Unknown resource " + args.get(0).as_string());
			}
			r_out = *found;
		} else if (w == "PackedStringArray") {
			r_out = args;
		} else {
			r_out = Variant(); // A type the runtime does not have.
		}
		return true;
	}

	struct Section {
		String name;
		OrderedHashMap<String, Variant> attributes;
		std::vector<std::pair<String, Variant> > properties;
	};

	bool section(Section &r_out) {
		if (!take('[')) {
			return fail("Expected a [section]");
		}
		r_out.name = word();
		while (!take(']')) {
			String key = word();
			Variant v;
			if (key.empty() || !take('=') || !value(v)) {
				return fail("Expected name=value");
			}
			r_out.attributes.insert(key, v);
		}
		while (true) {
			skip();
			if (pos >= s.size() || s[pos] == '[') {
				return true;
			}
			String key;
			if (s[pos] == '"') {
				if (!string(key)) {
					return false;
				}
			} else {
				key = word();
			}
			Variant v;
			if (key.empty() || !take('=') || !value(v)) {
				return fail("Expected name = value");
			}
			r_out.properties.push_back(std::make_pair(key, v));
		}
	}

	String attribute(const Section &p_section, const String &p_name) {
		const Variant *v = p_section.attributes.getptr(p_name);
		return v ? v->as_string() : String();
	}

	Ref<Resource> build(const Section &p_section, String p_type) {
		for (size_t i = 0; i < p_section.properties.size(); i++) {
			// The one script the bundled themes use is a class here.
			if (p_section.properties[i].first == "script" &&
					p_section.properties[i].second.as_string().find("StyleBoxBarberPole") != String::npos) {
				p_type = "StyleBoxBarberPole";
			}
		}
		bool system_font = p_type == "SystemFont"; // A Font with the first of its font_names, or the default one.
		if (system_font) {
			p_type = "Font";
		}
		if (!ClassDB::is_parent_class(p_type, "Resource")) {
			return Ref<Resource>();
		}
		Ref<Resource> out = Object::cast_to<Resource>(ClassDB::instantiate(p_type));
		if (system_font && out.is_valid()) {
			bool valid;
			out->set("font_name", Font::get_default_name(), &valid);
		}
		for (size_t i = 0; out.is_valid() && i < p_section.properties.size(); i++) {
			bool valid;
			const Variant &v = p_section.properties[i].second;
			if (system_font && p_section.properties[i].first == "font_names" && v.get_type() == Variant::ARRAY && v.as_array().size()) {
				out->set("font_name", v.as_array().get(0), &valid);
			} else if (p_section.properties[i].first != "script") {
				out->set(p_section.properties[i].first, p_section.properties[i].second, &valid);
			}
		}
		return out;
	}

	Ref<Resource> parse() {
		String type;
		while (true) {
			skip();
			if (pos >= s.size()) {
				break;
			}
			Section sec;
			if (!section(sec)) {
				break;
			}
			if (sec.name == "gd_resource") {
				type = attribute(sec, "type");
			} else if (sec.name == "ext_resource") {
				String file = attribute(sec, "path"), kind = attribute(sec, "type");
				if (str_begins_with(file, "res://")) {
					// The root this file is under.
					size_t root = path.find("://");
					file = (root == String::npos ? String() : path.substr(0, root + 3)) + file.substr(6);
				} else if (file.find("://") == String::npos) {
					file = path_join(path_get_base_dir(path), file);
				}
				if (kind == "Script") {
					ext.insert(attribute(sec, "id"), file);
				} else {
					ext.insert(attribute(sec, "id"), ResourceLoader::load_resource(file));
				}
			} else if (sec.name == "sub_resource") {
				sub.insert(attribute(sec, "id"), build(sec, attribute(sec, "type")));
			} else if (sec.name == "resource") {
				return build(sec, type);
			}
		}
		fail("There is no [resource] section");
		return Ref<Resource>();
	}
};

} // namespace

Ref<Resource> ResourceLoader::parse_tres(const String &p_text, const String &p_path) {
	TresParser parser(p_text, p_path);
	Ref<Resource> out = parser.parse();
	if (!parser.error.empty()) {
		ERR_PRINT(parser.error + ".");
	}
	return out;
}

void ResourceLoader::_bind_methods() {
	ClassDB::bind_static_method("ResourceLoader", D_METHOD("load", "path"), &ResourceLoader::_load_bind);
	ClassDB::bind_static_method("ResourceLoader", D_METHOD("exists", "path"), &ResourceLoader::_exists_bind);
}
