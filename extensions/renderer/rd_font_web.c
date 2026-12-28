/* rd_font_web.c - glyph rasterizing for the Renderer extension in a web page (see rd.h): the browser
 * draws them in a canvas (rd_font_web.js), and finds other fonts for characters that a font lacks.
 */
#include "rd.h"
#include <stdlib.h>
#include <string.h>

/* In rd_font_web.js. Returns the font's number, or 0. Waits for the browser to load a file. */
int web_font_open(const char *family, const unsigned char *data, int length, int size, int weight, int italic);
void web_font_close(int id);
void web_font_metrics(int id, int *ascent, int *descent);
/* out is width, height, left, top and advance. Returns the malloc'ed alpha, or NULL for an empty one. */
unsigned char *web_font_glyph(int id, unsigned codepoint, int scale, int out[5]);

struct RdFont {
	int id;
	int ascent, descent;
};

RdFont *rd_font_open(const char *family, const unsigned char *data, int length, int size, int weight, int italic, char *error) {
	RdFont *f = (RdFont *)calloc(1, sizeof(RdFont));
	if (!f) {
		rd_set_error(error, "Cannot allocate the font");
		return NULL;
	}
	f->id = web_font_open(family ? family : "", data, length, size, weight, italic);
	if (!f->id) {
		free(f);
		rd_set_error(error, data ? "Not a TrueType or OpenType font" : "Cannot create the font");
		return NULL;
	}
	web_font_metrics(f->id, &f->ascent, &f->descent);
	return f;
}

void rd_font_close(RdFont *f) {
	if (!f) return;
	web_font_close(f->id);
	free(f);
}

void rd_font_metrics(const RdFont *f, int *ascent, int *descent) {
	*ascent = f->ascent;
	*descent = f->descent;
}

int rd_font_glyph(RdFont *f, unsigned codepoint, int scale, RdGlyph *out) {
	int box[5] = {0, 0, 0, 0, 0};
	memset(out, 0, sizeof(*out));
	if (codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint < 0xE000)) codepoint = 0xFFFD;
	out->alpha = web_font_glyph(f->id, codepoint, scale, box);
	out->advance = box[4];
	if (!out->alpha) return box[0] == 0; /* a space, unless there was no memory */
	out->width = box[0];
	out->height = box[1];
	out->left = box[2];
	out->top = box[3];
	return 1;
}
