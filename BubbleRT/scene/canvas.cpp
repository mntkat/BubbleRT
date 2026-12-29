#include "canvas.h"

#include "../core/class_db.h"
#include "../core/scene_tree.h"
#include "resources.h"

CanvasState Canvas::state;
bool Canvas::drawing = false;
bool Canvas::dirty = true;
double Canvas::redraw_at = 0;

bool Render::is_available() {
	static StringName renderer("Renderer");
	return ClassDB::class_exists(renderer);
}

Variant Render::call(const char *p_method, const Variant *p_args, int p_argcount) {
	static StringName renderer("Renderer");
	const Variant *args[16];
	for (int i = 0; i < p_argcount && i < 16; i++) {
		args[i] = &p_args[i];
	}
	CallError error;
	return ClassDB::class_call_static(renderer, p_method, args, p_argcount, error);
}

void Canvas::begin(const Vector2 &p_size) {
	state = CanvasState();
	state.clip = Rect2(Vector2(), p_size);
	drawing = true;
}

void Canvas::queue_redraw_at(double p_msec) {
	if (redraw_at == 0 || p_msec < redraw_at) {
		redraw_at = p_msec;
	}
}

bool Canvas::take_dirty() {
	bool was = dirty;
	dirty = false;
	return was;
}

double Canvas::take_redraw_at() {
	double at = redraw_at;
	redraw_at = 0;
	return at;
}

static int to_rgb(const Color &p_color) {
	return (int)(p_color.to_rgba32() >> 8);
}

// The rectangle in window coordinates, snapped to pixels.
static Rect2 to_window(const Rect2 &p_rect, const Vector2 &p_origin) {
	Vector2 from = (p_rect.position + p_origin).round(), to = (p_rect.get_end() + p_origin).round();
	return Rect2(from, to - from);
}

void Canvas::fill_rect(const Rect2 &p_rect, const Color &p_color) {
	if (!drawing) {
		return;
	}
	Rect2 r = to_window(p_rect.abs(), state.origin).intersection(state.clip);
	Color c = (p_color * state.modulate).clamp();
	if (!r.has_area() || c.a <= 0) {
		return;
	}
	Variant args[6] = { r.position.x, r.position.y, r.size.x, r.size.y, to_rgb(c), c.a };
	Render::call("fill_rect", args, 6);
}

void Canvas::draw_rect_outline(const Rect2 &p_rect, const Color &p_color, float p_width) {
	Vector2 p = p_rect.position, s = p_rect.size;
	float w = fz_max(p_width, 1.0f);
	fill_rect(Rect2(p.x, p.y, s.x, w), p_color);
	fill_rect(Rect2(p.x, p.y + s.y - w, s.x, w), p_color);
	fill_rect(Rect2(p.x, p.y + w, w, s.y - w * 2), p_color);
	fill_rect(Rect2(p.x + s.x - w, p.y + w, w, s.y - w * 2), p_color);
}

void Canvas::draw_line(const Vector2 &p_from, const Vector2 &p_to, const Color &p_color, float p_width) {
	Vector2 d = p_to - p_from;
	float w = fz_max(p_width, 1.0f);
	if (d.is_zero_approx()) {
		return;
	}
	Vector2 n = d.normalized().orthogonal() * (w / 2);
	std::vector<Vector2> points;
	points.push_back(p_from + n);
	points.push_back(p_to + n);
	points.push_back(p_to - n);
	points.push_back(p_from - n);
	fill_polygon(points, p_color);
}

// Sutherland-Hodgman, one edge: keeps the side where axis * sign <= limit * sign.
static void clip_edge(std::vector<Vector2> &r_points, bool p_vertical, float p_limit, float p_sign) {
	std::vector<Vector2> out;
	for (size_t i = 0; i < r_points.size(); i++) {
		const Vector2 &a = r_points[i], &b = r_points[(i + 1) % r_points.size()];
		float da = ((p_vertical ? a.y : a.x) - p_limit) * p_sign, db = ((p_vertical ? b.y : b.x) - p_limit) * p_sign;
		if (da <= 0) {
			out.push_back(a);
		}
		if ((da < 0 && db > 0) || (da > 0 && db < 0)) {
			out.push_back(a.lerp(b, da / (da - db)));
		}
	}
	r_points.swap(out);
}

void Canvas::fill_polygon(const std::vector<Vector2> &p_points, const Color &p_color) {
	Color c = (p_color * state.modulate).clamp();
	if (!drawing || p_points.size() < 3 || c.a <= 0) {
		return;
	}
	std::vector<Vector2> points = p_points;
	for (size_t i = 0; i < points.size(); i++) {
		points[i] += state.origin;
	}
	Vector2 end = state.clip.get_end();
	clip_edge(points, false, state.clip.position.x, -1);
	clip_edge(points, false, end.x, 1);
	clip_edge(points, true, state.clip.position.y, -1);
	clip_edge(points, true, end.y, 1);
	for (size_t i = 2; i < points.size(); i++) {
		Variant args[8] = { points[0].x, points[0].y, points[i - 1].x, points[i - 1].y, points[i].x, points[i].y,
			to_rgb(c), c.a };
		Render::call("fill_triangle", args, 8);
	}
}

void Canvas::draw_texture(Texture2D *p_texture, const Rect2 &p_rect, const Rect2 &p_region, const Color &p_color) {
	if (!drawing || !p_texture) {
		return;
	}
	Rect2 full = to_window(p_rect, state.origin);
	Rect2 r = full.intersection(state.clip);
	Color c = (p_color * state.modulate).clamp();
	if (!r.has_area() || c.a <= 0) {
		return;
	}
	Object *handle = p_texture->get_handle();
	if (!handle) {
		return;
	}
	Vector2 scale = p_region.size / full.size;
	Vector2 from = p_region.position + (r.position - full.position) * scale;
	Vector2 size = r.size * scale;
	Variant args[11] = { Variant(handle), from.x, from.y, size.x, size.y, r.position.x, r.position.y, r.size.x, r.size.y,
		to_rgb(c), c.a };
	Render::call("draw_texture_region", args, 11);
}

void Canvas::draw_string(Font *p_font, const Vector2 &p_position, const String &p_text, int p_size, const Color &p_color,
		int p_turn) {
	Color c = (p_color * state.modulate).clamp();
	if (!drawing || !p_font || p_text.empty() || c.a <= 0 || !state.clip.has_area()) {
		return;
	}
	Object *handle = p_font->get_handle(p_size);
	if (!handle) {
		return;
	}
	Vector2 at = (p_position + state.origin).round();
	Rect2 clip = state.clip;
	if (p_turn) {
		// The text is at the origin of a turned space, where the clip rectangle is turned back.
		Variant offset[2] = { at.x, at.y };
		Render::call("push_transform");
		Render::call("translate", offset, 2);
		Render::call("rotate", p_turn > 0 ? 90.0 : -90.0);
		Vector2 from = clip.position - at, to = clip.get_end() - at;
		clip = Rect2(p_turn > 0 ? Vector2(from.y, -to.x) : Vector2(-to.y, from.x), Vector2(clip.size.y, clip.size.x));
		at = Vector2();
	}
	Variant args[10] = { Variant(handle), p_text, at.x, at.y, to_rgb(c), c.a, clip.position.x, clip.position.y, clip.size.x,
		clip.size.y };
	Render::call("draw_text", args, 10);
	if (p_turn) {
		Render::call("pop_transform");
	}
}

// UTF-8

uint32_t utf8_next(const String &p_text, size_t &r_pos) {
	uint8_t c = (uint8_t)p_text[r_pos++];
	int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
	if (more < 0 || r_pos + more > p_text.size()) {
		return 0xFFFD;
	}
	uint32_t cp = more ? c & (0x3F >> more) : c;
	while (more--) {
		uint8_t next = (uint8_t)p_text[r_pos];
		if ((next & 0xC0) != 0x80) {
			return 0xFFFD;
		}
		cp = cp << 6 | (next & 0x3F);
		r_pos++;
	}
	return cp;
}

void utf8_append(String &r_text, uint32_t p_codepoint) {
	uint32_t c = p_codepoint;
	if (c < 0x80) {
		r_text += (char)c;
	} else if (c < 0x800) {
		r_text += (char)(0xC0 | c >> 6);
		r_text += (char)(0x80 | (c & 0x3F));
	} else if (c < 0x10000) {
		r_text += (char)(0xE0 | c >> 12);
		r_text += (char)(0x80 | (c >> 6 & 0x3F));
		r_text += (char)(0x80 | (c & 0x3F));
	} else {
		r_text += (char)(0xF0 | c >> 18);
		r_text += (char)(0x80 | (c >> 12 & 0x3F));
		r_text += (char)(0x80 | (c >> 6 & 0x3F));
		r_text += (char)(0x80 | (c & 0x3F));
	}
}

void utf8_decode(const String &p_text, std::vector<uint32_t> &r_codepoints) {
	for (size_t i = 0; i < p_text.size();) {
		r_codepoints.push_back(utf8_next(p_text, i));
	}
}

String utf8_encode(const std::vector<uint32_t> &p_codepoints, int p_from, int p_to) {
	String out;
	for (int i = fz_max(p_from, 0); i < p_to && i < (int)p_codepoints.size(); i++) {
		utf8_append(out, p_codepoints[i]);
	}
	return out;
}
