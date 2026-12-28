#include "msgpack.h"

#include "../core/array.h"
#include "../core/class_db.h"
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

namespace {

struct Decoder {
	const unsigned char *data;
	size_t size, pos;
	bool failed;

	uint64_t number(int p_bytes) {
		if (size - pos < (size_t)p_bytes) {
			failed = true;
			return 0;
		}
		uint64_t v = 0;
		for (int i = 0; i < p_bytes; i++) {
			v = (v << 8) | data[pos++];
		}
		return v;
	}

	Variant string(uint64_t p_length) {
		if (failed || p_length > size - pos) {
			failed = true;
			return Variant();
		}
		String s((const char *)data + pos, (size_t)p_length);
		pos += (size_t)p_length;
		return s;
	}

	Variant array(uint64_t p_length, int p_depth) {
		Array a;
		for (uint64_t i = 0; i < p_length && !failed; i++) {
			a.push_back(value(p_depth + 1));
		}
		return a;
	}

	Variant map(uint64_t p_length, int p_depth) {
		Dictionary d;
		for (uint64_t i = 0; i < p_length && !failed; i++) {
			Variant key = value(p_depth + 1);
			d.set(key, value(p_depth + 1));
		}
		return d;
	}

	Variant value(int p_depth) {
		if (p_depth > 200) {
			failed = true;
		}
		int c = (int)number(1);
		if (failed) {
			return Variant();
		}
		if (c < 0x80) {
			return Variant((int64_t)c);
		}
		if (c < 0x90) {
			return map(c & 15, p_depth);
		}
		if (c < 0xa0) {
			return array(c & 15, p_depth);
		}
		if (c < 0xc0) {
			return string(c & 31);
		}
		if (c >= 0xe0) {
			return Variant((int64_t)c - 256);
		}
		switch (c) {
			case 0xc0:
				return Variant();
			case 0xc2:
			case 0xc3:
				return Variant(c == 0xc3);
			case 0xc4:
			case 0xc5:
			case 0xc6:
				return string(number(1 << (c - 0xc4)));
			case 0xc7:
			case 0xc8:
			case 0xc9: {
				uint64_t length = number(1 << (c - 0xc7));
				number(1); // The extension's type.
				return string(length);
			}
			case 0xca: {
				uint32_t bits = (uint32_t)number(4);
				float f;
				memcpy(&f, &bits, sizeof(f));
				return Variant((double)f);
			}
			case 0xcb: {
				uint64_t bits = number(8);
				double d;
				memcpy(&d, &bits, sizeof(d));
				return Variant(d);
			}
			case 0xcc:
			case 0xcd:
			case 0xce:
			case 0xcf:
				return Variant((int64_t)number(1 << (c - 0xcc)));
			case 0xd0:
				return Variant((int64_t)(int8_t)number(1));
			case 0xd1:
				return Variant((int64_t)(int16_t)number(2));
			case 0xd2:
				return Variant((int64_t)(int32_t)number(4));
			case 0xd3:
				return Variant((int64_t)number(8));
			case 0xd4:
			case 0xd5:
			case 0xd6:
			case 0xd7:
			case 0xd8:
				number(1);
				return string((uint64_t)1 << (c - 0xd4));
			case 0xd9:
			case 0xda:
			case 0xdb:
				return string(number(1 << (c - 0xd9)));
			case 0xdc:
			case 0xdd:
				return array(number(c == 0xdc ? 2 : 4), p_depth);
			case 0xde:
			case 0xdf:
				return map(number(c == 0xde ? 2 : 4), p_depth);
		}
		failed = true; // 0xc1 is never used.
		return Variant();
	}
};

} // namespace

Error msgpack_decode(const String &p_bytes, Variant &r_value) {
	Decoder d = { (const unsigned char *)p_bytes.data(), p_bytes.size(), 0, false };
	Variant v = d.value(0);
	if (d.failed || d.pos != d.size) {
		return ERR_PARSE_ERROR;
	}
	r_value = v;
	return OK;
}

void MessagePack::_bind_methods() {
	ClassDB::bind_static_method("MessagePack", D_METHOD("parse", "bytes"), &MessagePack::parse);
	ClassDB::bind_static_method("MessagePack", D_METHOD("stringify", "value"), &MessagePack::stringify);
}

Variant MessagePack::parse(const String &p_bytes) {
	Variant v;
	return msgpack_decode(p_bytes, v) == OK ? v : Variant();
}
