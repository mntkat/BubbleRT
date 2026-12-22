#include "image.h"

#include "../core/string_utils.h"

#include <string.h>

// Inflate (RFC 1951)

namespace {

struct BitReader {
	const uint8_t *data;
	size_t size, pos;
	uint32_t bits;
	int count;
	bool failed;

	int get(int p_need) {
		while (count < p_need) {
			if (pos >= size) {
				failed = true;
				return 0;
			}
			bits |= (uint32_t)data[pos++] << count;
			count += 8;
		}
		int value = (int)(bits & ((1u << p_need) - 1));
		bits >>= p_need;
		count -= p_need;
		return value;
	}
};

struct Huffman {
	uint16_t counts[16];
	uint16_t symbols[288];

	bool build(const uint8_t *p_lengths, int p_count) {
		memset(counts, 0, sizeof(counts));
		for (int i = 0; i < p_count; i++) {
			counts[p_lengths[i]]++;
		}
		counts[0] = 0;
		int left = 1;
		for (int i = 1; i < 16; i++) {
			left = left * 2 - counts[i];
			if (left < 0) {
				return false;
			}
		}
		uint16_t offsets[16];
		offsets[1] = 0;
		for (int i = 1; i < 15; i++) {
			offsets[i + 1] = offsets[i] + counts[i];
		}
		for (int i = 0; i < p_count; i++) {
			if (p_lengths[i]) {
				symbols[offsets[p_lengths[i]]++] = (uint16_t)i;
			}
		}
		return true;
	}

	int decode(BitReader &r) const {
		int code = 0, first = 0, index = 0;
		for (int len = 1; len < 16; len++) {
			code |= r.get(1);
			if (r.failed) {
				return -1;
			}
			int count = counts[len];
			if (code - count < first) {
				return symbols[index + (code - first)];
			}
			index += count;
			first = (first + count) << 1;
			code <<= 1;
		}
		return -1;
	}
};

} // namespace

bool inflate_bytes(const uint8_t *p_data, size_t p_size, size_t p_expected, size_t p_max, String &r_out) {
	static const uint16_t length_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
		67, 83, 99, 115, 131, 163, 195, 227, 258 };
	static const uint8_t length_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5,
		5, 5, 5, 0 };
	static const uint16_t dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
		769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
	static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

	BitReader r = { p_data, p_size, 0, 0, 0, false };
	r_out.clear();
	r_out.reserve(fz_min(p_expected, p_max));
	bool last = false;
	while (!last) {
		last = r.get(1) != 0;
		int type = r.get(2);
		if (r.failed || type == 3) {
			return false;
		}
		if (type == 0) {
			r.bits = 0;
			r.count = 0;
			if (r.pos + 4 > p_size) {
				return false;
			}
			size_t len = p_data[r.pos] | p_data[r.pos + 1] << 8;
			r.pos += 4;
			if (len > p_size - r.pos || len > p_max - r_out.size()) {
				return false;
			}
			r_out.append((const char *)p_data + r.pos, len);
			r.pos += len;
			continue;
		}
		uint8_t lengths[320];
		memset(lengths, 0, sizeof(lengths));
		int literal_count = 288, dist_count = 30;
		if (type == 1) {
			memset(lengths, 8, 144);
			memset(lengths + 144, 9, 112);
			memset(lengths + 256, 7, 24);
			memset(lengths + 280, 8, 8);
			memset(lengths + 288, 5, 30);
		} else {
			literal_count = r.get(5) + 257;
			dist_count = r.get(5) + 1;
			int code_count = r.get(4) + 4;
			if (literal_count > 286 || dist_count > 30) {
				return false;
			}
			uint8_t code_lengths[19];
			memset(code_lengths, 0, sizeof(code_lengths));
			for (int i = 0; i < code_count; i++) {
				code_lengths[order[i]] = (uint8_t)r.get(3);
			}
			Huffman codes;
			if (!codes.build(code_lengths, 19)) {
				return false;
			}
			for (int i = 0; i < literal_count + dist_count;) {
				int symbol = codes.decode(r);
				if (symbol < 0) {
					return false;
				}
				if (symbol < 16) {
					lengths[i++] = (uint8_t)symbol;
					continue;
				}
				uint8_t value = 0;
				int repeat;
				if (symbol == 16) {
					if (!i) {
						return false;
					}
					value = lengths[i - 1];
					repeat = 3 + r.get(2);
				} else {
					repeat = symbol == 17 ? 3 + r.get(3) : 11 + r.get(7);
				}
				if (i + repeat > literal_count + dist_count) {
					return false;
				}
				while (repeat--) {
					lengths[i++] = value;
				}
			}
		}
		Huffman literals, dists;
		if (!literals.build(lengths, literal_count) || !dists.build(lengths + literal_count, dist_count)) {
			return false;
		}
		while (true) {
			int symbol = literals.decode(r);
			if (symbol < 0) {
				return false;
			}
			if (symbol == 256) {
				break;
			}
			if (symbol < 256) {
				if (r_out.size() >= p_max) {
					return false;
				}
				r_out += (char)symbol;
				continue;
			}
			symbol -= 257;
			if (symbol >= 29) {
				return false;
			}
			size_t len = length_base[symbol] + r.get(length_extra[symbol]);
			symbol = dists.decode(r);
			if (symbol < 0 || symbol >= 30) {
				return false;
			}
			size_t dist = dist_base[symbol] + r.get(symbol < 2 ? 0 : symbol / 2 - 1);
			if (r.failed || dist > r_out.size() || len > p_max - r_out.size()) {
				return false;
			}
			for (size_t from = r_out.size() - dist; len--; from++) {
				r_out += r_out[from];
			}
		}
	}
	return !r.failed;
}

// PNG

static uint32_t read_be32(const uint8_t *p) {
	return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static int paeth(int a, int b, int c) {
	int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c);
	return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

bool png_decode(const String &p_data, Image &r_image, String &r_error) {
	const uint8_t *d = (const uint8_t *)p_data.data();
	size_t size = p_data.size(), pos = 8;
	if (size < 33 || memcmp(d, "\x89PNG\r\n\x1a\n", 8) != 0) {
		r_error = "Not a PNG file";
		return false;
	}
	uint32_t width = 0, height = 0;
	int depth = 0, type = 0;
	String packed, palette, transparency;
	while (pos + 12 <= size) {
		uint32_t len = read_be32(d + pos);
		const uint8_t *body = d + pos + 8;
		if (len > size - pos - 12) {
			r_error = "Truncated PNG file";
			return false;
		}
		if (!memcmp(d + pos + 4, "IHDR", 4) && len >= 13) {
			width = read_be32(body);
			height = read_be32(body + 4);
			depth = body[8];
			type = body[9];
			if (body[12]) {
				r_error = "Interlaced PNG files are not supported";
				return false;
			}
		} else if (!memcmp(d + pos + 4, "PLTE", 4)) {
			palette.assign((const char *)body, len);
		} else if (!memcmp(d + pos + 4, "tRNS", 4)) {
			transparency.assign((const char *)body, len);
		} else if (!memcmp(d + pos + 4, "IDAT", 4)) {
			packed.append((const char *)body, len);
		} else if (!memcmp(d + pos + 4, "IEND", 4)) {
			break;
		}
		pos += len + 12;
	}
	int channels = type == 0 || type == 3 ? 1 : type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 0;
	bool depth_ok = depth == 8 || (depth == 16 && type != 3) || ((depth == 1 || depth == 2 || depth == 4) && channels == 1);
	if (!channels || !depth_ok || !width || !height || width > 16384 || height > 16384 || packed.size() < 2) {
		r_error = "Unsupported or damaged PNG file";
		return false;
	}
	size_t stride = ((size_t)width * channels * depth + 7) / 8, total = (stride + 1) * height;
	String raw;
	if (!inflate_bytes((const uint8_t *)packed.data() + 2, packed.size() - 2, total, total, raw) || raw.size() < total) {
		r_error = "Damaged PNG data";
		return false;
	}
	size_t bpp = fz_max(1, channels * depth / 8);
	uint8_t *lines = (uint8_t *)&raw[0];
	for (uint32_t y = 0; y < height; y++) {
		uint8_t *line = lines + y * (stride + 1) + 1;
		const uint8_t *up = y ? line - stride - 1 : NULL;
		int filter = line[-1];
		for (size_t x = 0; x < stride; x++) {
			int a = x >= bpp ? line[x - bpp] : 0, b = up ? up[x] : 0, c = up && x >= bpp ? up[x - bpp] : 0;
			int add = filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : filter == 4 ? paeth(a, b, c) : 0;
			line[x] = (uint8_t)(line[x] + add);
		}
	}
	r_image.create((int)width, (int)height);
	uint8_t *out = (uint8_t *)&r_image.rgba[0];
	const uint8_t *trns = (const uint8_t *)transparency.data();
	int max_value = (1 << fz_min(depth, 8)) - 1;
	for (uint32_t y = 0; y < height; y++) {
		const uint8_t *line = lines + y * (stride + 1) + 1;
		for (uint32_t x = 0; x < width; x++, out += 4) {
			int v[4] = { 0, 0, 0, 255 };
			bool keyed = !transparency.empty() && (type == 0 || type == 2);
			for (int c = 0; c < channels; c++) {
				size_t i = (size_t)x * channels + c;
				if (depth < 8) {
					v[c] = line[i * depth / 8] >> (8 - depth - i * depth % 8) & max_value;
				} else {
					v[c] = line[i * (depth / 8)];
				}
				// A color key: 16 bits a channel, compared by the bits kept here.
				if (keyed && (transparency.size() < (size_t)c * 2 + 2 || trns[c * 2 + (depth == 16 ? 0 : 1)] != v[c])) {
					keyed = false;
				}
			}
			if (type == 3) {
				size_t i = (size_t)v[0];
				for (int c = 0; c < 3; c++) {
					out[c] = i * 3 + c < palette.size() ? (uint8_t)palette[i * 3 + c] : 0;
				}
				out[3] = i < transparency.size() ? trns[i] : 255;
				continue;
			}
			if (channels < 3) {
				int gray = v[0] * 255 / max_value;
				out[0] = out[1] = out[2] = (uint8_t)gray;
				out[3] = (uint8_t)(channels == 2 ? v[1] : 255);
			} else {
				for (int c = 0; c < 4; c++) {
					out[c] = (uint8_t)v[c];
				}
			}
			if (keyed) {
				out[3] = 0;
			}
		}
	}
	return true;
}

// Painting

void Image::create(int p_width, int p_height) {
	width = p_width;
	height = p_height;
	rgba.assign((size_t)width * height * 4, '\0');
}

void Image::blend_pixel(int p_x, int p_y, const Color &p_color, float p_coverage) {
	float a = p_color.a * p_coverage;
	if (a <= 0 || p_x < 0 || p_y < 0 || p_x >= width || p_y >= height) {
		return;
	}
	uint8_t *p = (uint8_t *)&rgba[((size_t)p_y * width + p_x) * 4];
	float below = p[3] / 255.0f * (1 - a), total = a + below;
	const float c[3] = { p_color.r, p_color.g, p_color.b };
	for (int i = 0; i < 3; i++) {
		p[i] = (uint8_t)(fz_clamp((c[i] * a + p[i] / 255.0f * below) / total, 0.0f, 1.0f) * 255 + 0.5f);
	}
	p[3] = (uint8_t)(fz_min(total, 1.0f) * 255 + 0.5f);
}

float rounded_rect_coverage(const Vector2 &p_point, const Rect2 &p_rect, const float p_radii[4]) {
	Vector2 end = p_rect.get_end(), center = p_rect.get_center();
	bool left = p_point.x < center.x, top = p_point.y < center.y;
	float radius = p_radii[top ? (left ? 0 : 1) : (left ? 3 : 2)];
	// The distance to the edge: positive inside.
	float dx = left ? p_point.x - p_rect.position.x : end.x - p_point.x;
	float dy = top ? p_point.y - p_rect.position.y : end.y - p_point.y;
	float distance = fz_min(dx, dy);
	if (dx < radius && dy < radius) {
		distance = radius - Vector2(radius - dx, radius - dy).length();
	}
	return fz_clamp(distance + 0.5f, 0.0f, 1.0f);
}

void Image::fill_rounded_rect(const Rect2 &p_rect, float p_radius, const Color &p_color) {
	float radii[4] = { p_radius, p_radius, p_radius, p_radius };
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			blend_pixel(x, y, p_color, rounded_rect_coverage(Vector2(x + 0.5f, y + 0.5f), p_rect, radii));
		}
	}
}

void Image::fill_polygon(const Vector2 *p_points, int p_count, const Color &p_color) {
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			int hits = 0;
			for (int s = 0; s < 16; s++) {
				float px = x + (s % 4 + 0.5f) / 4, py = y + (s / 4 + 0.5f) / 4;
				bool inside = false;
				for (int i = 0, j = p_count - 1; i < p_count; j = i++) {
					const Vector2 &a = p_points[i], &b = p_points[j];
					if ((a.y > py) != (b.y > py) && px < (b.x - a.x) * (py - a.y) / (b.y - a.y) + a.x) {
						inside = !inside;
					}
				}
				hits += inside;
			}
			blend_pixel(x, y, p_color, hits / 16.0f);
		}
	}
}

void Image::draw_polyline(const Vector2 *p_points, int p_count, float p_width, const Color &p_color) {
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			Vector2 p(x + 0.5f, y + 0.5f);
			float nearest = 1e9f;
			for (int i = 0; i + 1 < p_count; i++) {
				Vector2 d = p_points[i + 1] - p_points[i];
				float t = fz_clamp((p - p_points[i]).dot(d) / fz_max(d.length_squared(), 1e-6f), 0.0f, 1.0f);
				nearest = fz_min(nearest, p.distance_to(p_points[i] + d * t));
			}
			blend_pixel(x, y, p_color, fz_clamp(p_width / 2 - nearest + 0.5f, 0.0f, 1.0f));
		}
	}
}
