// msgpack.h - encodes Variants (as parsed from JSON) to MessagePack, and decodes it. The packager converts
// Sunaba's JSON resource formats (.vscn, .vpfb, ...) with it, as gamepak does.
#ifndef FZ_MSGPACK_H
#define FZ_MSGPACK_H

#include "../core/error_list.h"
#include "../core/object.h"
#include "../core/variant.h"

// Encodes nil, bool, int, float, String/StringName, Array and Dictionary; anything else is
// written as its string form.
String msgpack_encode(const Variant &p_value);
// Binary data and extension types are read as strings. Fails on data that is cut short, nested too
// deeply or followed by something else.
Error msgpack_decode(const String &p_bytes, Variant &r_value);

// The scripts' class: MessagePack.parse(bytes) and MessagePack.stringify(value), like Json.
class MessagePack : public Object {
	FZCLASS(MessagePack, Object)

protected:
	static void _bind_methods();

public:
	MessagePack() {}
	// The value, or nil if p_bytes is not valid MessagePack.
	static Variant parse(const String &p_bytes);
	static String stringify(const Variant &p_value) { return msgpack_encode(p_value); }
};

#endif
