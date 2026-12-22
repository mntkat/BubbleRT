#include "lua_bit32.h"

#include "../core/typedefs.h"

#include <math.h>

#include "lauxlib.h"
#include "lua.h"

// Numbers count modulo 2^32, negative ones too.
static uint32_t check_bits(lua_State *L, int p_arg) {
	double n = fmod(floor(luaL_checknumber(L, p_arg)), 4294967296.0);
	return (uint32_t)(n < 0 ? n + 4294967296.0 : n);
}

static int push_bits(lua_State *L, uint32_t p_value) {
	lua_pushnumber(L, (lua_Number)p_value);
	return 1;
}

static uint32_t and_all(lua_State *L) {
	uint32_t out = 0xFFFFFFFFu;
	for (int i = lua_gettop(L); i > 0; i--) {
		out &= check_bits(L, i);
	}
	return out;
}

static int bit_band(lua_State *L) {
	return push_bits(L, and_all(L));
}

static int bit_btest(lua_State *L) {
	lua_pushboolean(L, and_all(L) != 0);
	return 1;
}

static int bit_bor(lua_State *L) {
	uint32_t out = 0;
	for (int i = lua_gettop(L); i > 0; i--) {
		out |= check_bits(L, i);
	}
	return push_bits(L, out);
}

static int bit_bxor(lua_State *L) {
	uint32_t out = 0;
	for (int i = lua_gettop(L); i > 0; i--) {
		out ^= check_bits(L, i);
	}
	return push_bits(L, out);
}

static int bit_bnot(lua_State *L) {
	return push_bits(L, ~check_bits(L, 1));
}

// To the left; a negative p_by is to the right.
static uint32_t shift(uint32_t p_value, int p_by) {
	if (p_by <= -32 || p_by >= 32) {
		return 0;
	}
	return p_by < 0 ? p_value >> -p_by : p_value << p_by;
}

static int bit_lshift(lua_State *L) {
	return push_bits(L, shift(check_bits(L, 1), luaL_checkint(L, 2)));
}

static int bit_rshift(lua_State *L) {
	return push_bits(L, shift(check_bits(L, 1), -luaL_checkint(L, 2)));
}

static int bit_arshift(lua_State *L) {
	uint32_t value = check_bits(L, 1);
	int by = luaL_checkint(L, 2);
	if (by <= 0 || !(value & 0x80000000u)) {
		return push_bits(L, shift(value, -by));
	}
	return push_bits(L, by >= 32 ? 0xFFFFFFFFu : (value >> by) | ~(0xFFFFFFFFu >> by));
}

static int rotate(lua_State *L, int p_by) {
	uint32_t value = check_bits(L, 1);
	p_by &= 31;
	return push_bits(L, p_by ? (value << p_by) | (value >> (32 - p_by)) : value);
}

static int bit_lrotate(lua_State *L) {
	return rotate(L, luaL_checkint(L, 2));
}

static int bit_rrotate(lua_State *L) {
	return rotate(L, -luaL_checkint(L, 2));
}

// The field and width arguments of extract and replace.
static uint32_t check_field(lua_State *L, int p_arg, int &r_field) {
	int width = luaL_optint(L, p_arg + 1, 1);
	r_field = luaL_checkint(L, p_arg);
	luaL_argcheck(L, r_field >= 0, p_arg, "field cannot be negative");
	luaL_argcheck(L, width > 0, p_arg + 1, "width must be positive");
	if (r_field > 31 || width > 32 - r_field) {
		luaL_error(L, "trying to access non-existent bits");
	}
	return 0xFFFFFFFFu >> (32 - width);
}

static int bit_extract(lua_State *L) {
	int field;
	uint32_t mask = check_field(L, 2, field);
	return push_bits(L, (check_bits(L, 1) >> field) & mask);
}

static int bit_replace(lua_State *L) {
	int field;
	uint32_t mask = check_field(L, 3, field);
	return push_bits(L, (check_bits(L, 1) & ~(mask << field)) | ((check_bits(L, 2) & mask) << field));
}

void lua_open_bit32(lua_State *L) {
	static const luaL_Reg functions[] = { { "arshift", bit_arshift }, { "band", bit_band }, { "bnot", bit_bnot }, { "bor", bit_bor },
		{ "btest", bit_btest }, { "bxor", bit_bxor }, { "extract", bit_extract }, { "lrotate", bit_lrotate }, { "lshift", bit_lshift },
		{ "replace", bit_replace }, { "rrotate", bit_rrotate }, { "rshift", bit_rshift }, { NULL, NULL } };
	luaL_register(L, "bit32", functions);
	lua_pop(L, 1);
}
