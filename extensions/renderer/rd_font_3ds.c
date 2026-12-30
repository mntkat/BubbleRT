/* rd_font_3ds.c - glyph rasterizing for the Renderer extension on a Nintendo 3DS (see rd.h).
 *
 * A family name is always the system's own font: pictures of glyphs, about 24 pixels to the em, which
 * are resized here. A font file is TrueType (not OpenType's CFF outlines) and is drawn here from its
 * outlines, without hinting. What the file lacks comes from the system's font. Font files come from
 * apps, so nothing that one says about itself is trusted.
 */
#include "rd.h"
#include <3ds.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SYSTEM_EM 24.0f /* the system font's em, in its pixels */
#define SLANT 0.2f
#define MAX_GLYPH_SIDE 2048
#define MAX_POINTS 8192 /* of a glyph with all its parts */

/* A font file, which its sizes share. */
typedef struct FontFile {
	unsigned hash;
	unsigned length;
	int refs;
	unsigned char *data;
	const unsigned char *glyf, *loca, *hmtx, *cmap; /* cmap is the subtable */
	unsigned glyf_size, loca_size, hmtx_size, cmap_size;
	int units, ascent, descent, long_loca, glyph_count, metric_count, bold;
	struct FontFile *next;
} FontFile;

struct RdFont {
	FontFile *file; /* NULL for the system's */
	int size, bold, italic;
	int ascent, descent;
};

static FontFile *files;

/* ------------------------------------------------------------------ TrueType files */

static unsigned be16(const unsigned char *p) {
	return (unsigned)p[0] << 8 | p[1];
}

static int be16s(const unsigned char *p) {
	return (short)be16(p);
}

static unsigned be32(const unsigned char *p) {
	return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

/* A table of at least that size, or NULL. */
static const unsigned char *find_table(const FontFile *f, const char *tag, unsigned least, unsigned *size) {
	unsigned count, i;
	if (f->length < 12) return NULL;
	count = be16(f->data + 4);
	for (i = 0; i < count && 12 + (i + 1) * 16 <= f->length; ++i) {
		const unsigned char *entry = f->data + 12 + i * 16;
		if (!memcmp(entry, tag, 4)) {
			unsigned offset = be32(entry + 8);
			*size = be32(entry + 12);
			return offset <= f->length && *size <= f->length - offset && *size >= least ? f->data + offset : NULL;
		}
	}
	return NULL;
}

/* The best Unicode character map, of the two formats that such maps have. */
static void find_cmap(FontFile *f) {
	unsigned size, count, i;
	int best = 0;
	const unsigned char *t = find_table(f, "cmap", 4, &size);
	if (!t) return;
	count = be16(t + 2);
	for (i = 0; i < count && 4 + (i + 1) * 8 <= size; ++i) {
		const unsigned char *entry = t + 4 + i * 8;
		unsigned platform = be16(entry), encoding = be16(entry + 2), offset = be32(entry + 4), format;
		int score;
		if ((platform != 0 && platform != 3) || size < 16 || offset > size - 16) continue;
		format = be16(t + offset);
		score = format == 12 ? 3 : format != 4 ? 0 : platform == 3 && encoding == 0 ? 1 : 2;
		if (score > best) {
			best = score;
			f->cmap = t + offset;
			f->cmap_size = size - offset;
		}
	}
}

static int file_parse(FontFile *f) {
	unsigned size;
	const unsigned char *t = find_table(f, "head", 54, &size);
	if (!t) return 0;
	f->units = (int)be16(t + 18);
	f->bold = be16(t + 44) & 1;
	f->long_loca = be16(t + 50) != 0;
	t = find_table(f, "hhea", 36, &size);
	if (!t || f->units < 16) return 0;
	f->ascent = be16s(t + 4);
	f->descent = -be16s(t + 6);
	f->metric_count = (int)be16(t + 34);
	t = find_table(f, "maxp", 6, &size);
	if (!t) return 0;
	f->glyph_count = (int)be16(t + 4);
	f->glyf = find_table(f, "glyf", 0, &f->glyf_size);
	f->loca = find_table(f, "loca", 0, &f->loca_size);
	f->hmtx = find_table(f, "hmtx", 4, &f->hmtx_size);
	find_cmap(f);
	return f->glyf && f->loca && f->hmtx && f->cmap && f->metric_count > 0 && f->hmtx_size / 4 >= (unsigned)f->metric_count;
}

static void file_close(FontFile *f) {
	FontFile **p;
	if (!f || --f->refs > 0) return;
	for (p = &files; *p; p = &(*p)->next) {
		if (*p == f) {
			*p = f->next;
			break;
		}
	}
	free(f->data);
	free(f);
}

static FontFile *file_open(const unsigned char *data, int length, char *error) {
	unsigned hash = 2166136261u;
	FontFile *f;
	int i;
	for (i = 0; i < length; ++i) hash = (hash ^ data[i]) * 16777619u;
	for (f = files; f; f = f->next) {
		if (f->hash == hash && f->length == (unsigned)length) {
			++f->refs;
			return f;
		}
	}
	f = (FontFile *)calloc(1, sizeof(FontFile));
	if (f) f->data = (unsigned char *)malloc(length ? (size_t)length : 1);
	if (!f || !f->data) {
		free(f);
		rd_set_error(error, "Cannot allocate the font");
		return NULL;
	}
	memcpy(f->data, data, (size_t)length);
	f->hash = hash;
	f->length = (unsigned)length;
	f->refs = 1;
	if (!file_parse(f)) {
		file_close(f);
		rd_set_error(error, "Not a font with TrueType outlines");
		return NULL;
	}
	f->next = files;
	files = f;
	return f;
}

/* The character's glyph, or 0. */
static int file_glyph(const FontFile *f, unsigned code) {
	const unsigned char *t = f->cmap;
	unsigned size = f->cmap_size, i, count, glyph = 0;
	if (be16(t) == 12) {
		count = be32(t + 12);
		if (count > (size - 16) / 12) count = (size - 16) / 12;
		for (i = 0; i < count; ++i) {
			const unsigned char *g = t + 16 + i * 12;
			unsigned first = be32(g);
			if (code >= first && code <= be32(g + 4)) {
				glyph = be32(g + 8) + (code - first);
				break;
			}
		}
	} else if (code < 0x10000) {
		count = be16(t + 6) / 2;
		if (16 + count * 8 > size) return 0;
		for (i = 0; i < count; ++i) {
			unsigned first, delta, range;
			if (code > be16(t + 14 + i * 2)) continue; /* the segment's end */
			first = be16(t + 16 + count * 2 + i * 2);
			if (code < first) break;
			delta = be16(t + 16 + count * 4 + i * 2);
			range = be16(t + 16 + count * 6 + i * 2);
			if (!range) {
				glyph = (code + delta) & 0xFFFF;
			} else {
				unsigned at = 16 + count * 6 + i * 2 + range + (code - first) * 2;
				if (at + 2 > size) return 0;
				glyph = be16(t + at);
				if (glyph) glyph = (glyph + delta) & 0xFFFF;
			}
			break;
		}
	}
	return glyph < (unsigned)f->glyph_count ? (int)glyph : 0;
}

static float file_advance(const FontFile *f, int glyph) {
	int i = glyph < f->metric_count ? glyph : f->metric_count - 1;
	return (float)be16(f->hmtx + i * 4);
}

typedef struct {
	float x, y;
	unsigned char on, last; /* on the curve; the last of its contour */
} Point;

typedef struct {
	Point *points;
	int count;
} Outline;

static float f2dot14(const unsigned char *p) {
	return (float)be16s(p) / 16384;
}

/* Adds a glyph's points, transformed by m (a 2x2 matrix, then an offset), to the outline. */
static int add_glyph(const FontFile *f, int glyph, const float m[6], int depth, Outline *out) {
	unsigned start, end, at;
	const unsigned char *g;
	unsigned size;
	int contours, i;
	if (glyph < 0 || glyph >= f->glyph_count || depth > 5) return 0;
	at = (unsigned)glyph * (f->long_loca ? 4 : 2);
	if (at + (f->long_loca ? 8 : 4) > f->loca_size) return 0;
	start = f->long_loca ? be32(f->loca + at) : be16(f->loca + at) * 2;
	end = f->long_loca ? be32(f->loca + at + 4) : be16(f->loca + at + 2) * 2;
	if (start == end) return 1; /* a space */
	if (start > end || end > f->glyf_size || end - start < 10) return 0;
	g = f->glyf + start;
	size = end - start;
	contours = be16s(g);
	at = 10;
	if (contours >= 0) {
		int count, first = out->count, k;
		unsigned skip;
		Point *p;
		if (at + (unsigned)contours * 2 + 2 > size) return 0;
		if (!contours) return 1;
		count = (int)be16(g + at + (unsigned)(contours - 1) * 2) + 1;
		if (count > MAX_POINTS - first) return 0;
		p = out->points + first;
		skip = be16(g + at + (unsigned)contours * 2);
		at += (unsigned)contours * 2 + 2 + skip;
		/* The flags wait in `last`. */
		for (i = 0; i < count;) {
			int flags, repeat = 1;
			if (at >= size) return 0;
			flags = g[at++];
			if (flags & 8) {
				if (at >= size) return 0;
				repeat += g[at++];
			}
			while (repeat-- && i < count) p[i++].last = (unsigned char)flags;
		}
		for (k = 0; k < 2; ++k) {
			int is_short = k ? 4 : 2, same = k ? 32 : 16, value = 0;
			for (i = 0; i < count; ++i) {
				int flags = p[i].last;
				if (flags & is_short) {
					if (at >= size) return 0;
					value += flags & same ? g[at] : -(int)g[at];
					++at;
				} else if (!(flags & same)) {
					if (at + 2 > size) return 0;
					value += be16s(g + at);
					at += 2;
				}
				if (k) p[i].y = (float)value;
				else p[i].x = (float)value;
			}
		}
		for (i = 0; i < count; ++i) {
			float x = p[i].x, y = p[i].y;
			p[i].on = p[i].last & 1;
			p[i].last = 0;
			p[i].x = x * m[0] + y * m[2] + m[4];
			p[i].y = x * m[1] + y * m[3] + m[5];
		}
		for (i = 0; i < contours; ++i) {
			int last = (int)be16(g + 10 + i * 2);
			if (last < count) p[last].last = 1;
		}
		out->count += count;
		return 1;
	}
	/* Made of other glyphs. */
	for (;;) {
		unsigned flags;
		int part;
		float t[6] = {1, 0, 0, 1, 0, 0}, all[6];
		if (at + 4 > size) return 0;
		flags = be16(g + at);
		part = (int)be16(g + at + 2);
		at += 4;
		if (at + (flags & 1 ? 4 : 2) > size) return 0;
		if (flags & 2) { /* an offset; matching points instead is very rare */
			t[4] = flags & 1 ? (float)be16s(g + at) : (float)(signed char)g[at];
			t[5] = flags & 1 ? (float)be16s(g + at + 2) : (float)(signed char)g[at + 1];
		}
		at += flags & 1 ? 4 : 2;
		if (flags & 8) {
			if (at + 2 > size) return 0;
			t[0] = t[3] = f2dot14(g + at);
			at += 2;
		} else if (flags & 0x40) {
			if (at + 4 > size) return 0;
			t[0] = f2dot14(g + at);
			t[3] = f2dot14(g + at + 2);
			at += 4;
		} else if (flags & 0x80) {
			if (at + 8 > size) return 0;
			for (i = 0; i < 4; ++i) t[i] = f2dot14(g + at + i * 2);
			at += 8;
		}
		all[0] = t[0] * m[0] + t[1] * m[2];
		all[1] = t[0] * m[1] + t[1] * m[3];
		all[2] = t[2] * m[0] + t[3] * m[2];
		all[3] = t[2] * m[1] + t[3] * m[3];
		all[4] = t[4] * m[0] + t[5] * m[2] + m[4];
		all[5] = t[4] * m[1] + t[5] * m[3] + m[5];
		if (!add_glyph(f, part, all, depth + 1, out)) return 0;
		if (!(flags & 0x20)) return 1;
	}
}

/* ------------------------------------------------------------------ filling outlines */

/* Each edge adds, to the pixels it crosses, how much it changes the covered area to its right. The
 * sums along a row are then the coverage. */
typedef struct {
	float *area;
	int width, height, stride;
} Raster;

static void add_line(Raster *r, float ax, float ay, float bx, float by) {
	float direction = 1, slope, x;
	int y, bottom;
	if (ay == by) return;
	if (ay > by) {
		float t = ax;
		ax = bx;
		bx = t;
		t = ay;
		ay = by;
		by = t;
		direction = -1;
	}
	slope = (bx - ax) / (by - ay);
	x = ax;
	bottom = (int)ceilf(by);
	if (bottom > r->height) bottom = r->height;
	for (y = (int)ay; y < bottom; ++y) {
		float *row = r->area + (size_t)y * r->stride;
		float from = ay > y ? ay : (float)y, to = by < y + 1 ? by : (float)(y + 1);
		float dy = to - from, next = x + slope * dy, d = dy * direction;
		float left = x < next ? x : next, right = x < next ? next : x;
		int first, last;
		/* Rounding may lead a little past the edges. */
		if (left < 0) left = 0;
		if (right > r->width) right = (float)r->width;
		if (left > right) left = right;
		first = (int)left;
		last = (int)ceilf(right);
		if (last <= first + 1) {
			float middle = (left + right) / 2 - first;
			row[first] += d * (1 - middle);
			row[first + 1] += d * middle;
		} else {
			float s = 1 / (right - left), covered = 0;
			int i;
			for (i = first; i < last; ++i) {
				float a = i > left ? i - left : 0, b = (i + 1 < right ? (float)(i + 1) : right) - left;
				float inside = (b - a) * s; /* the part of the edge in this pixel */
				float at = (a + b) / 2 + left - i; /* its middle, in the pixel */
				float sum = covered + inside * (1 - at);
				row[i] += d * (sum - covered);
				covered += inside;
				row[i + 1] += d * (covered - sum); /* what the pixel to the right still lacks */
			}
		}
		x = next;
	}
}

static void add_curve(Raster *r, float ax, float ay, float cx, float cy, float bx, float by) {
	float dx = ax - 2 * cx + bx, dy = ay - 2 * cy + by;
	int steps = 1 + (int)sqrtf(sqrtf(dx * dx + dy * dy) * 2), i;
	float px = ax, py = ay;
	if (steps > 32) steps = 32;
	for (i = 1; i <= steps; ++i) {
		float t = (float)i / steps, u = 1 - t;
		float x = i == steps ? bx : u * u * ax + 2 * u * t * cx + t * t * bx;
		float y = i == steps ? by : u * u * ay + 2 * u * t * cy + t * t * by;
		add_line(r, px, py, x, y);
		px = x;
		py = y;
	}
}

static void add_contour(Raster *r, const Point *p, int count) {
	float sx, sy, x, y, cx = 0, cy = 0;
	int i, curve = 0;
	if (count < 2) return;
	/* Start on the curve: between two points off it there is one in the middle. */
	if (p[0].on) {
		sx = p[0].x;
		sy = p[0].y;
	} else if (p[count - 1].on) {
		sx = p[count - 1].x;
		sy = p[count - 1].y;
	} else {
		sx = (p[0].x + p[count - 1].x) / 2;
		sy = (p[0].y + p[count - 1].y) / 2;
	}
	x = sx;
	y = sy;
	for (i = 0; i < count; ++i) {
		if (p[i].on) {
			if (curve) add_curve(r, x, y, cx, cy, p[i].x, p[i].y);
			else add_line(r, x, y, p[i].x, p[i].y);
			x = p[i].x;
			y = p[i].y;
			curve = 0;
		} else {
			if (curve) {
				float mx = (cx + p[i].x) / 2, my = (cy + p[i].y) / 2;
				add_curve(r, x, y, cx, cy, mx, my);
				x = mx;
				y = my;
			}
			cx = p[i].x;
			cy = p[i].y;
			curve = 1;
		}
	}
	if (curve) add_curve(r, x, y, cx, cy, sx, sy);
	else add_line(r, x, y, sx, sy);
}

static unsigned char to_alpha(float coverage) {
	if (coverage < 0) coverage = -coverage;
	return (unsigned char)(coverage >= 1 ? 255 : coverage * 255 + 0.5f);
}

static int draw_outline(Point *points, int count, RdGlyph *out) {
	float left = 1e9f, right = -1e9f, up = -1e9f, down = 1e9f;
	Raster r;
	int i, x, y, start = 0;
	for (i = 0; i < count; ++i) {
		if (points[i].x < left) left = points[i].x;
		if (points[i].x > right) right = points[i].x;
		if (points[i].y < down) down = points[i].y;
		if (points[i].y > up) up = points[i].y;
	}
	if (count < 3) return 1;
	if (!(left > -MAX_GLYPH_SIDE && right < MAX_GLYPH_SIDE && down > -MAX_GLYPH_SIDE && up < MAX_GLYPH_SIDE)) return 0;
	out->left = (int)floorf(left);
	out->top = (int)ceilf(up);
	r.width = (int)ceilf(right) - out->left;
	r.height = out->top - (int)floorf(down);
	if (r.width < 1 || r.height < 1) return 1;
	r.stride = r.width + 2;
	r.area = (float *)calloc((size_t)r.stride * r.height, sizeof(float));
	out->alpha = (unsigned char *)malloc((size_t)r.width * r.height);
	if (!r.area || !out->alpha) {
		free(r.area);
		free(out->alpha);
		out->alpha = NULL;
		return 0;
	}
	/* Rows go down from the top. */
	for (i = 0; i < count; ++i) {
		points[i].x -= out->left;
		points[i].y = out->top - points[i].y;
	}
	for (i = 0; i < count; ++i) {
		if (points[i].last) {
			add_contour(&r, points + start, i + 1 - start);
			start = i + 1;
		}
	}
	for (y = 0; y < r.height; ++y) {
		float sum = 0;
		for (x = 0; x < r.width; ++x) {
			sum += r.area[(size_t)y * r.stride + x];
			out->alpha[(size_t)y * r.width + x] = to_alpha(sum);
		}
	}
	free(r.area);
	out->width = r.width;
	out->height = r.height;
	return 1;
}

static int draw_file_glyph(const RdFont *f, int glyph, int scale, RdGlyph *out) {
	float k = (float)f->size * scale / f->file->units, m[6] = {0};
	Outline outline;
	int ok;
	out->advance = (int)(file_advance(f->file, glyph) * f->size / f->file->units + 0.5f);
	m[0] = m[3] = k;
	if (f->italic) m[2] = k * SLANT;
	outline.count = 0;
	outline.points = (Point *)malloc(sizeof(Point) * MAX_POINTS);
	if (!outline.points) return 0;
	/* What a broken glyph has so far is not drawn. */
	ok = !add_glyph(f->file, glyph, m, 0, &outline) || draw_outline(outline.points, outline.count, out);
	free(outline.points);
	return ok;
}

/* ------------------------------------------------------------------ the system's font */

/* A pixel of a sheet of glyphs, from 0 to 1. Sheets are tiled, with 4 bits a pixel. */
static float sheet_pixel(const TGLP_s *sheets, const unsigned char *data, int x, int y) {
	static const unsigned char spread[8] = {0, 1, 4, 5, 16, 17, 20, 21};
	size_t i = (size_t)((y >> 3) * (sheets->sheetWidth >> 3) + (x >> 3)) * 64 + spread[x & 7] + spread[y & 7] * 2;
	return (float)((data[i >> 1] >> (i & 1 ? 4 : 0)) & 15) / 15;
}

static int draw_system_glyph(const RdFont *f, unsigned code, int scale, RdGlyph *out) {
	const TGLP_s *sheets = fontGetGlyphInfo(NULL);
	int glyph = fontGlyphIndexFromCodePoint(NULL, code), per_sheet = sheets->nRows * sheets->nLines;
	const charWidthInfo_s *widths = fontGetCharWidthInfo(NULL, glyph);
	const unsigned char *data = (const unsigned char *)fontGetGlyphSheetTex(NULL, glyph / per_sheet);
	int at = glyph % per_sheet, cell_x, cell_y, x, y, i, j, samples;
	float k = (float)f->size * scale / SYSTEM_EM, slant = f->italic ? SLANT : 0;
	float left, right, up, down;
	out->advance = (int)(widths->charWidth * f->size / SYSTEM_EM + 0.5f);
	if (!widths->glyphWidth || sheets->sheetFmt != GPU_A4) return 1;
	cell_x = at % sheets->nRows * (sheets->cellWidth + 1) + 1;
	cell_y = at / sheets->nRows * (sheets->cellHeight + 1) + 1;
	/* The glyph's box from the pen, up from the baseline. */
	up = sheets->baselinePos * k;
	down = (sheets->baselinePos - sheets->cellHeight) * k;
	left = widths->left * k + (slant ? down * slant : 0);
	right = (widths->left + widths->glyphWidth) * k + up * slant;
	out->left = (int)floorf(left);
	out->top = (int)ceilf(up);
	out->width = (int)ceilf(right) - out->left;
	out->height = out->top - (int)floorf(down);
	out->alpha = (unsigned char *)malloc((size_t)out->width * out->height);
	if (!out->alpha) {
		out->width = out->height = 0;
		return 0;
	}
	samples = k >= 1 ? 1 : (int)ceilf(1 / k) + 1;
	for (y = 0; y < out->height; ++y) {
		for (x = 0; x < out->width; ++x) {
			float sum = 0;
			/* The average of points inside the pixel, each between four of the glyph's. */
			for (j = 0; j < samples; ++j) {
				float above = out->top - (y + (j + 0.5f) / samples);
				float gy = sheets->baselinePos - above / k - 0.5f;
				int y0 = (int)floorf(gy);
				for (i = 0; i < samples; ++i) {
					float gx = (out->left + x + (i + 0.5f) / samples - above * slant) / k - widths->left - 0.5f;
					int x0 = (int)floorf(gx), q;
					for (q = 0; q < 4; ++q) {
						int sx = x0 + (q & 1), sy = y0 + (q >> 1);
						float weight = (q & 1 ? gx - x0 : 1 - gx + x0) * (q >> 1 ? gy - y0 : 1 - gy + y0);
						if (sx < 0 || sy < 0 || sx >= widths->glyphWidth || sy >= sheets->cellHeight) continue;
						sum += weight * sheet_pixel(sheets, data, cell_x + sx, cell_y + sy);
					}
				}
			}
			out->alpha[y * out->width + x] = to_alpha(sum / (samples * samples));
		}
	}
	return 1;
}

/* ------------------------------------------------------------------ fonts */

RdFont *rd_font_open(const char *family, const unsigned char *data, int length, int size, int weight, int italic, char *error) {
	RdFont *f;
	if (R_FAILED(fontEnsureMapped())) {
		rd_set_error(error, "The system's font is not available");
		return NULL;
	}
	f = (RdFont *)calloc(1, sizeof(RdFont));
	if (!f) {
		rd_set_error(error, "Cannot allocate the font");
		return NULL;
	}
	f->size = size;
	f->italic = italic;
	f->bold = weight >= 600;
	if (data) {
		f->file = file_open(data, length, error);
		if (!f->file) {
			free(f);
			return NULL;
		}
		if (f->file->bold) f->bold = 0; /* it is already */
		f->ascent = (int)ceilf((float)f->file->ascent * size / f->file->units);
		f->descent = (int)ceilf((float)f->file->descent * size / f->file->units);
	} else {
		const TGLP_s *sheets = fontGetGlyphInfo(NULL);
		f->ascent = (int)ceilf(sheets->baselinePos * size / SYSTEM_EM);
		f->descent = (int)ceilf((sheets->cellHeight - sheets->baselinePos) * size / SYSTEM_EM);
	}
	return f;
}

void rd_font_close(RdFont *f) {
	if (!f) return;
	file_close(f->file);
	free(f);
}

void rd_font_metrics(const RdFont *f, int *ascent, int *descent) {
	*ascent = f->ascent;
	*descent = f->descent;
}

/* Makes strokes wider to the right, by a fraction of the size. */
static int embolden(const RdFont *f, int scale, RdGlyph *g) {
	float strength = f->size * scale / 20.0f;
	int extra = (int)ceilf(strength), width = g->width + extra, x, y, i;
	unsigned char *alpha = (unsigned char *)malloc((size_t)width * g->height);
	if (!alpha) return 0;
	for (y = 0; y < g->height; ++y) {
		const unsigned char *row = g->alpha + (size_t)y * g->width;
		for (x = 0; x < width; ++x) {
			float most = 0;
			for (i = 0; i <= extra; ++i) {
				float share = i <= strength ? 1 : strength - (i - 1);
				if (x - i >= 0 && x - i < g->width && row[x - i] * share > most) most = row[x - i] * share;
			}
			alpha[(size_t)y * width + x] = (unsigned char)most;
		}
	}
	free(g->alpha);
	g->alpha = alpha;
	g->width = width;
	return 1;
}

int rd_font_glyph(RdFont *f, unsigned codepoint, int scale, RdGlyph *out) {
	int glyph = f->file ? file_glyph(f->file, codepoint) : 0, ok;
	memset(out, 0, sizeof(*out));
	ok = glyph ? draw_file_glyph(f, glyph, scale, out) : draw_system_glyph(f, codepoint, scale, out);
	if (ok && f->bold) {
		out->advance += (f->size + 10) / 20;
		if (out->alpha) ok = embolden(f, scale, out);
	}
	if (!ok) {
		free(out->alpha);
		memset(out, 0, sizeof(*out));
	}
	return ok;
}
