// math_types.h - Vector2, Vector2i, Rect2, Rect2i and Color, with Godot's names and behavior.
#ifndef FZ_MATH_TYPES_H
#define FZ_MATH_TYPES_H

#include "math_funcs.h"

struct Vector2i;

struct Vector2 {
	real_t x;
	real_t y;

	Vector2() :
			x(0), y(0) {}
	Vector2(real_t p_x, real_t p_y) :
			x(p_x), y(p_y) {}
	explicit Vector2(const Vector2i &p_v);

	static Vector2 from_angle(real_t p_angle) { return Vector2(cosf(p_angle), sinf(p_angle)); }

	real_t length() const { return sqrtf(x * x + y * y); }
	real_t length_squared() const { return x * x + y * y; }
	void normalize();
	Vector2 normalized() const;
	bool is_normalized() const { return Math::is_equal_approx(length_squared(), 1.0f); }
	Vector2 limit_length(real_t p_len = 1.0f) const;
	real_t distance_to(const Vector2 &p_to) const { return (*this - p_to).length(); }
	real_t distance_squared_to(const Vector2 &p_to) const { return (*this - p_to).length_squared(); }
	Vector2 direction_to(const Vector2 &p_to) const { return (p_to - *this).normalized(); }
	real_t dot(const Vector2 &p_other) const { return x * p_other.x + y * p_other.y; }
	real_t cross(const Vector2 &p_other) const { return x * p_other.y - y * p_other.x; }
	real_t angle() const { return atan2f(y, x); }
	real_t angle_to(const Vector2 &p_to) const { return atan2f(cross(p_to), dot(p_to)); }
	real_t angle_to_point(const Vector2 &p_to) const { return (p_to - *this).angle(); }
	real_t aspect() const { return x / y; }
	Vector2 rotated(real_t p_by) const;
	Vector2 orthogonal() const { return Vector2(y, -x); }
	Vector2 abs() const { return Vector2(fabsf(x), fabsf(y)); }
	Vector2 sign() const { return Vector2(Math::sign(x), Math::sign(y)); }
	Vector2 floor() const { return Vector2(floorf(x), floorf(y)); }
	Vector2 ceil() const { return Vector2(ceilf(x), ceilf(y)); }
	Vector2 round() const { return Vector2(Math::round(x), Math::round(y)); }
	Vector2 min(const Vector2 &p_v) const { return Vector2(fz_min(x, p_v.x), fz_min(y, p_v.y)); }
	Vector2 max(const Vector2 &p_v) const { return Vector2(fz_max(x, p_v.x), fz_max(y, p_v.y)); }
	Vector2 clamp(const Vector2 &p_min, const Vector2 &p_max) const {
		return Vector2(fz_clamp(x, p_min.x, p_max.x), fz_clamp(y, p_min.y, p_max.y));
	}
	Vector2 snapped(const Vector2 &p_step) const { return Vector2(Math::snapped(x, p_step.x), Math::snapped(y, p_step.y)); }
	Vector2 posmod(real_t p_mod) const { return Vector2(Math::fposmod(x, p_mod), Math::fposmod(y, p_mod)); }
	Vector2 posmodv(const Vector2 &p_mod) const { return Vector2(Math::fposmod(x, p_mod.x), Math::fposmod(y, p_mod.y)); }
	Vector2 lerp(const Vector2 &p_to, real_t p_weight) const {
		return Vector2(Math::lerp(x, p_to.x, p_weight), Math::lerp(y, p_to.y, p_weight));
	}
	Vector2 move_toward(const Vector2 &p_to, real_t p_delta) const;
	Vector2 project(const Vector2 &p_to) const { return p_to * (dot(p_to) / p_to.length_squared()); }
	Vector2 slide(const Vector2 &p_normal) const { return *this - p_normal * dot(p_normal); }
	Vector2 bounce(const Vector2 &p_normal) const { return -reflect(p_normal); }
	Vector2 reflect(const Vector2 &p_normal) const { return p_normal * 2.0f * dot(p_normal) - *this; }
	bool is_equal_approx(const Vector2 &p_v) const { return Math::is_equal_approx(x, p_v.x) && Math::is_equal_approx(y, p_v.y); }
	bool is_zero_approx() const { return Math::is_zero_approx(x) && Math::is_zero_approx(y); }
	bool is_finite() const { return Math::is_finite(x) && Math::is_finite(y); }

	Vector2 operator+(const Vector2 &p_v) const { return Vector2(x + p_v.x, y + p_v.y); }
	Vector2 operator-(const Vector2 &p_v) const { return Vector2(x - p_v.x, y - p_v.y); }
	Vector2 operator*(const Vector2 &p_v) const { return Vector2(x * p_v.x, y * p_v.y); }
	Vector2 operator/(const Vector2 &p_v) const { return Vector2(x / p_v.x, y / p_v.y); }
	Vector2 operator*(real_t p_s) const { return Vector2(x * p_s, y * p_s); }
	Vector2 operator/(real_t p_s) const { return Vector2(x / p_s, y / p_s); }
	Vector2 operator-() const { return Vector2(-x, -y); }
	Vector2 &operator+=(const Vector2 &p_v) { x += p_v.x; y += p_v.y; return *this; }
	Vector2 &operator-=(const Vector2 &p_v) { x -= p_v.x; y -= p_v.y; return *this; }
	Vector2 &operator*=(real_t p_s) { x *= p_s; y *= p_s; return *this; }
	Vector2 &operator/=(real_t p_s) { x /= p_s; y /= p_s; return *this; }
	bool operator==(const Vector2 &p_v) const { return x == p_v.x && y == p_v.y; }
	bool operator!=(const Vector2 &p_v) const { return x != p_v.x || y != p_v.y; }
	bool operator<(const Vector2 &p_v) const { return x == p_v.x ? y < p_v.y : x < p_v.x; }
	bool operator<=(const Vector2 &p_v) const { return x == p_v.x ? y <= p_v.y : x < p_v.x; }
	bool operator>(const Vector2 &p_v) const { return x == p_v.x ? y > p_v.y : x > p_v.x; }
	bool operator>=(const Vector2 &p_v) const { return x == p_v.x ? y >= p_v.y : x > p_v.x; }

	String to_string() const;
};

FZ_INLINE Vector2 operator*(real_t p_s, const Vector2 &p_v) {
	return p_v * p_s;
}

struct Vector2i {
	int32_t x;
	int32_t y;

	Vector2i() :
			x(0), y(0) {}
	Vector2i(int32_t p_x, int32_t p_y) :
			x(p_x), y(p_y) {}
	explicit Vector2i(const Vector2 &p_v) :
			x((int32_t)p_v.x), y((int32_t)p_v.y) {}

	int64_t length_squared() const { return (int64_t)x * x + (int64_t)y * y; }
	real_t length() const { return sqrtf((real_t)length_squared()); }
	Vector2i abs() const { return Vector2i(x < 0 ? -x : x, y < 0 ? -y : y); }
	Vector2i min(const Vector2i &p_v) const { return Vector2i(fz_min(x, p_v.x), fz_min(y, p_v.y)); }
	Vector2i max(const Vector2i &p_v) const { return Vector2i(fz_max(x, p_v.x), fz_max(y, p_v.y)); }
	Vector2i clamp(const Vector2i &p_min, const Vector2i &p_max) const {
		return Vector2i(fz_clamp(x, p_min.x, p_max.x), fz_clamp(y, p_min.y, p_max.y));
	}

	Vector2i operator+(const Vector2i &p_v) const { return Vector2i(x + p_v.x, y + p_v.y); }
	Vector2i operator-(const Vector2i &p_v) const { return Vector2i(x - p_v.x, y - p_v.y); }
	Vector2i operator*(const Vector2i &p_v) const { return Vector2i(x * p_v.x, y * p_v.y); }
	Vector2i operator/(const Vector2i &p_v) const { return Vector2i(x / p_v.x, y / p_v.y); }
	Vector2i operator*(int32_t p_s) const { return Vector2i(x * p_s, y * p_s); }
	Vector2i operator/(int32_t p_s) const { return Vector2i(x / p_s, y / p_s); }
	Vector2i operator-() const { return Vector2i(-x, -y); }
	bool operator==(const Vector2i &p_v) const { return x == p_v.x && y == p_v.y; }
	bool operator!=(const Vector2i &p_v) const { return x != p_v.x || y != p_v.y; }
	bool operator<(const Vector2i &p_v) const { return x == p_v.x ? y < p_v.y : x < p_v.x; }

	String to_string() const;
};

FZ_INLINE Vector2::Vector2(const Vector2i &p_v) :
		x((real_t)p_v.x), y((real_t)p_v.y) {}

struct Rect2i;

struct Rect2 {
	Vector2 position;
	Vector2 size;

	Rect2() {}
	Rect2(const Vector2 &p_pos, const Vector2 &p_size) :
			position(p_pos), size(p_size) {}
	Rect2(real_t p_x, real_t p_y, real_t p_w, real_t p_h) :
			position(p_x, p_y), size(p_w, p_h) {}
	explicit Rect2(const Rect2i &p_r);

	Vector2 get_end() const { return position + size; }
	void set_end(const Vector2 &p_end) { size = p_end - position; }
	Vector2 get_center() const { return position + size * 0.5f; }
	real_t get_area() const { return size.x * size.y; }
	bool has_area() const { return size.x > 0 && size.y > 0; }
	bool has_point(const Vector2 &p_point) const;
	bool intersects(const Rect2 &p_rect, bool p_include_borders = false) const;
	bool encloses(const Rect2 &p_rect) const;
	Rect2 intersection(const Rect2 &p_rect) const;
	Rect2 merge(const Rect2 &p_rect) const;
	Rect2 expand(const Vector2 &p_vector) const;
	Rect2 grow(real_t p_amount) const { return grow_individual(p_amount, p_amount, p_amount, p_amount); }
	Rect2 grow_individual(real_t p_left, real_t p_top, real_t p_right, real_t p_bottom) const;
	Rect2 abs() const;
	bool is_equal_approx(const Rect2 &p_r) const { return position.is_equal_approx(p_r.position) && size.is_equal_approx(p_r.size); }

	bool operator==(const Rect2 &p_r) const { return position == p_r.position && size == p_r.size; }
	bool operator!=(const Rect2 &p_r) const { return !(*this == p_r); }

	String to_string() const;
};

struct Rect2i {
	Vector2i position;
	Vector2i size;

	Rect2i() {}
	Rect2i(const Vector2i &p_pos, const Vector2i &p_size) :
			position(p_pos), size(p_size) {}
	Rect2i(int32_t p_x, int32_t p_y, int32_t p_w, int32_t p_h) :
			position(p_x, p_y), size(p_w, p_h) {}
	explicit Rect2i(const Rect2 &p_r) :
			position(p_r.position), size(p_r.size) {}

	Vector2i get_end() const { return position + size; }
	int64_t get_area() const { return (int64_t)size.x * size.y; }
	bool has_area() const { return size.x > 0 && size.y > 0; }
	bool has_point(const Vector2i &p_point) const {
		return p_point.x >= position.x && p_point.y >= position.y && p_point.x < position.x + size.x &&
				p_point.y < position.y + size.y;
	}
	bool intersects(const Rect2i &p_rect) const;
	bool encloses(const Rect2i &p_rect) const;
	Rect2i intersection(const Rect2i &p_rect) const;
	Rect2i merge(const Rect2i &p_rect) const;

	bool operator==(const Rect2i &p_r) const { return position == p_r.position && size == p_r.size; }
	bool operator!=(const Rect2i &p_r) const { return !(*this == p_r); }

	String to_string() const;
};

FZ_INLINE Rect2::Rect2(const Rect2i &p_r) :
		position(p_r.position), size(p_r.size) {}

struct Color {
	float r;
	float g;
	float b;
	float a;

	Color() :
			r(0), g(0), b(0), a(1) {}
	Color(float p_r, float p_g, float p_b, float p_a = 1.0f) :
			r(p_r), g(p_g), b(p_b), a(p_a) {}

	static Color hex(uint32_t p_rgba);
	// "#rgb", "#rgba", "#rrggbb" or "#rrggbbaa", with or without the '#'.
	static Color html(const String &p_html, bool *r_valid = NULL);
	static bool html_is_valid(const String &p_html);
	static Color from_rgba8(int p_r, int p_g, int p_b, int p_a = 255);

	uint32_t to_rgba32() const;
	uint32_t to_argb32() const;
	String to_html(bool p_with_alpha = true) const;
	float get_luminance() const { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }
	Color lerp(const Color &p_to, float p_weight) const;
	Color inverted() const { return Color(1.0f - r, 1.0f - g, 1.0f - b, a); }
	Color lightened(float p_amount) const;
	Color darkened(float p_amount) const;
	Color blend(const Color &p_over) const;
	Color clamp() const;
	bool is_equal_approx(const Color &p_c) const;

	Color operator+(const Color &p_c) const { return Color(r + p_c.r, g + p_c.g, b + p_c.b, a + p_c.a); }
	Color operator-(const Color &p_c) const { return Color(r - p_c.r, g - p_c.g, b - p_c.b, a - p_c.a); }
	Color operator*(const Color &p_c) const { return Color(r * p_c.r, g * p_c.g, b * p_c.b, a * p_c.a); }
	Color operator*(float p_s) const { return Color(r * p_s, g * p_s, b * p_s, a * p_s); }
	Color operator/(float p_s) const { return Color(r / p_s, g / p_s, b / p_s, a / p_s); }
	bool operator==(const Color &p_c) const { return r == p_c.r && g == p_c.g && b == p_c.b && a == p_c.a; }
	bool operator!=(const Color &p_c) const { return !(*this == p_c); }

	String to_string() const;
};

#endif
