#include "math_types.h"

#include "string_utils.h"

// Vector2

void Vector2::normalize() {
	real_t l = x * x + y * y;
	if (l != 0) {
		l = sqrtf(l);
		x /= l;
		y /= l;
	}
}

Vector2 Vector2::normalized() const {
	Vector2 v = *this;
	v.normalize();
	return v;
}

Vector2 Vector2::limit_length(real_t p_len) const {
	real_t l = length();
	Vector2 v = *this;
	if (l > 0 && p_len < l) {
		v /= l;
		v *= p_len;
	}
	return v;
}

Vector2 Vector2::rotated(real_t p_by) const {
	real_t s = sinf(p_by);
	real_t c = cosf(p_by);
	return Vector2(x * c - y * s, x * s + y * c);
}

Vector2 Vector2::move_toward(const Vector2 &p_to, real_t p_delta) const {
	Vector2 vd = p_to - *this;
	real_t len = vd.length();
	return len <= p_delta || len < (real_t)CMP_EPSILON ? p_to : *this + vd / len * p_delta;
}

String Vector2::to_string() const {
	return "(" + rtos_float(x) + ", " + rtos_float(y) + ")";
}

String Vector2i::to_string() const {
	return "(" + itos(x) + ", " + itos(y) + ")";
}

// Rect2

bool Rect2::has_point(const Vector2 &p_point) const {
	return p_point.x >= position.x && p_point.y >= position.y && p_point.x < position.x + size.x &&
			p_point.y < position.y + size.y;
}

bool Rect2::intersects(const Rect2 &p_rect, bool p_include_borders) const {
	if (p_include_borders) {
		return !(position.x > p_rect.position.x + p_rect.size.x || position.x + size.x < p_rect.position.x ||
				position.y > p_rect.position.y + p_rect.size.y || position.y + size.y < p_rect.position.y);
	}
	return !(position.x >= p_rect.position.x + p_rect.size.x || position.x + size.x <= p_rect.position.x ||
			position.y >= p_rect.position.y + p_rect.size.y || position.y + size.y <= p_rect.position.y);
}

bool Rect2::encloses(const Rect2 &p_rect) const {
	return p_rect.position.x >= position.x && p_rect.position.y >= position.y &&
			p_rect.position.x + p_rect.size.x <= position.x + size.x &&
			p_rect.position.y + p_rect.size.y <= position.y + size.y;
}

Rect2 Rect2::intersection(const Rect2 &p_rect) const {
	if (!intersects(p_rect)) {
		return Rect2();
	}
	Vector2 begin = position.max(p_rect.position);
	Vector2 end = get_end().min(p_rect.get_end());
	return Rect2(begin, end - begin);
}

Rect2 Rect2::merge(const Rect2 &p_rect) const {
	Vector2 begin = position.min(p_rect.position);
	Vector2 end = get_end().max(p_rect.get_end());
	return Rect2(begin, end - begin);
}

Rect2 Rect2::expand(const Vector2 &p_vector) const {
	Vector2 begin = position.min(p_vector);
	Vector2 end = get_end().max(p_vector);
	return Rect2(begin, end - begin);
}

Rect2 Rect2::grow_individual(real_t p_left, real_t p_top, real_t p_right, real_t p_bottom) const {
	Rect2 g = *this;
	g.position.x -= p_left;
	g.position.y -= p_top;
	g.size.x += p_left + p_right;
	g.size.y += p_top + p_bottom;
	return g;
}

Rect2 Rect2::abs() const {
	return Rect2(position + size.min(Vector2()), size.abs());
}

String Rect2::to_string() const {
	return "[P: " + position.to_string() + ", S: " + size.to_string() + "]";
}

// Rect2i

bool Rect2i::intersects(const Rect2i &p_rect) const {
	return !(position.x >= p_rect.position.x + p_rect.size.x || position.x + size.x <= p_rect.position.x ||
			position.y >= p_rect.position.y + p_rect.size.y || position.y + size.y <= p_rect.position.y);
}

bool Rect2i::encloses(const Rect2i &p_rect) const {
	return p_rect.position.x >= position.x && p_rect.position.y >= position.y &&
			p_rect.position.x + p_rect.size.x <= position.x + size.x &&
			p_rect.position.y + p_rect.size.y <= position.y + size.y;
}

Rect2i Rect2i::intersection(const Rect2i &p_rect) const {
	if (!intersects(p_rect)) {
		return Rect2i();
	}
	Vector2i begin = position.max(p_rect.position);
	Vector2i end = get_end().min(p_rect.get_end());
	return Rect2i(begin, end - begin);
}

Rect2i Rect2i::merge(const Rect2i &p_rect) const {
	Vector2i begin = position.min(p_rect.position);
	Vector2i end = get_end().max(p_rect.get_end());
	return Rect2i(begin, end - begin);
}

String Rect2i::to_string() const {
	return "[P: " + position.to_string() + ", S: " + size.to_string() + "]";
}

// Color

Color Color::hex(uint32_t p_rgba) {
	return Color(((p_rgba >> 24) & 0xFF) / 255.0f, ((p_rgba >> 16) & 0xFF) / 255.0f, ((p_rgba >> 8) & 0xFF) / 255.0f,
			(p_rgba & 0xFF) / 255.0f);
}

Color Color::from_rgba8(int p_r, int p_g, int p_b, int p_a) {
	return Color(p_r / 255.0f, p_g / 255.0f, p_b / 255.0f, p_a / 255.0f);
}

static int hex_digit(char c) {
	if (c >= '0' && c <= '9') {
		return c - '0';
	}
	if (c >= 'a' && c <= 'f') {
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F') {
		return c - 'A' + 10;
	}
	return -1;
}

Color Color::html(const String &p_html, bool *r_valid) {
	String s = p_html;
	if (!s.empty() && s[0] == '#') {
		s = s.substr(1);
	}
	bool valid = s.size() == 3 || s.size() == 4 || s.size() == 6 || s.size() == 8;
	for (size_t i = 0; valid && i < s.size(); i++) {
		valid = hex_digit(s[i]) >= 0;
	}
	if (r_valid) {
		*r_valid = valid;
	}
	if (!valid) {
		return Color();
	}
	int c[4] = { 0, 0, 0, 255 };
	if (s.size() <= 4) {
		for (size_t i = 0; i < s.size(); i++) {
			c[i] = hex_digit(s[i]) * 17;
		}
	} else {
		for (size_t i = 0; i < s.size() / 2; i++) {
			c[i] = hex_digit(s[i * 2]) * 16 + hex_digit(s[i * 2 + 1]);
		}
	}
	return from_rgba8(c[0], c[1], c[2], c[3]);
}

bool Color::html_is_valid(const String &p_html) {
	bool valid;
	html(p_html, &valid);
	return valid;
}

static uint32_t to_byte(float p_v) {
	return (uint32_t)Math::round(fz_clamp(p_v, 0.0f, 1.0f) * 255.0f);
}

uint32_t Color::to_rgba32() const {
	return (to_byte(r) << 24) | (to_byte(g) << 16) | (to_byte(b) << 8) | to_byte(a);
}

uint32_t Color::to_argb32() const {
	return (to_byte(a) << 24) | (to_byte(r) << 16) | (to_byte(g) << 8) | to_byte(b);
}

String Color::to_html(bool p_with_alpha) const {
	String s = vformat("%02x%02x%02x", to_byte(r), to_byte(g), to_byte(b));
	if (p_with_alpha) {
		s += vformat("%02x", to_byte(a));
	}
	return s;
}

Color Color::lerp(const Color &p_to, float p_weight) const {
	return Color(Math::lerp(r, p_to.r, p_weight), Math::lerp(g, p_to.g, p_weight), Math::lerp(b, p_to.b, p_weight),
			Math::lerp(a, p_to.a, p_weight));
}

Color Color::lightened(float p_amount) const {
	return Color(r + (1.0f - r) * p_amount, g + (1.0f - g) * p_amount, b + (1.0f - b) * p_amount, a);
}

Color Color::darkened(float p_amount) const {
	return Color(r * (1.0f - p_amount), g * (1.0f - p_amount), b * (1.0f - p_amount), a);
}

Color Color::blend(const Color &p_over) const {
	Color res;
	float sa = 1.0f - p_over.a;
	res.a = a * sa + p_over.a;
	if (res.a == 0) {
		return Color(0, 0, 0, 0);
	}
	res.r = (r * a * sa + p_over.r * p_over.a) / res.a;
	res.g = (g * a * sa + p_over.g * p_over.a) / res.a;
	res.b = (b * a * sa + p_over.b * p_over.a) / res.a;
	return res;
}

Color Color::clamp() const {
	return Color(fz_clamp(r, 0.0f, 1.0f), fz_clamp(g, 0.0f, 1.0f), fz_clamp(b, 0.0f, 1.0f), fz_clamp(a, 0.0f, 1.0f));
}

bool Color::is_equal_approx(const Color &p_c) const {
	return Math::is_equal_approx(r, p_c.r) && Math::is_equal_approx(g, p_c.g) && Math::is_equal_approx(b, p_c.b) &&
			Math::is_equal_approx(a, p_c.a);
}

String Color::to_string() const {
	return "(" + rtos_float(r) + ", " + rtos_float(g) + ", " + rtos_float(b) + ", " + rtos_float(a) + ")";
}

// Random numbers

namespace {
uint64_t rng_state = 0x853c49e6748fea9bULL;
const uint64_t rng_inc = 0xda3e39cb94b95bdbULL;
} // namespace

void Math::seed(uint64_t p_seed) {
	rng_state = 0;
	rand();
	rng_state += p_seed;
	rand();
}

uint32_t Math::rand() {
	uint64_t old = rng_state;
	rng_state = old * 6364136223846793005ULL + rng_inc;
	uint32_t xorshifted = (uint32_t)(((old >> 18u) ^ old) >> 27u);
	uint32_t rot = (uint32_t)(old >> 59u);
	return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31));
}

double Math::randf() {
	return rand() / 4294967296.0;
}

int64_t Math::rand_range(int64_t p_from, int64_t p_to) {
	if (p_to < p_from) {
		int64_t t = p_from;
		p_from = p_to;
		p_to = t;
	}
	uint64_t range = (uint64_t)(p_to - p_from) + 1;
	if (range == 0) {
		return p_from + (int64_t)(((uint64_t)rand() << 32) | rand());
	}
	return p_from + (int64_t)((((uint64_t)rand() << 32) | rand()) % range);
}
