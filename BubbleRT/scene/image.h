// image.h - PNG files to RGBA pixels, and a small anti-aliased painter for the built-in icons.
#ifndef FZ_SCENE_IMAGE_H
#define FZ_SCENE_IMAGE_H

#include "../core/math_types.h"

#include <vector>

struct Image {
	int width, height;
	String rgba; // width * height * 4 bytes, the top row first.

	Image() :
			width(0), height(0) {}
	void create(int p_width, int p_height);

	// Shapes, in pixels, blended over what is there.
	void fill_rounded_rect(const Rect2 &p_rect, float p_radius, const Color &p_color);
	void fill_polygon(const Vector2 *p_points, int p_count, const Color &p_color);
	void draw_polyline(const Vector2 *p_points, int p_count, float p_width, const Color &p_color);
	void blend_pixel(int p_x, int p_y, const Color &p_color, float p_coverage);
};

// Raw deflate data. p_expected is a guess at the output's size, and r_out is limited to
// p_max bytes.
bool inflate_bytes(const uint8_t *p_data, size_t p_size, size_t p_expected, size_t p_max, String &r_out);

// 1 to 16 bits per channel, any color type, not interlaced.
bool png_decode(const String &p_data, Image &r_image, String &r_error);

// How much of the pixel around p_point is inside a rounded rectangle, 0 to 1. The radii are
// top left, top right, bottom right, bottom left.
float rounded_rect_coverage(const Vector2 &p_point, const Rect2 &p_rect, const float p_radii[4]);

#endif
