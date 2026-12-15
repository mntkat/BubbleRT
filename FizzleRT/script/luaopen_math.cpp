// Vector2, Vector2i, Rect2, Rect2i and Color, with the method names of Sunaba's Haxe externs.
#include "lua_bind.h"

#include <string.h>

#define NUM(m_i) ((real_t)luaL_checknumber(L, m_i))
#define OPTNUM(m_i, m_d) ((real_t)luaL_optnumber(L, m_i, m_d))
#define INT(m_i) ((int32_t)luaL_checkint(L, m_i))

// Generates `static int prefix_name(lua_State *L)` that pushes m_expr; `v` is the receiver.
#define M_NUM(m_prefix, m_type, m_name, m_expr)                  \
	static int m_prefix##_##m_name(lua_State *L) {               \
		m_type *v = lua_checkbox<m_type>(L, 1);                  \
		lua_pushnumber(L, (lua_Number)(m_expr));                 \
		return 1;                                                \
	}
#define M_BOOL(m_prefix, m_type, m_name, m_expr)                 \
	static int m_prefix##_##m_name(lua_State *L) {               \
		m_type *v = lua_checkbox<m_type>(L, 1);                  \
		lua_pushboolean(L, (m_expr) ? 1 : 0);                    \
		return 1;                                                \
	}
#define M_BOX(m_prefix, m_type, m_name, m_result, m_expr)        \
	static int m_prefix##_##m_name(lua_State *L) {               \
		m_type *v = lua_checkbox<m_type>(L, 1);                  \
		lua_pushbox(L, m_result(m_expr));                        \
		return 1;                                                \
	}
#define M_STR(m_prefix, m_type, m_name, m_expr)                  \
	static int m_prefix##_##m_name(lua_State *L) {               \
		m_type *v = lua_checkbox<m_type>(L, 1);                  \
		lua_push_string(L, m_expr);                              \
		return 1;                                                \
	}

#define R(m_prefix, m_name) { #m_name, m_prefix##_##m_name }

// Vector2

static int v2_new(lua_State *L) {
	lua_pushbox(L, Vector2(OPTNUM(1, 0), OPTNUM(2, 0)));
	return 1;
}

static int v2_zero(lua_State *L) {
	lua_pushbox(L, Vector2());
	return 1;
}

static int v2_normalize(lua_State *L) {
	lua_checkbox<Vector2>(L, 1)->normalize();
	return 0;
}

#define V2 lua_checkbox<Vector2>(L, 2)
M_BOX(v2, Vector2, normalized, Vector2, v->normalized())
M_BOOL(v2, Vector2, isNormalized, v->is_normalized())
M_NUM(v2, Vector2, length, v->length())
M_NUM(v2, Vector2, lengthSquared, v->length_squared())
M_BOX(v2, Vector2, limitLength, Vector2, v->limit_length(OPTNUM(2, 1)))
M_BOX(v2, Vector2, min, Vector2, v->min(*V2))
M_BOX(v2, Vector2, max, Vector2, v->max(*V2))
M_NUM(v2, Vector2, distanceTo, v->distance_to(*V2))
M_NUM(v2, Vector2, distanceSquaredTo, v->distance_squared_to(*V2))
M_BOX(v2, Vector2, directionTo, Vector2, v->direction_to(*V2))
M_NUM(v2, Vector2, angleTo, v->angle_to(*V2))
M_NUM(v2, Vector2, angleToPoint, v->angle_to_point(*V2))
M_NUM(v2, Vector2, dot, v->dot(*V2))
M_NUM(v2, Vector2, cross, v->cross(*V2))
M_BOX(v2, Vector2, posmod, Vector2, v->posmod(NUM(2)))
M_BOX(v2, Vector2, posmodv, Vector2, v->posmodv(*V2))
M_BOX(v2, Vector2, project, Vector2, v->project(*V2))
M_BOX(v2, Vector2, lerp, Vector2, v->lerp(*V2, NUM(3)))
M_BOX(v2, Vector2, moveToward, Vector2, v->move_toward(*V2, NUM(3)))
M_BOX(v2, Vector2, slide, Vector2, v->slide(*V2))
M_BOX(v2, Vector2, bounce, Vector2, v->bounce(*V2))
M_BOX(v2, Vector2, reflect, Vector2, v->reflect(*V2))
M_BOOL(v2, Vector2, isEqualApprox, v->is_equal_approx(*V2))
M_BOOL(v2, Vector2, isZeroApprox, v->is_zero_approx())
M_BOOL(v2, Vector2, isFinite, v->is_finite())
M_NUM(v2, Vector2, angle, v->angle())
M_BOX(v2, Vector2, abs, Vector2, v->abs())
M_BOX(v2, Vector2, rotated, Vector2, v->rotated(NUM(2)))
M_BOX(v2, Vector2, orthogonal, Vector2, v->orthogonal())
M_BOX(v2, Vector2, sign, Vector2, v->sign())
M_BOX(v2, Vector2, floor, Vector2, v->floor())
M_BOX(v2, Vector2, ceil, Vector2, v->ceil())
M_BOX(v2, Vector2, round, Vector2, v->round())
M_BOX(v2, Vector2, snapped, Vector2, v->snapped(*V2))
M_BOX(v2, Vector2, clamp, Vector2, v->clamp(*V2, *lua_checkbox<Vector2>(L, 3)))
M_NUM(v2, Vector2, aspect, v->aspect())
M_STR(v2, Vector2, tostring, v->to_string())
M_BOOL(v2, Vector2, eq, *v == *V2)
M_BOOL(v2, Vector2, lt, *v < *V2)
M_BOOL(v2, Vector2, lte, *v <= *V2)
M_BOOL(v2, Vector2, gt, *v > *V2)
M_BOOL(v2, Vector2, gte, *v >= *V2)

static Vector2 v2_operand(lua_State *L, int p_index, bool *r_scalar, real_t *r_s) {
	*r_scalar = lua_type(L, p_index) == LUA_TNUMBER;
	if (*r_scalar) {
		*r_s = (real_t)lua_tonumber(L, p_index);
		return Vector2(*r_s, *r_s);
	}
	return *lua_checkbox<Vector2>(L, p_index);
}

static int v2_arith(lua_State *L, char p_op) {
	bool sa, sb;
	real_t a_s, b_s;
	Vector2 a = v2_operand(L, 1, &sa, &a_s);
	Vector2 b = v2_operand(L, 2, &sb, &b_s);
	Vector2 r;
	switch (p_op) {
		case '+': r = a + b; break;
		case '-': r = a - b; break;
		case '*': r = a * b; break;
		default: r = a / b; break;
	}
	lua_pushbox(L, r);
	return 1;
}

static int v2_add(lua_State *L) { return v2_arith(L, '+'); }
static int v2_sub(lua_State *L) { return v2_arith(L, '-'); }
static int v2_mul(lua_State *L) { return v2_arith(L, '*'); }
static int v2_div(lua_State *L) { return v2_arith(L, '/'); }

static int v2_unm(lua_State *L) {
	lua_pushbox(L, -*lua_checkbox<Vector2>(L, 1));
	return 1;
}

static int v2_index(lua_State *L) {
	Vector2 *v = lua_checkbox<Vector2>(L, 1);
	const char *k = lua_tostring(L, 2);
	if (k && strcmp(k, "x") == 0) {
		lua_pushnumber(L, v->x);
	} else if (k && strcmp(k, "y") == 0) {
		lua_pushnumber(L, v->y);
	} else {
		lua_pushnil(L);
	}
	return 1;
}

static int v2_newindex(lua_State *L) {
	Vector2 *v = lua_checkbox<Vector2>(L, 1);
	const char *k = luaL_checkstring(L, 2);
	if (strcmp(k, "x") == 0) {
		v->x = NUM(3);
	} else if (strcmp(k, "y") == 0) {
		v->y = NUM(3);
	} else {
		return luaL_error(L, "Vector2 has no field '%s'", k);
	}
	return 0;
}

static const luaL_Reg v2_statics[] = {
	{ "new", v2_new },
	{ "zero", v2_zero },
	{ NULL, NULL }
};

static const luaL_Reg v2_methods[] = {
	R(v2, normalize), R(v2, normalized), R(v2, isNormalized), R(v2, length), R(v2, lengthSquared),
	R(v2, limitLength), R(v2, min), R(v2, max), R(v2, distanceTo), R(v2, distanceSquaredTo), R(v2, directionTo),
	R(v2, angleTo), R(v2, angleToPoint), R(v2, dot), R(v2, cross), R(v2, posmod), R(v2, posmodv), R(v2, project),
	R(v2, lerp), R(v2, moveToward), R(v2, slide), R(v2, bounce), R(v2, reflect), R(v2, isEqualApprox),
	R(v2, isZeroApprox), R(v2, isFinite), R(v2, angle), R(v2, abs), R(v2, rotated), R(v2, orthogonal),
	R(v2, sign), R(v2, floor), R(v2, ceil), R(v2, round), R(v2, snapped), { "snap", v2_snapped }, R(v2, clamp),
	R(v2, aspect), R(v2, tostring), { "toString", v2_tostring }, R(v2, eq), R(v2, lt), R(v2, lte), R(v2, gt),
	R(v2, gte),
	{ NULL, NULL }
};

static const luaL_Reg v2_meta[] = {
	{ "__add", v2_add },
	{ "__sub", v2_sub },
	{ "__mul", v2_mul },
	{ "__div", v2_div },
	{ "__unm", v2_unm },
	{ "__eq", v2_eq },
	{ "__lt", v2_lt },
	{ "__le", v2_lte },
	{ "__tostring", v2_tostring },
	{ NULL, NULL }
};

void luaopen_Vector2(lua_State *L) {
	LuaClassDef def = { "Vector2", v2_methods, v2_statics, v2_meta, v2_index, v2_newindex, lua_box_gc<Vector2> };
	lua_register_class(L, def);
}

// Vector2i

static int v2i_new(lua_State *L) {
	lua_pushbox(L, Vector2i(luaL_optint(L, 1, 0), luaL_optint(L, 2, 0)));
	return 1;
}

static int v2i_zero(lua_State *L) {
	lua_pushbox(L, Vector2i());
	return 1;
}

#define V2I lua_checkbox<Vector2i>(L, 2)
M_BOX(v2i, Vector2i, abs, Vector2i, v->abs())
M_NUM(v2i, Vector2i, aspect, (double)v->x / v->y)
M_BOX(v2i, Vector2i, clamp, Vector2i, v->clamp(*V2I, *lua_checkbox<Vector2i>(L, 3)))
M_NUM(v2i, Vector2i, length, v->length())
M_NUM(v2i, Vector2i, lengthSquared, v->length_squared())
M_BOX(v2i, Vector2i, max, Vector2i, v->max(*V2I))
M_BOX(v2i, Vector2i, min, Vector2i, v->min(*V2I))
M_NUM(v2i, Vector2i, maxAxisIndex, v->x < v->y ? 1 : 0)
M_NUM(v2i, Vector2i, minAxisIndex, v->x < v->y ? 0 : 1)
M_BOX(v2i, Vector2i, sign, Vector2i, Vector2i(v->x > 0 ? 1 : (v->x < 0 ? -1 : 0), v->y > 0 ? 1 : (v->y < 0 ? -1 : 0)))
M_STR(v2i, Vector2i, tostring, v->to_string())
M_BOOL(v2i, Vector2i, eq, *v == *V2I)

static int v2i_arith(lua_State *L, char p_op) {
	Vector2i a = lua_type(L, 1) == LUA_TNUMBER ? Vector2i(INT(1), INT(1)) : *lua_checkbox<Vector2i>(L, 1);
	Vector2i b = lua_type(L, 2) == LUA_TNUMBER ? Vector2i(INT(2), INT(2)) : *lua_checkbox<Vector2i>(L, 2);
	Vector2i r;
	switch (p_op) {
		case '+': r = a + b; break;
		case '-': r = a - b; break;
		case '*': r = a * b; break;
		default:
			if (b.x == 0 || b.y == 0) {
				return luaL_error(L, "Vector2i division by zero");
			}
			r = a / b;
			break;
	}
	lua_pushbox(L, r);
	return 1;
}

static int v2i_add(lua_State *L) { return v2i_arith(L, '+'); }
static int v2i_sub(lua_State *L) { return v2i_arith(L, '-'); }
static int v2i_mul(lua_State *L) { return v2i_arith(L, '*'); }
static int v2i_div(lua_State *L) { return v2i_arith(L, '/'); }

static int v2i_index(lua_State *L) {
	Vector2i *v = lua_checkbox<Vector2i>(L, 1);
	const char *k = lua_tostring(L, 2);
	if (k && strcmp(k, "x") == 0) {
		lua_pushinteger(L, v->x);
	} else if (k && strcmp(k, "y") == 0) {
		lua_pushinteger(L, v->y);
	} else {
		lua_pushnil(L);
	}
	return 1;
}

static int v2i_newindex(lua_State *L) {
	Vector2i *v = lua_checkbox<Vector2i>(L, 1);
	const char *k = luaL_checkstring(L, 2);
	if (strcmp(k, "x") == 0) {
		v->x = INT(3);
	} else if (strcmp(k, "y") == 0) {
		v->y = INT(3);
	} else {
		return luaL_error(L, "Vector2i has no field '%s'", k);
	}
	return 0;
}

static const luaL_Reg v2i_statics[] = {
	{ "new", v2i_new },
	{ "zero", v2i_zero },
	{ NULL, NULL }
};

static const luaL_Reg v2i_methods[] = {
	R(v2i, abs), R(v2i, aspect), R(v2i, clamp), R(v2i, length), R(v2i, lengthSquared), R(v2i, max), R(v2i, min),
	R(v2i, maxAxisIndex), R(v2i, minAxisIndex), R(v2i, sign), R(v2i, tostring), { "toString", v2i_tostring },
	R(v2i, eq),
	{ NULL, NULL }
};

static const luaL_Reg v2i_meta[] = {
	{ "__add", v2i_add },
	{ "__sub", v2i_sub },
	{ "__mul", v2i_mul },
	{ "__div", v2i_div },
	{ "__eq", v2i_eq },
	{ "__tostring", v2i_tostring },
	{ NULL, NULL }
};

void luaopen_Vector2i(lua_State *L) {
	LuaClassDef def = { "Vector2i", v2i_methods, v2i_statics, v2i_meta, v2i_index, v2i_newindex,
		lua_box_gc<Vector2i> };
	lua_register_class(L, def);
}

// Rect2

static int r2_new(lua_State *L) {
	// Rect2.new(), (position, size), (x, y, w, h) or (rect2i).
	if (lua_isnoneornil(L, 1)) {
		lua_pushbox(L, Rect2());
	} else if (Rect2i *ri = lua_tobox<Rect2i>(L, 1)) {
		lua_pushbox(L, Rect2(*ri));
	} else if (lua_type(L, 1) == LUA_TNUMBER) {
		lua_pushbox(L, Rect2(NUM(1), NUM(2), NUM(3), NUM(4)));
	} else {
		lua_pushbox(L, Rect2(*lua_checkbox<Vector2>(L, 1), *lua_checkbox<Vector2>(L, 2)));
	}
	return 1;
}

#define RECT2 lua_checkbox<Rect2>(L, 2)
M_BOX(r2, Rect2, abs, Rect2, v->abs())
M_BOOL(r2, Rect2, encloses, v->encloses(*RECT2))
M_BOX(r2, Rect2, expand, Rect2, v->expand(*lua_checkbox<Vector2>(L, 2)))
M_NUM(r2, Rect2, getArea, v->get_area())
M_BOX(r2, Rect2, getCenter, Vector2, v->get_center())
M_BOX(r2, Rect2, grow, Rect2, v->grow(NUM(2)))
M_BOX(r2, Rect2, growIndividual, Rect2, v->grow_individual(NUM(2), NUM(3), NUM(4), NUM(5)))
M_BOOL(r2, Rect2, hasArea, v->has_area())
M_BOOL(r2, Rect2, hasPoint, v->has_point(*lua_checkbox<Vector2>(L, 2)))
M_BOX(r2, Rect2, intersection, Rect2, v->intersection(*RECT2))
M_BOOL(r2, Rect2, intersects, v->intersects(*RECT2, lua_toboolean(L, 3) != 0))
M_BOOL(r2, Rect2, isEqualApprox, v->is_equal_approx(*RECT2))
M_BOX(r2, Rect2, merge, Rect2, v->merge(*RECT2))
M_STR(r2, Rect2, tostring, v->to_string())
M_BOOL(r2, Rect2, eq, *v == *RECT2)

static int r2_growSide(lua_State *L) {
	Rect2 *v = lua_checkbox<Rect2>(L, 1);
	int side = luaL_checkint(L, 2); // 0 left, 1 top, 2 right, 3 bottom (Godot's Side).
	real_t amount = NUM(3);
	lua_pushbox(L, v->grow_individual(side == 0 ? amount : 0, side == 1 ? amount : 0, side == 2 ? amount : 0,
						   side == 3 ? amount : 0));
	return 1;
}

static int r2_index(lua_State *L) {
	Rect2 *r = lua_checkbox<Rect2>(L, 1);
	const char *k = lua_tostring(L, 2);
	if (!k) {
		lua_pushnil(L);
	} else if (strcmp(k, "position") == 0) {
		lua_pushbox(L, r->position);
	} else if (strcmp(k, "size") == 0) {
		lua_pushbox(L, r->size);
	} else if (strcmp(k, "end") == 0) {
		lua_pushbox(L, r->get_end());
	} else {
		lua_pushnil(L);
	}
	return 1;
}

static int r2_newindex(lua_State *L) {
	Rect2 *r = lua_checkbox<Rect2>(L, 1);
	const char *k = luaL_checkstring(L, 2);
	Vector2 v = *lua_checkbox<Vector2>(L, 3);
	if (strcmp(k, "position") == 0) {
		r->position = v;
	} else if (strcmp(k, "size") == 0) {
		r->size = v;
	} else if (strcmp(k, "end") == 0) {
		r->set_end(v);
	} else {
		return luaL_error(L, "Rect2 has no field '%s'", k);
	}
	return 0;
}

static const luaL_Reg r2_statics[] = {
	{ "new", r2_new },
	{ NULL, NULL }
};

static const luaL_Reg r2_methods[] = {
	R(r2, abs), R(r2, encloses), R(r2, expand), R(r2, getArea), R(r2, getCenter), R(r2, grow), R(r2, growIndividual),
	R(r2, growSide), R(r2, hasArea), R(r2, hasPoint), R(r2, intersection), { "intersetion", r2_intersection },
	R(r2, intersects), R(r2, isEqualApprox), R(r2, merge), R(r2, tostring), { "toString", r2_tostring }, R(r2, eq),
	{ NULL, NULL }
};

static const luaL_Reg r2_meta[] = {
	{ "__eq", r2_eq },
	{ "__tostring", r2_tostring },
	{ NULL, NULL }
};

void luaopen_Rect2(lua_State *L) {
	LuaClassDef def = { "Rect2", r2_methods, r2_statics, r2_meta, r2_index, r2_newindex, lua_box_gc<Rect2> };
	lua_register_class(L, def);
}

// Rect2i

static int r2i_new(lua_State *L) {
	if (lua_isnoneornil(L, 1)) {
		lua_pushbox(L, Rect2i());
	} else if (Rect2 *r = lua_tobox<Rect2>(L, 1)) {
		lua_pushbox(L, Rect2i(*r));
	} else if (lua_type(L, 1) == LUA_TNUMBER) {
		lua_pushbox(L, Rect2i(INT(1), INT(2), INT(3), INT(4)));
	} else {
		lua_pushbox(L, Rect2i(*lua_checkbox<Vector2i>(L, 1), *lua_checkbox<Vector2i>(L, 2)));
	}
	return 1;
}

#define RECT2I lua_checkbox<Rect2i>(L, 2)
M_BOOL(r2i, Rect2i, encloses, v->encloses(*RECT2I))
M_NUM(r2i, Rect2i, getArea, v->get_area())
M_BOX(r2i, Rect2i, getCenter, Vector2i, v->position + v->size / 2)
M_BOOL(r2i, Rect2i, hasArea, v->has_area())
M_BOOL(r2i, Rect2i, hasPoint, v->has_point(*lua_checkbox<Vector2i>(L, 2)))
M_BOX(r2i, Rect2i, intersection, Rect2i, v->intersection(*RECT2I))
M_BOOL(r2i, Rect2i, intersects, v->intersects(*RECT2I))
M_BOX(r2i, Rect2i, merge, Rect2i, v->merge(*RECT2I))
M_STR(r2i, Rect2i, tostring, v->to_string())
M_BOOL(r2i, Rect2i, eq, *v == *RECT2I)

static int r2i_index(lua_State *L) {
	Rect2i *r = lua_checkbox<Rect2i>(L, 1);
	const char *k = lua_tostring(L, 2);
	if (!k) {
		lua_pushnil(L);
	} else if (strcmp(k, "position") == 0) {
		lua_pushbox(L, r->position);
	} else if (strcmp(k, "size") == 0) {
		lua_pushbox(L, r->size);
	} else if (strcmp(k, "end") == 0) {
		lua_pushbox(L, r->get_end());
	} else {
		lua_pushnil(L);
	}
	return 1;
}

static int r2i_newindex(lua_State *L) {
	Rect2i *r = lua_checkbox<Rect2i>(L, 1);
	const char *k = luaL_checkstring(L, 2);
	Vector2i v = *lua_checkbox<Vector2i>(L, 3);
	if (strcmp(k, "position") == 0) {
		r->position = v;
	} else if (strcmp(k, "size") == 0) {
		r->size = v;
	} else if (strcmp(k, "end") == 0) {
		r->size = v - r->position;
	} else {
		return luaL_error(L, "Rect2i has no field '%s'", k);
	}
	return 0;
}

static const luaL_Reg r2i_statics[] = {
	{ "new", r2i_new },
	{ NULL, NULL }
};

static const luaL_Reg r2i_methods[] = {
	R(r2i, encloses), R(r2i, getArea), R(r2i, getCenter), R(r2i, hasArea), R(r2i, hasPoint), R(r2i, intersection),
	{ "intersetion", r2i_intersection }, R(r2i, intersects), R(r2i, merge), R(r2i, tostring),
	{ "toString", r2i_tostring }, R(r2i, eq),
	{ NULL, NULL }
};

static const luaL_Reg r2i_meta[] = {
	{ "__eq", r2i_eq },
	{ "__tostring", r2i_tostring },
	{ NULL, NULL }
};

void luaopen_Rect2i(lua_State *L) {
	LuaClassDef def = { "Rect2i", r2i_methods, r2i_statics, r2i_meta, r2i_index, r2i_newindex, lua_box_gc<Rect2i> };
	lua_register_class(L, def);
}

// Color

static int col_new(lua_State *L) {
	// Color.new(), (r, g, b), (r, g, b, a), (color, a) or ("#html").
	if (lua_isnoneornil(L, 1)) {
		lua_pushbox(L, Color());
	} else if (Color *c = lua_tobox<Color>(L, 1)) {
		Color copy = *c;
		copy.a = (float)luaL_optnumber(L, 2, c->a);
		lua_pushbox(L, copy);
	} else if (lua_type(L, 1) == LUA_TSTRING) {
		lua_pushbox(L, Color::html(lua_tostring(L, 1)));
	} else {
		lua_pushbox(L, Color(NUM(1), NUM(2), NUM(3), OPTNUM(4, 1)));
	}
	return 1;
}

static int col_hex(lua_State *L) {
	lua_pushbox(L, Color::hex((uint32_t)luaL_checknumber(L, 1)));
	return 1;
}

static int col_html(lua_State *L) {
	lua_pushbox(L, Color::html(luaL_checkstring(L, 1)));
	return 1;
}

static int col_htmlIsValid(lua_State *L) {
	lua_pushboolean(L, Color::html_is_valid(luaL_checkstring(L, 1)));
	return 1;
}

static int col_fromString(lua_State *L) {
	bool valid;
	Color c = Color::html(luaL_checkstring(L, 1), &valid);
	if (!valid) {
		Color *def = lua_tobox<Color>(L, 2);
		c = def ? *def : Color();
	}
	lua_pushbox(L, c);
	return 1;
}

static int col_fromHSV(lua_State *L) {
	float h = Math::fposmod((float)luaL_checknumber(L, 1), 1.0f) * 6.0f;
	float s = NUM(2);
	float val = NUM(3);
	float a = OPTNUM(4, 1);
	int i = (int)floorf(h);
	float f = h - i;
	float p = val * (1 - s);
	float q = val * (1 - s * f);
	float t = val * (1 - s * (1 - f));
	Color c;
	switch (i % 6) {
		case 0: c = Color(val, t, p, a); break;
		case 1: c = Color(q, val, p, a); break;
		case 2: c = Color(p, val, t, a); break;
		case 3: c = Color(p, q, val, a); break;
		case 4: c = Color(t, p, val, a); break;
		default: c = Color(val, p, q, a); break;
	}
	lua_pushbox(L, c);
	return 1;
}

#define COL lua_checkbox<Color>(L, 2)
M_BOX(col, Color, blend, Color, v->blend(*COL))
M_BOX(col, Color, clamp, Color, v->clamp())
M_BOX(col, Color, darkened, Color, v->darkened(NUM(2)))
M_BOX(col, Color, lightened, Color, v->lightened(NUM(2)))
M_BOX(col, Color, inverted, Color, v->inverted())
M_BOX(col, Color, lerp, Color, v->lerp(*COL, NUM(3)))
M_NUM(col, Color, getLuminance, v->get_luminance())
M_BOOL(col, Color, isEqualApprox, v->is_equal_approx(*COL))
M_NUM(col, Color, toRgba32, v->to_rgba32())
M_NUM(col, Color, toArgb32, v->to_argb32())
M_STR(col, Color, toHtml, v->to_html(lua_isnoneornil(L, 2) ? true : lua_toboolean(L, 2) != 0))
M_STR(col, Color, tostring, v->to_string())
M_BOOL(col, Color, eq, *v == *COL)

static int col_arith(lua_State *L, char p_op) {
	Color a = lua_type(L, 1) == LUA_TNUMBER ? Color(NUM(1), NUM(1), NUM(1), NUM(1)) : *lua_checkbox<Color>(L, 1);
	Color b = lua_type(L, 2) == LUA_TNUMBER ? Color(NUM(2), NUM(2), NUM(2), NUM(2)) : *lua_checkbox<Color>(L, 2);
	Color r;
	switch (p_op) {
		case '+': r = a + b; break;
		case '-': r = a - b; break;
		default: r = a * b; break;
	}
	lua_pushbox(L, r);
	return 1;
}

static int col_add(lua_State *L) { return col_arith(L, '+'); }
static int col_sub(lua_State *L) { return col_arith(L, '-'); }
static int col_mul(lua_State *L) { return col_arith(L, '*'); }

static int col_index(lua_State *L) {
	Color *c = lua_checkbox<Color>(L, 1);
	const char *k = lua_tostring(L, 2);
	if (!k || k[0] == 0 || k[1] != 0) {
		lua_pushnil(L);
		return 1;
	}
	switch (k[0]) {
		case 'r': lua_pushnumber(L, c->r); break;
		case 'g': lua_pushnumber(L, c->g); break;
		case 'b': lua_pushnumber(L, c->b); break;
		case 'a': lua_pushnumber(L, c->a); break;
		default: lua_pushnil(L); break;
	}
	return 1;
}

static int col_newindex(lua_State *L) {
	Color *c = lua_checkbox<Color>(L, 1);
	const char *k = luaL_checkstring(L, 2);
	float v = NUM(3);
	if (strcmp(k, "r") == 0) {
		c->r = v;
	} else if (strcmp(k, "g") == 0) {
		c->g = v;
	} else if (strcmp(k, "b") == 0) {
		c->b = v;
	} else if (strcmp(k, "a") == 0) {
		c->a = v;
	} else {
		return luaL_error(L, "Color has no field '%s'", k);
	}
	return 0;
}

static const luaL_Reg col_statics[] = {
	{ "new", col_new },
	{ "hex", col_hex },
	{ "html", col_html },
	{ "htmlIsValid", col_htmlIsValid },
	{ "fromString", col_fromString },
	{ "fromHSV", col_fromHSV },
	{ NULL, NULL }
};

static const luaL_Reg col_methods[] = {
	R(col, blend), R(col, clamp), R(col, darkened), R(col, lightened), R(col, inverted), R(col, lerp),
	R(col, getLuminance), R(col, isEqualApprox), R(col, toRgba32), R(col, toArgb32), R(col, toHtml),
	R(col, tostring), { "toString", col_tostring }, R(col, eq),
	{ NULL, NULL }
};

static const luaL_Reg col_meta[] = {
	{ "__add", col_add },
	{ "__sub", col_sub },
	{ "__mul", col_mul },
	{ "__eq", col_eq },
	{ "__tostring", col_tostring },
	{ NULL, NULL }
};

void luaopen_Color(lua_State *L) {
	LuaClassDef def = { "Color", col_methods, col_statics, col_meta, col_index, col_newindex, lua_box_gc<Color> };
	lua_register_class(L, def);
}
