// msgpack.h - encodes Variants (as parsed from JSON) to MessagePack. The packager converts
// Sunaba's JSON resource formats (.vscn, .vpfb, ...) with it, as gamepak does.
#ifndef FZ_MSGPACK_H
#define FZ_MSGPACK_H

#include "../core/variant.h"

// Encodes nil, bool, int, float, String/StringName, Array and Dictionary; anything else is
// written as its string form.
String msgpack_encode(const Variant &p_value);

#endif
