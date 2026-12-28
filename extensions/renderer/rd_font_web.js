// rd_font_web.js - the page's side of rd_font_web.c, as an Emscripten library.
addToLibrary({
	$WebFonts: {
		fonts: [null], // By number: { family, size, weight, italic }.
		files: new Map(), // By their bytes' hash: { family, face, refs }.
		names: 0,
		context: null,

		// A 2D context with room for a glyph.
		canvas(width, height) {
			let context = WebFonts.context;
			if (!context) {
				context = WebFonts.context = document.createElement('canvas').getContext('2d', { willReadFrequently: true });
			}
			const canvas = context.canvas;
			if (canvas.width < width) canvas.width = width;
			if (canvas.height < height) canvas.height = height;
			return context;
		},

		// The context, set to write in the font.
		select(font, scale) {
			const context = WebFonts.canvas(1, 1);
			context.font = `${font.italic ? 'italic ' : ''}${font.weight} ${font.size * scale}px "${font.family}", sans-serif`;
			context.textBaseline = 'alphabetic';
			context.fillStyle = '#000';
			return context;
		},

		// How far the font goes above and below the line, for browsers whose canvas does not say (Pale Moon).
		measure(font) {
			const span = document.createElement('span');
			const mark = document.createElement('span');
			span.style.cssText = 'position: absolute; left: 0; top: 0; visibility: hidden; white-space: pre; line-height: normal; padding: 0; border: 0;';
			span.style.font = WebFonts.select(font, 1).font;
			mark.style.cssText = 'display: inline-block; width: 0; height: 0;'; // Stands on the line.
			span.append('x', mark);
			document.body.append(span);
			const box = span.getBoundingClientRect();
			const line = mark.getBoundingClientRect().bottom;
			span.remove();
			return { fontBoundingBoxAscent: line - box.top, fontBoundingBoxDescent: box.bottom - line };
		},

		// The same for where a glyph's pixels are: it is drawn with room around it, and looked at.
		find(font, scale, text, advance) {
			const room = Math.ceil(font.size * scale);
			const width = Math.ceil(advance) + 2 * room, height = 3 * room;
			WebFonts.canvas(width, height);
			const context = WebFonts.select(font, scale);
			context.clearRect(0, 0, width, height);
			context.fillText(text, room, 2 * room);
			const pixels = context.getImageData(0, 0, width, height).data;
			let left = width, right = 0, top = height, bottom = 0;
			for (let y = 0, i = 3; y < height; y++) {
				for (let x = 0; x < width; x++, i += 4) {
					if (!pixels[i]) continue;
					left = Math.min(left, x);
					right = Math.max(right, x + 1);
					top = Math.min(top, y);
					bottom = y + 1;
				}
			}
			return {
				actualBoundingBoxLeft: room - left, actualBoundingBoxRight: right - room,
				actualBoundingBoxAscent: 2 * room - top, actualBoundingBoxDescent: bottom - 2 * room,
			};
		},
	},

	web_font_open__deps: ['$WebFonts', '$UTF8ToString'],
	web_font_open__async: 'auto',
	web_font_open: async (family, data, length, size, weight, italic) => {
		if (typeof document === 'undefined') return 0;
		let name = UTF8ToString(family).replace(/["\\\n]/g, '');
		let file = null;
		if (data) {
			const bytes = HEAPU8.slice(data, data + length);
			let hash = length;
			for (const byte of bytes) hash = Math.imul(hash ^ byte, 16777619);
			file = WebFonts.files.get(hash);
			if (!file) {
				name = `BubbleRT font ${++WebFonts.names}`;
				// A file has the weight it has, unless it is variable: with this range, the browser does not
				// thicken one that is not.
				const face = new FontFace(name, bytes, { weight: '1 1000' });
				try {
					await face.load();
				} catch (error) {
					return 0;
				}
				document.fonts.add(face);
				file = { family: name, face, hash, refs: 0 };
				WebFonts.files.set(hash, file);
			}
			file.refs++;
			name = file.family;
		}
		WebFonts.fonts.push({ family: name, size, weight: weight > 0 ? Math.min(weight, 1000) : 400, italic, file });
		return WebFonts.fonts.length - 1;
	},

	web_font_close__deps: ['$WebFonts'],
	web_font_close: (id) => {
		const file = WebFonts.fonts[id].file;
		WebFonts.fonts[id] = null;
		if (file && !--file.refs) {
			document.fonts.delete(file.face);
			WebFonts.files.delete(file.hash);
		}
	},

	web_font_metrics__deps: ['$WebFonts'],
	web_font_metrics: (id, ascent, descent) => {
		let metrics = WebFonts.select(WebFonts.fonts[id], 1).measureText('x');
		if (metrics.fontBoundingBoxAscent === undefined) metrics = WebFonts.measure(WebFonts.fonts[id]);
		{{{ makeSetValue('ascent', 0, 'Math.ceil(metrics.fontBoundingBoxAscent)', 'i32') }}};
		{{{ makeSetValue('descent', 0, 'Math.ceil(metrics.fontBoundingBoxDescent)', 'i32') }}};
	},

	web_font_glyph__deps: ['$WebFonts', 'malloc'],
	web_font_glyph: (id, codepoint, scale, out) => {
		const font = WebFonts.fonts[id];
		const text = String.fromCodePoint(codepoint);
		const box = out >> 2;
		HEAP32[box + 4] = Math.round(WebFonts.select(font, 1).measureText(text).width);
		let context = WebFonts.select(font, scale);
		let m = context.measureText(text);
		if (m.actualBoundingBoxAscent === undefined) m = WebFonts.find(font, scale, text, m.width);
		if (m.actualBoundingBoxLeft + m.actualBoundingBoxRight <= 0 ||
				m.actualBoundingBoxAscent + m.actualBoundingBoxDescent <= 0) return 0;
		// One more pixel on each side, for antialiasing.
		const left = Math.floor(-m.actualBoundingBoxLeft) - 1;
		const top = Math.ceil(m.actualBoundingBoxAscent) + 1;
		const width = Math.ceil(m.actualBoundingBoxRight) + 1 - left;
		const height = top + Math.ceil(m.actualBoundingBoxDescent) + 1;
		WebFonts.canvas(width, height);
		context = WebFonts.select(font, scale); // A canvas forgets it when it grows.
		context.clearRect(0, 0, width, height);
		context.fillText(text, -left, top);
		const pixels = context.getImageData(0, 0, width, height).data;
		HEAP32[box] = width;
		HEAP32[box + 1] = height;
		HEAP32[box + 2] = left;
		HEAP32[box + 3] = top;
		const alpha = _malloc(width * height);
		if (alpha) {
			for (let i = 0; i < width * height; i++) HEAPU8[alpha + i] = pixels[i * 4 + 3];
		}
		return alpha;
	},
});
