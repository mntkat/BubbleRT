// lua_bit32.h - Lua 5.2's bit32 module for Lua 5.1. Code compiled by Haxe, such as the fizzle
// compiler, needs it.
#ifndef FZ_LUA_BIT32_H
#define FZ_LUA_BIT32_H

struct lua_State;

// Makes require("bit32") and the global bit32 work.
void lua_open_bit32(lua_State *L);

#endif
