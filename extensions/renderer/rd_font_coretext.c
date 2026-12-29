/* rd_font_coretext.c - glyph rasterizing for the Renderer extension on macOS, with Core Text (see
 * rd.h).
 *
 * A font is an installed one, by family name, or a TrueType/OpenType file given as bytes.
 * Characters the font lacks come from the fonts macOS has for them.
 */
#include "rd.h"
#include <CoreText/CoreText.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct RdFont {
	CTFontRef font; /* at one pixel to a unit, which the metrics are from */
	CTFontRef scaled; /* at the scale glyphs were last asked for */
	int scale;
};

/* The weights that fonts give (100 to 900), as Core Text has them (-1 to 1). */
static CGFloat ct_weight(int weight) {
	static const CGFloat weights[] = {-0.8, -0.6, -0.4, 0, 0.23, 0.3, 0.4, 0.56, 0.62};
	int i = (weight + 50) / 100 - 1;
	return weights[i < 0 ? 0 : i > 8 ? 8 : i];
}

/* A font that is not slanted, slanted. */
static CTFontRef slant(CTFontRef font) {
	CGAffineTransform matrix = CGAffineTransformMake(1, 0, 0.2, 1, 0, 0);
	CTFontRef slanted = CTFontCreateCopyWithAttributes(font, CTFontGetSize(font), &matrix, NULL);
	if (!slanted) return font;
	CFRelease(font);
	return slanted;
}

/* How far a font of the family is from the one asked for. */
static double distance(CTFontDescriptorRef descriptor, CGFloat weight, int italic) {
	CFDictionaryRef traits = (CFDictionaryRef)CTFontDescriptorCopyAttribute(descriptor, kCTFontTraitsAttribute);
	CFNumberRef number;
	double found = 0, width = 0;
	int symbolic = 0;
	if (!traits) return 100;
	number = (CFNumberRef)CFDictionaryGetValue(traits, kCTFontWeightTrait);
	if (number) CFNumberGetValue(number, kCFNumberDoubleType, &found);
	number = (CFNumberRef)CFDictionaryGetValue(traits, kCTFontWidthTrait);
	if (number) CFNumberGetValue(number, kCFNumberDoubleType, &width);
	number = (CFNumberRef)CFDictionaryGetValue(traits, kCTFontSymbolicTrait);
	if (number) CFNumberGetValue(number, kCFNumberSInt32Type, &symbolic);
	CFRelease(traits);
	/* Not a condensed one, then the right slant, then the nearest weight. */
	return fabs(width) * 20 + (!(symbolic & kCTFontTraitItalic) != !italic ? 5 : 0) + fabs(found - weight);
}

/* The member of a family that is nearest to what was asked for, or NULL without the family. */
static CTFontRef find_member(CFStringRef family, int size, int weight, int italic) {
	CFDictionaryRef attributes = CFDictionaryCreate(NULL, (const void **)&kCTFontFamilyNameAttribute,
			(const void **)&family, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	CTFontDescriptorRef descriptor = CTFontDescriptorCreateWithAttributes(attributes);
	CFArrayRef members = CTFontDescriptorCreateMatchingFontDescriptors(descriptor, NULL);
	CTFontRef font = NULL;
	if (members) {
		CTFontDescriptorRef best = NULL;
		double nearest = 0;
		CFIndex i;
		for (i = 0; i < CFArrayGetCount(members); ++i) {
			CTFontDescriptorRef member = (CTFontDescriptorRef)CFArrayGetValueAtIndex(members, i);
			double d = distance(member, ct_weight(weight > 0 ? weight : 400), italic);
			if (!best || d < nearest) {
				best = member;
				nearest = d;
			}
		}
		if (best) font = CTFontCreateWithFontDescriptor(best, size, NULL);
		CFRelease(members);
	}
	CFRelease(descriptor);
	CFRelease(attributes);
	return font;
}

/* Has this process use a family's own files, which are named after it as a rule. */
static void register_files(const char *family) {
	static const char *const folders[] = {"/System/Library/Fonts/Supplemental", "/System/Library/Fonts", "/Library/Fonts"};
	static const char *const styles[] = {"", " Bold", " Italic", " Bold Italic"};
	static const char *const endings[] = {".ttf", ".ttc", ".otf"};
	char path[1024];
	int i;
	if (strchr(family, '/')) return;
	for (i = 0; i < 3 * 4 * 3; ++i) {
		CFURLRef url;
		snprintf(path, sizeof(path), "%s/%s%s%s", folders[i / 12], family, styles[i / 3 % 4], endings[i % 3]);
		if (access(path, R_OK)) continue;
		url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
		if (!url) continue;
		CTFontManagerRegisterFontsForURL(url, kCTFontManagerScopeProcess, NULL);
		CFRelease(url);
	}
}

static CTFontRef open_family(const char *family, int size, int weight, int italic) {
	static int listed;
	CFStringRef name = CFStringCreateWithCString(NULL, family, kCFStringEncodingUTF8);
	CTFontRef font;
	if (!name) return NULL;
	font = find_member(name, size, weight, italic);
	/* On macOS 27, a program without a bundle finds no installed font by name until it has listed
	 * them all. That can take a second or more, so the likely files are tried first. */
	if (!font) {
		register_files(family);
		font = find_member(name, size, weight, italic);
	}
	if (!font && !listed) {
		CFArrayRef families = CTFontManagerCopyAvailableFontFamilyNames();
		if (families) CFRelease(families);
		listed = 1;
		font = find_member(name, size, weight, italic);
	}
	/* The full name of one font, or a stand-in for a font that is not installed. */
	if (!font) font = CTFontCreateWithName(name, size, NULL);
	if (font && italic && !(CTFontGetSymbolicTraits(font) & kCTFontTraitItalic)) font = slant(font);
	CFRelease(name);
	return font;
}

static CTFontRef open_data(const unsigned char *data, int length, int size, int weight, int italic) {
	CFDataRef bytes = CFDataCreate(NULL, data, length);
#if MAC_OS_X_VERSION_MIN_REQUIRED < 1090
	/* CTFontManagerCreateFontDescriptorFromData is not in 10.6. */
	CGDataProviderRef provider = bytes ? CGDataProviderCreateWithCFData(bytes) : NULL;
	CGFontRef file = provider ? CGFontCreateWithDataProvider(provider) : NULL;
	CTFontRef font = file ? CTFontCreateWithGraphicsFont(file, size, NULL, NULL) : NULL;
	if (file) CGFontRelease(file);
	if (provider) CGDataProviderRelease(provider);
#else
	CTFontDescriptorRef descriptor = bytes ? CTFontManagerCreateFontDescriptorFromData(bytes) : NULL;
	CTFontRef font = descriptor ? CTFontCreateWithFontDescriptor(descriptor, size, NULL) : NULL;
	if (descriptor) CFRelease(descriptor);
#endif
	if (bytes) CFRelease(bytes);
	if (font && italic && !(CTFontGetSymbolicTraits(font) & kCTFontTraitItalic)) font = slant(font);
	/* A file has the weight it has, unless it is variable. */
	if (font && weight > 0) {
		CFArrayRef axes = CTFontCopyVariationAxes(font);
		if (axes) {
			int tag = 'wght';
			double value = weight;
			CFNumberRef key = CFNumberCreate(NULL, kCFNumberIntType, &tag);
			CFNumberRef number = CFNumberCreate(NULL, kCFNumberDoubleType, &value);
			CFDictionaryRef variation = CFDictionaryCreate(NULL, (const void **)&key, (const void **)&number, 1,
					&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
			CFDictionaryRef attributes = CFDictionaryCreate(NULL, (const void **)&kCTFontVariationAttribute,
					(const void **)&variation, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
			CTFontDescriptorRef varied = CTFontDescriptorCreateWithAttributes(attributes);
			CGAffineTransform matrix = CTFontGetMatrix(font);
			CTFontRef other = CTFontCreateCopyWithAttributes(font, size, &matrix, varied);
			if (other) {
				CFRelease(font);
				font = other;
			}
			CFRelease(varied);
			CFRelease(attributes);
			CFRelease(variation);
			CFRelease(number);
			CFRelease(key);
			CFRelease(axes);
		}
	}
	return font;
}

RdFont *rd_font_open(const char *family, const unsigned char *data, int length, int size, int weight, int italic, char *error) {
	RdFont *f = (RdFont *)calloc(1, sizeof(RdFont));
	if (!f) {
		rd_set_error(error, "Cannot allocate the font");
		return NULL;
	}
	f->font = data ? open_data(data, length, size, weight, italic) : open_family(family, size, weight, italic);
	if (!f->font) {
		free(f);
		rd_set_error(error, data ? "Not a TrueType or OpenType font" : "Cannot create the font");
		return NULL;
	}
	return f;
}

void rd_font_close(RdFont *f) {
	if (!f) return;
	if (f->scaled) CFRelease(f->scaled);
	CFRelease(f->font);
	free(f);
}

void rd_font_metrics(const RdFont *f, int *ascent, int *descent) {
	*ascent = (int)ceil(CTFontGetAscent(f->font));
	*descent = (int)ceil(CTFontGetDescent(f->font));
}

/* The font and glyph for a character: the font itself, or another that has it. */
static CTFontRef font_for(CTFontRef font, unsigned codepoint, CGGlyph *glyph) {
	UniChar units[2];
	CGGlyph glyphs[2] = {0, 0};
	CFIndex count = 1;
	CFStringRef text;
	CTFontRef other;
	if (codepoint > 0x10FFFF || (codepoint >= 0xD800 && codepoint < 0xE000)) codepoint = 0xFFFD;
	if (codepoint < 0x10000) {
		units[0] = (UniChar)codepoint;
	} else {
		units[0] = (UniChar)(0xD800 + ((codepoint - 0x10000) >> 10));
		units[1] = (UniChar)(0xDC00 + ((codepoint - 0x10000) & 0x3FF));
		count = 2;
	}
	*glyph = 0;
	if (CTFontGetGlyphsForCharacters(font, units, glyphs, count)) {
		*glyph = glyphs[0];
		return (CTFontRef)CFRetain(font);
	}
	text = CFStringCreateWithCharacters(NULL, units, count);
	other = CTFontCreateForString(font, text, CFRangeMake(0, count));
	CFRelease(text);
	if (other && CTFontGetGlyphsForCharacters(other, units, glyphs, count)) {
		*glyph = glyphs[0];
		return other;
	}
	if (other) CFRelease(other);
	return (CTFontRef)CFRetain(font); /* the glyph for missing characters */
}

int rd_font_glyph(RdFont *f, unsigned codepoint, int scale, RdGlyph *out) {
	CTFontRef font;
	CGGlyph glyph;
	CGSize advance = {0, 0};
	CGRect box;
	CGContextRef context;
	CGPoint origin;
	int left, bottom, right, top;
	memset(out, 0, sizeof(*out));
	if (!f->scaled || f->scale != scale) {
		CGAffineTransform matrix = CTFontGetMatrix(f->font);
		if (f->scaled) CFRelease(f->scaled);
		f->scaled = CTFontCreateCopyWithAttributes(f->font, CTFontGetSize(f->font) * scale, &matrix, NULL);
		f->scale = scale;
		if (!f->scaled) return 0;
	}
	font = font_for(f->font, codepoint, &glyph);
	CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &advance, 1);
	CFRelease(font);
	out->advance = (int)floor(advance.width + 0.5);
	font = font_for(f->scaled, codepoint, &glyph);
	box = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &glyph, NULL, 1);
	if (CGRectIsEmpty(box)) {
		CFRelease(font);
		return 1; /* a space */
	}
	/* One more pixel on each side, for antialiasing. */
	left = (int)floor(CGRectGetMinX(box)) - 1;
	bottom = (int)floor(CGRectGetMinY(box)) - 1;
	right = (int)ceil(CGRectGetMaxX(box)) + 1;
	top = (int)ceil(CGRectGetMaxY(box)) + 1;
	out->width = right - left;
	out->height = top - bottom;
	out->left = left;
	out->top = top;
	out->alpha = (unsigned char *)calloc((size_t)out->width, (size_t)out->height);
	context = out->alpha ? CGBitmapContextCreate(out->alpha, (size_t)out->width, (size_t)out->height, 8, (size_t)out->width,
			NULL, (CGBitmapInfo)kCGImageAlphaOnly) : NULL;
	if (!context) {
		CFRelease(font);
		free(out->alpha);
		out->alpha = NULL;
		out->width = out->height = 0;
		return 0;
	}
	CGContextSetShouldAntialias(context, true);
	CGContextSetShouldSmoothFonts(context, false);
	CGContextSetShouldSubpixelPositionFonts(context, false);
	CGContextSetGrayFillColor(context, 0, 1);
	origin = CGPointMake(-left, -bottom);
	CTFontDrawGlyphs(font, &glyph, &origin, 1, context);
	CGContextRelease(context);
	CFRelease(font);
	return 1;
}
