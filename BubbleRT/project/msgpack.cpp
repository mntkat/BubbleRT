#include "msgpack.h"

#include "../core/array.h"
#include "../core/dictionary.h"

#include <string.h>

static void put_be(String &r_out, uint64_t p_value, int p_bytes) {
	for (int i = p_bytes - 1; i >= 0; i--) {
		r_out += (char)((p_value >> (i * 8)) & 0xFF);
	}
}

static void encode_int(String &r_out, int64_t v) {
	if (v >= 0) {
		if (v < 128) {
			r_out += (char)v;
		} else if (v <= 0xFF) {
			r_out += (char)0xcc;
			put_be(r_out, (uint64_t)v, 1);
		} else if (v <= 0xFFFF) {
			r_out += (char)0xcd;
			put_be(r_out, (uint64_t)v, 2);
		} else if (v <= (int64_t)0xFFFFFFFF) {
			r_out += (char)0xce;
			put_be(r_out, (uint64_t)v, 4);
		} else {
			r_out += (char)0xcf;
			put_be(r_out, (uint64_t)v, 8);
		}
	} else {
		if (v >= -32) {
			r_out += (char)(v & 0xFF);
		} else if (v >= -128) {
			r_out += (char)0xd0;
			put_be(r_out, (uint64_t)v, 1);
		} else if (v >= -32768) {
			r_out += (char)0xd1;
			put_be(r_out, (uint64_t)v, 2);
		} else if (v >= -2147483647 - 1) {
			r_out += (char)0xd2;
			put_be(r_out, (uint64_t)v, 4);
		} else {
			r_out += (char)0xd3;
			put_be(r_out, (uint64_t)v, 8);
		}
	}
}

static void encode_string(String &r_out, const String &s) {
	size_t n = s.size();
	if (n < 32) {
		r_out += (char)(0xa0 | n);
	} else if (n <= 0xFF) {
		r_out += (char)0xd9;
		put_be(r_out, n, 1);
	} else if (n <= 0xFFFF) {
		r_out += (char)0xda;
		put_be(r_out, n, 2);
	} else {
		r_out += (char)0xdb;
		put_be(r_out, n, 4);
	}
	r_out += s;
}

static void encode_length(String &r_out, size_t n, unsigned char p_fix, unsigned char p_16) {
	if (n < 16) {
		r_out += (char)(p_fix | n);
	} else if (n <= 0xFFFF) {
		r_out += (char)p_16;
		put_be(r_out, n, 2);
	} else {
		r_out += (char)(p_16 + 1);
		put_be(r_out, n, 4);
	}
}

static void encode(String &r_out, const Variant &v) {
	switch (v.get_type()) {
		case Variant::NIL:
			r_out += (char)0xc0;
			break;
		case Variant::BOOL:
			r_out += (char)(v.as_bool() ? 0xc3 : 0xc2);
			break;
		case Variant::INT:
			encode_int(r_out, v.as_int());
			break;
		case Variant::FLOAT: {
			double d = v.as_float();
			uint64_t bits;
			memcpy(&bits, &d, sizeof(bits));
			r_out += (char)0xcb;
			put_be(r_out, bits, 8);
		} break;
		case Variant::ARRAY: {
			Array a = v.as_array();
			encode_length(r_out, a.size(), 0x90, 0xdc);
			for (int i = 0; i < a.size(); i++) {
				encode(r_out, a[i]);
			}
		} break;
		case Variant::DICTIONARY: {
			Dictionary d = v.as_dictionary();
			encode_length(r_out, d.size(), 0x80, 0xde);
			for (int i = 0; i < d.size(); i++) {
				encode(r_out, d.get_key_at_index(i));
				encode(r_out, d.get_value_at_index(i));
			}
		} break;
		default:
			encode_string(r_out, v.as_string());
			break;
	}
}

String msgpack_encode(const Variant &p_value) {
	String out;
	encode(out, p_value);
	return out;
}
