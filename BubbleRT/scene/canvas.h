// canvas.h - drawing for the scene classes, over the Renderer extension's class.
//
// Without the extension (or a window) measuring text still works, with made-up widths, and
// drawing does nothing, so layouts can be tested anywhere.
#ifndef FZ_CANVAS_H
#define FZ_CANVAS_H

#include "../core/math_types.h"
#include "../core/variant.h"

#include <vector>

class Font;
class Texture2D;

class Render {
public:
	// Whether the Renderer class is there.
	static bool is_available();
	static Variant call(const char *p_method, const Variant *p_args = NULL, int p_argcount = 0);
	static Variant call(const char *p_method, const Variant &p_arg) { return call(p_method, &p_arg, 1); }
	static String get_error() { return call("get_error").as_string(); }
};

struct CanvasState {
	Vector2 origin;
	Rect2 clip; // In window coordinates.
	Color modulate;
	CanvasState() :
			modulate(1, 1, 1, 1) {}
};

// Draws in the coordinates of the item being drawn. Rectangles are snapped to whole pixels.
class Canvas {
	static CanvasState state;
	static bool drawing;
	static bool dirty;
	static double redraw_at;

public:
	static void begin(const Vector2 &p_size);
	static void end() { drawing = false; }
	static bool is_drawing() { return drawing; }
	static CanvasState &get_state() { return state; }
	static void set_state(const CanvasState &p_state) { state = p_state; }

	// Every window is drawn again at the next frame, for what they share, such as themes. A
	// change in one control is its window's: see CanvasItem::queue_redraw().
	static void queue_redraw() { dirty = true; }
	static bool take_dirty();
	// While drawing: the window is to be drawn again at a time (SceneTree::get_ticks_msec()), for
	// things that move by themselves. 0 is never.
	static void queue_redraw_at(double p_msec);
	static double take_redraw_at();

	static void fill_rect(const Rect2 &p_rect, const Color &p_color);
	static void draw_rect_outline(const Rect2 &p_rect, const Color &p_color, float p_width);
	static void draw_line(const Vector2 &p_from, const Vector2 &p_to, const Color &p_color, float p_width);
	// A convex polygon.
	static void fill_polygon(const std::vector<Vector2> &p_points, const Color &p_color);
	static void draw_texture(Texture2D *p_texture, const Rect2 &p_rect, const Rect2 &p_region, const Color &p_color);
	// One line, with p_position at the start of its baseline. p_turn is 1 to write downwards and -1 upwards.
	static void draw_string(Font *p_font, const Vector2 &p_position, const String &p_text, int p_size, const Color &p_color,
			int p_turn = 0);
};

// UTF-8. Bytes that are not UTF-8 give U+FFFD.
uint32_t utf8_next(const String &p_text, size_t &r_pos);
void utf8_append(String &r_text, uint32_t p_codepoint);
void utf8_decode(const String &p_text, std::vector<uint32_t> &r_codepoints);
String utf8_encode(const std::vector<uint32_t> &p_codepoints, int p_from, int p_to);

#endif
