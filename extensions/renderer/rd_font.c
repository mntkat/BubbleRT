/* rd_font.c - glyph rasterizing for the Renderer extension, with GDI (see rd.h).
 *
 * A font is an installed one, by family name, or a TrueType/OpenType file given as bytes,
 * which is registered for this process only. Characters the font lacks come from fallback
 * fonts that Windows versions ship.
 */
#include "rd.h"
#include <stdlib.h>
#include <string.h>

typedef struct MemoryFont {
	unsigned hash;
	int length, refs;
	HANDLE resource;
	WCHAR family[LF_FACESIZE];
	int weight, italic;
	struct MemoryFont *next;
} MemoryFont;

static const WCHAR *const fallback_names[] = {
	L"Segoe UI", L"Tahoma", L"Segoe UI Symbol", L"Yu Gothic UI", L"MS UI Gothic", L"Microsoft YaHei", L"SimSun",
	L"Malgun Gothic", L"Gulim", L"Arial Unicode MS", L"Lucida Sans Unicode"
};
#define FALLBACK_COUNT (sizeof(fallback_names) / sizeof(fallback_names[0]))

struct RdFont {
	HDC dc;
	HFONT font;
	HFONT fallbacks[FALLBACK_COUNT];
	int fallback_tried[FALLBACK_COUNT];
	int size;
	MemoryFont *memory;
	TEXTMETRICW metrics;
};

static MemoryFont *memory_fonts;

static unsigned be16(const unsigned char *p) {
	return (unsigned)p[0] << 8 | p[1];
}

static unsigned be32(const unsigned char *p) {
	return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

/* A table of an sfnt file, or NULL. */
static const unsigned char *find_table(const unsigned char *data, unsigned length, const char *tag, unsigned *size) {
	unsigned count, i;
	if (length < 12) return NULL;
	count = be16(data + 4);
	for (i = 0; i < count && 12 + (i + 1) * 16 <= length; ++i) {
		const unsigned char *entry = data + 12 + i * 16;
		if (!memcmp(entry, tag, 4)) {
			unsigned offset = be32(entry + 8);
			*size = be32(entry + 12);
			return offset <= length && *size <= length - offset ? data + offset : NULL;
		}
	}
	return NULL;
}

/* The family name GDI knows the font by (name 1, for Windows), its weight and slant. */
static int read_names(const unsigned char *data, unsigned length, MemoryFont *out) {
	unsigned size, count, strings, i, k;
	const unsigned char *t = find_table(data, length, "OS/2", &size);
	out->weight = FW_NORMAL;
	out->italic = 0;
	if (t && size >= 64) {
		out->weight = (int)be16(t + 4);
		out->italic = be16(t + 62) & 1;
	}
	t = find_table(data, length, "name", &size);
	if (!t || size < 6) return 0;
	count = be16(t + 2);
	strings = be16(t + 4);
	out->family[0] = 0;
	for (i = 0; i < count && 6 + (i + 1) * 12 <= size; ++i) {
		const unsigned char *r = t + 6 + i * 12;
		unsigned bytes = be16(r + 8), offset = strings + be16(r + 10);
		if (be16(r) != 3 || be16(r + 6) != 1 || offset + bytes > size) continue;
		if (out->family[0] && be16(r + 4) != 0x409) continue; /* prefer English */
		for (k = 0; k < bytes / 2 && k < LF_FACESIZE - 1; ++k) out->family[k] = (WCHAR)be16(t + offset + k * 2);
		out->family[k] = 0;
	}
	return out->family[0] != 0;
}

static MemoryFont *memory_font_open(const unsigned char *data, int length, char *error) {
	unsigned hash = 2166136261u;
	MemoryFont *m;
	DWORD installed = 0;
	int i;
	for (i = 0; i < length; ++i) hash = (hash ^ data[i]) * 16777619u;
	for (m = memory_fonts; m; m = m->next) {
		if (m->hash == hash && m->length == length) {
			++m->refs;
			return m;
		}
	}
	m = (MemoryFont *)calloc(1, sizeof(MemoryFont));
	if (!m) {
		rd_set_error(error, "Cannot allocate the font");
		return NULL;
	}
	if (!read_names(data, (unsigned)length, m)) {
		free(m);
		rd_set_error(error, "Not a TrueType or OpenType font");
		return NULL;
	}
	m->resource = AddFontMemResourceEx((void *)data, (DWORD)length, NULL, &installed);
	if (!m->resource) {
		free(m);
		rd_set_error(error, "Windows cannot load the font");
		return NULL;
	}
	m->hash = hash;
	m->length = length;
	m->refs = 1;
	m->next = memory_fonts;
	memory_fonts = m;
	return m;
}

static void memory_font_close(MemoryFont *font) {
	MemoryFont **p;
	if (!font || --font->refs) return;
	for (p = &memory_fonts; *p; p = &(*p)->next) {
		if (*p == font) {
			*p = font->next;
			break;
		}
	}
	RemoveFontMemResourceEx(font->resource);
	free(font);
}

static HFONT make_font(const WCHAR *family, int size, int weight, int italic) {
	return CreateFontW(-size, 0, 0, 0, weight, italic, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
			CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
}

static RdFont *open_font(const WCHAR *family, const unsigned char *data, int length, int size, int weight, int italic, char *error) {
	RdFont *f = (RdFont *)calloc(1, sizeof(RdFont));
	if (!f) {
		rd_set_error(error, "Cannot allocate the font");
		return NULL;
	}
	f->size = size;
	if (data) {
		f->memory = memory_font_open(data, length, error);
		if (!f->memory) {
			free(f);
			return NULL;
		}
		family = f->memory->family;
		if (weight <= 0) weight = f->memory->weight;
		italic = italic || f->memory->italic;
	}
	f->dc = CreateCompatibleDC(NULL);
	f->font = make_font(family, size, weight > 0 ? weight : FW_NORMAL, italic);
	if (!f->dc || !f->font) {
		rd_font_close(f);
		rd_set_error(error, "Cannot create the font");
		return NULL;
	}
	SelectObject(f->dc, f->font);
	GetTextMetricsW(f->dc, &f->metrics);
	if (!(f->metrics.tmPitchAndFamily & TMPF_TRUETYPE) && !(f->metrics.tmPitchAndFamily & TMPF_VECTOR)) {
		/* A bitmap font (no such family on an old Windows): glyph outlines need TrueType. */
		DeleteObject(SelectObject(f->dc, GetStockObject(SYSTEM_FONT)));
		f->font = make_font(L"Tahoma", size, weight > 0 ? weight : FW_NORMAL, italic);
		SelectObject(f->dc, f->font);
		GetTextMetricsW(f->dc, &f->metrics);
	}
	return f;
}

RdFont *rd_font_open(const char *family, const unsigned char *data, int length, int size, int weight, int italic, char *error) {
	WCHAR *wide = family ? rd_widen(family) : NULL;
	RdFont *f = NULL;
	if (wide || data) f = open_font(wide, data, length, size, weight, italic, error);
	free(wide);
	return f;
}

void rd_font_close(RdFont *f) {
	size_t i;
	if (!f) return;
	if (f->dc) {
		SelectObject(f->dc, GetStockObject(SYSTEM_FONT));
		DeleteDC(f->dc);
	}
	if (f->font) DeleteObject(f->font);
	for (i = 0; i < FALLBACK_COUNT; ++i) {
		if (f->fallbacks[i]) DeleteObject(f->fallbacks[i]);
	}
	memory_font_close(f->memory);
	free(f);
}

void rd_font_metrics(const RdFont *f, int *ascent, int *descent) {
	*ascent = f->metrics.tmAscent;
	*descent = f->metrics.tmDescent;
}

static int has_glyph(HDC dc, WCHAR c) {
	WORD index = 0xFFFF;
	return GetGlyphIndicesW(dc, &c, 1, &index, GGI_MARK_NONEXISTING_GLYPHS) == 1 && index != 0xFFFF;
}

/* Selects a font that has the character; the main one if none does. */
static void select_font_for(RdFont *f, WCHAR c) {
	size_t i;
	SelectObject(f->dc, f->font);
	if (has_glyph(f->dc, c)) return;
	for (i = 0; i < FALLBACK_COUNT; ++i) {
		if (!f->fallback_tried[i]) {
			WCHAR face[LF_FACESIZE];
			f->fallback_tried[i] = 1;
			f->fallbacks[i] = make_font(fallback_names[i], f->size, FW_NORMAL, 0);
			if (f->fallbacks[i]) {
				SelectObject(f->dc, f->fallbacks[i]);
				face[0] = 0;
				GetTextFaceW(f->dc, LF_FACESIZE, face);
				if (lstrcmpiW(face, fallback_names[i])) {
					/* Not installed: GDI chose another font. */
					SelectObject(f->dc, f->font);
					DeleteObject(f->fallbacks[i]);
					f->fallbacks[i] = NULL;
				}
			}
		}
		if (f->fallbacks[i]) {
			SelectObject(f->dc, f->fallbacks[i]);
			if (has_glyph(f->dc, c)) return;
		}
	}
	SelectObject(f->dc, f->font);
}

int rd_font_glyph(RdFont *f, unsigned codepoint, int scale, RdGlyph *out) {
	static const MAT2 identity = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
	MAT2 larger = identity;
	GLYPHMETRICS gm;
	/* GDI's outlines take UTF-16 units, so characters past U+FFFF show as U+FFFD. */
	WCHAR c = (WCHAR)(codepoint < 0x10000 ? codepoint : 0xFFFD);
	DWORD bytes;
	unsigned char *gray;
	int pitch, x, y;
	memset(out, 0, sizeof(*out));
	select_font_for(f, c);
	memset(&gm, 0, sizeof(gm));
	bytes = GetGlyphOutlineW(f->dc, c, GGO_GRAY8_BITMAP, &gm, 0, NULL, &identity);
	if (bytes == GDI_ERROR) {
		out->advance = f->size / 2;
		return 1;
	}
	out->advance = gm.gmCellIncX;
	if (!bytes) return 1; /* A space. */
	if (scale > 1) {
		/* The same places in the text, with more pixels. */
		larger.eM11.value = larger.eM22.value = (short)scale;
		bytes = GetGlyphOutlineW(f->dc, c, GGO_GRAY8_BITMAP, &gm, 0, NULL, &larger);
		if (bytes == GDI_ERROR || !bytes) return 0;
	}
	gray = (unsigned char *)malloc(bytes);
	out->width = (int)gm.gmBlackBoxX;
	out->height = (int)gm.gmBlackBoxY;
	out->left = gm.gmptGlyphOrigin.x;
	out->top = gm.gmptGlyphOrigin.y;
	out->alpha = gray ? (unsigned char *)malloc((size_t)out->width * out->height) : NULL;
	if (!out->alpha || GetGlyphOutlineW(f->dc, c, GGO_GRAY8_BITMAP, &gm, bytes, gray, &larger) == GDI_ERROR) {
		free(gray);
		free(out->alpha);
		out->alpha = NULL;
		out->width = out->height = 0;
		return 0;
	}
	pitch = (out->width + 3) & ~3;
	for (y = 0; y < out->height; ++y) {
		for (x = 0; x < out->width; ++x) {
			int level = (DWORD)(y * pitch + x) < bytes ? gray[y * pitch + x] : 0; /* 0 to 64 */
			out->alpha[y * out->width + x] = (unsigned char)(level >= 64 ? 255 : level * 4);
		}
	}
	free(gray);
	return 1;
}
