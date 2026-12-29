/* compat_text.c - Core Text functions that Mac OS X 10.6 lacks (see compat.sh). */
#include <CoreText/CoreText.h>

/* Since 10.7. */
void CTFontDrawGlyphs(CTFontRef font, const CGGlyph glyphs[], const CGPoint positions[], size_t count, CGContextRef context) {
	CGFontRef graphics_font = CTFontCopyGraphicsFont(font, NULL);
	CGAffineTransform matrix = CTFontGetMatrix(font), back = CGAffineTransformInvert(matrix);
	size_t i;
	CGContextSaveGState(context);
	CGContextSetFont(context, graphics_font);
	CGContextSetFontSize(context, CTFontGetSize(font));
	CGContextSetTextMatrix(context, matrix);
	for (i = 0; i < count; ++i) {
		/* The matrix is for the glyph, not for where it goes. */
		CGPoint position = CGPointApplyAffineTransform(positions[i], back);
		CGContextShowGlyphsAtPositions(context, &glyphs[i], &position, 1);
	}
	CGContextRestoreGState(context);
	CGFontRelease(graphics_font);
}
