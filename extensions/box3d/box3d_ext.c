/* box3d_ext.c - the Box3D native extension: rigid bodies, sensors, ray casts and a character mover, by
 * Box3D (BubbleRT/box3d-lite).
 *
 * It registers the static class Box3D. Worlds, bodies and shapes are integers, which stay valid until
 * the thing is destroyed and are never used again; 0 is none. A transform is an array of 12 numbers:
 * the X, Y and Z axes, then the position. Methods that fail return false, 0 or nil, and get_error
 * tells why.
 *
 * Visual C++ 2008 compiles this as C++, as it does Box3D, and other compilers as C.
 */
#include "bubblert_extension.h"
#include "box3d/box3d.h"
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FZInterfaceClassdbRegisterClass register_class;
static FZInterfaceClassdbRegisterMethod register_method;
static FZInterfaceClassdbRegisterConstant register_constant;
static FZInterfaceVariantAsBool as_bool;
static FZInterfaceVariantAsInt as_int;
static FZInterfaceVariantAsFloat as_float;
static FZInterfaceVariantSetInt set_int;
static FZInterfaceVariantSetFloat set_float;
static FZInterfaceVariantSetBool set_bool;
static FZInterfaceVariantSetString set_string;
static FZInterfaceVariantSetArray set_array;
static FZInterfaceVariantNew new_variant;
static FZInterfaceVariantDestroy destroy_variant;
static FZInterfaceArraySize array_size;
static FZInterfaceArrayGet array_get;
static FZInterfaceArrayAppend array_append;
static FZInterfacePrintError print_error;
static FZInterfacePrintWarning print_warning;

/* For what goes in and out of arrays. */
static FZVariantPtr scratch;
static char last_error[256];

static int fail(const char *message) {
	strncpy(last_error, message, sizeof(last_error) - 1);
	return 0;
}

/* What Box3D has to say. It only checks itself in a debug build. */
static void on_log(const char *message) {
	print_warning(message, "Box3D", NULL, 0);
}

static int on_assert(const char *condition, const char *file, int line) {
	print_error(condition, "Box3D", file, line);
	return 0; /* Goes on, as the message would be lost if it stopped here. */
}

/* ------------------------------------------------------------------ methods */

/* An argument, read before the processor is set for Box3D: see b3SetFloatPrecision. */
typedef struct {
	FZInt i;
	float f;
	int b;
	FZConstVariantPtr v;
} Arg;

typedef struct {
	const char *name;
	void (*call)(const Arg *args, FZVariantPtr result);
	char returns; /* n nothing, b bool, i int, a array, s string */
	const char *types; /* b, i, f, a */
} MethodSpec;

#define METHOD(name) static void name(const Arg *args, FZVariantPtr result)

static int is_finite(double v) {
	return v > -1e9 && v < 1e9; /* false for NaN */
}

static void call_method(void *userdata, FZClassInstancePtr instance, const FZConstVariantPtr *args, FZInt argc,
		FZVariantPtr result, FZCallError *error) {
	const MethodSpec *spec = (const MethodSpec *)userdata;
	Arg a[16];
	uint32_t precision;
	int i;
	(void)instance;
	(void)error;
	memset(a, 0, sizeof(a));
	for (i = 0; i < (int)argc && i < 16; ++i) {
		a[i].v = args[i];
		switch (spec->types[i]) {
			case 'i': a[i].i = as_int(args[i]); break;
			case 'b': a[i].b = as_bool(args[i]); break;
			case 'f': {
				double v = as_float(args[i]);
				if (!is_finite(v)) {
					fail("a number is infinite, not a number or too large");
					if (spec->returns == 'b') set_bool(result, 0);
					else if (spec->returns == 'i') set_int(result, 0);
					return;
				}
				a[i].f = (float)v;
				break;
			}
		}
	}
	precision = b3SetFloatPrecision();
	spec->call(a, result);
	b3RestoreFloatPrecision(precision);
}

/* Reads `count` numbers, or fails. */
static int read_floats(FZConstVariantPtr array, float *out, int count) {
	int i;
	if (array_size(array) != count) return fail("an array has the wrong number of numbers");
	for (i = 0; i < count; ++i) {
		double v;
		array_get(array, i, scratch);
		v = as_float(scratch);
		if (!is_finite(v)) return fail("a number is infinite, not a number or too large");
		out[i] = (float)v;
	}
	return 1;
}

static void push_int(FZVariantPtr array, FZInt value) {
	set_int(scratch, value);
	array_append(array, scratch);
}

static void push_float(FZVariantPtr array, float value) {
	set_float(scratch, value);
	array_append(array, scratch);
}

static b3Vec3 vec3(float x, float y, float z) {
	b3Vec3 v;
	v.x = x;
	v.y = y;
	v.z = z;
	return v;
}

static void push_vec3(FZVariantPtr array, b3Vec3 v) {
	push_float(array, v.x);
	push_float(array, v.y);
	push_float(array, v.z);
}

static b3Pos to_pos(b3Vec3 v) {
	return b3OffsetPos(b3Pos_zero, v);
}

static b3Vec3 from_pos(b3Pos p) {
	return b3SubPos(p, b3Pos_zero);
}

static void push_transform(FZVariantPtr array, b3WorldTransform t) {
	b3Matrix3 m = b3MakeMatrixFromQuat(t.q);
	push_vec3(array, m.cx);
	push_vec3(array, m.cy);
	push_vec3(array, m.cz);
	push_vec3(array, from_pos(t.p));
}

/* A rotation and position from 12 numbers. What scale and shear the axes have is left out. */
static int read_transform(FZConstVariantPtr array, b3Quat *q, b3Vec3 *p) {
	float n[12];
	b3Matrix3 m;
	if (!read_floats(array, n, 12)) return 0;
	m.cx = b3Normalize(vec3(n[0], n[1], n[2]));
	m.cz = b3Normalize(b3Cross(m.cx, vec3(n[3], n[4], n[5])));
	m.cy = b3Cross(m.cz, m.cx);
	if (b3LengthSquared(m.cx) < 0.5f || b3LengthSquared(m.cz) < 0.5f) return fail("a transform has a scale of zero");
	*q = b3NormalizeQuat(b3MakeQuatFromMatrix(&m));
	*p = vec3(n[9], n[10], n[11]);
	return 1;
}

/* ------------------------------------------------------------------ handles */

/* All 53 bits that a double keeps, which is what Lua's numbers are. */
static FZInt pack(int index1, unsigned world, unsigned generation) {
	return ((FZInt)index1 << 23) | ((FZInt)(world & 127) << 16) | (FZInt)(generation & 0xffff);
}

static FZInt body_handle(b3BodyId id) { return pack(id.index1, id.world0, id.generation); }
static FZInt shape_handle(b3ShapeId id) { return pack(id.index1, id.world0, id.generation); }

static int get_world(const Arg *arg, b3WorldId *id) {
	id->index1 = (uint16_t)(arg->i >> 16);
	id->generation = (uint16_t)(arg->i & 0xffff);
	if (arg->i > 0 && b3World_IsValid(*id)) return 1;
	return fail("there is no such world");
}

static int get_body(const Arg *arg, b3BodyId *id) {
	id->index1 = (int32_t)(arg->i >> 23);
	id->world0 = (uint16_t)((arg->i >> 16) & 127);
	id->generation = (uint16_t)(arg->i & 0xffff);
	if (arg->i > 0 && b3Body_IsValid(*id)) return 1;
	return fail("there is no such body");
}

static int get_shape(const Arg *arg, b3ShapeId *id) {
	id->index1 = (int32_t)(arg->i >> 23);
	id->world0 = (uint16_t)((arg->i >> 16) & 127);
	id->generation = (uint16_t)(arg->i & 0xffff);
	if (arg->i > 0 && b3Shape_IsValid(*id)) return 1;
	return fail("there is no such shape");
}

/* ------------------------------------------------------------------ collision layers */

/* As in Godot, two bodies collide when either looks for a layer that the other is on, while Box3D wants
 * both to. So a filter has the layers and the mask side by side, and the other way around in its mask.
 * That leaves 31 layers, and a bit each for what looks for bodies and for sensors. */
#define LAYERS 0x7fffffffu
#define FINDS_BODIES ((uint64_t)1 << 31)
#define FINDS_SENSORS ((uint64_t)1 << 63)

static b3Filter make_filter(FZInt layer, FZInt mask, int sensor) {
	b3Filter f = b3DefaultFilter();
	uint64_t l = (uint64_t)(layer & LAYERS), m = (uint64_t)(mask & LAYERS);
	if (sensor) {
		f.categoryBits = l | FINDS_BODIES;
		f.maskBits = m | FINDS_SENSORS;
	} else {
		f.categoryBits = l | (m << 32);
		f.maskBits = m | (l << 32) | FINDS_BODIES;
	}
	return f;
}

static b3QueryFilter make_query(FZInt mask, int bodies, int sensors) {
	b3QueryFilter f = b3DefaultQueryFilter();
	f.categoryBits = (bodies ? FINDS_BODIES : 0) | (sensors ? FINDS_SENSORS : 0);
	f.maskBits = (uint64_t)(mask & LAYERS);
	return f;
}

/* ------------------------------------------------------------------ materials */

#define SHAPE_SENSOR 1
#define SHAPE_ROUGH 2
#define SHAPE_ABSORBENT 4

/* As Godot mixes them: the least friction, or the most if either is rough, and the bounces added, or
 * taken away if absorbent. */
static float mix_friction(float a, uint64_t kind_a, float b, uint64_t kind_b) {
	if ((kind_a | kind_b) & SHAPE_ROUGH) return a > b ? a : b;
	return a < b ? a : b;
}

static float mix_bounce(float a, uint64_t kind_a, float b, uint64_t kind_b) {
	float bounce = (kind_a & SHAPE_ABSORBENT ? -a : a) + (kind_b & SHAPE_ABSORBENT ? -b : b);
	return bounce < 0 ? 0 : bounce > 1 ? 1 : bounce;
}

static void set_material(b3SurfaceMaterial *m, float friction, float bounce, FZInt flags) {
	m->friction = friction < 0 ? 0 : friction;
	m->restitution = bounce < 0 ? 0 : bounce;
	m->userMaterialId = (uint64_t)(flags & (SHAPE_ROUGH | SHAPE_ABSORBENT));
}

/* ------------------------------------------------------------------ meshes */

/* A mesh shape does not keep a copy of its triangles, so they are kept here until it is gone. */
typedef struct MeshNode {
	struct MeshNode *next;
	b3ShapeId shape;
	b3MeshData *mesh;
} MeshNode;
static MeshNode *meshes;

static void sweep_meshes(void) {
	MeshNode **at = &meshes;
	while (*at) {
		MeshNode *node = *at;
		if (b3Shape_IsValid(node->shape)) {
			at = &node->next;
			continue;
		}
		*at = node->next;
		b3DestroyMesh(node->mesh);
		free(node);
	}
}

/* ------------------------------------------------------------------ worlds */

METHOD(create_world) {
	b3WorldDef def = b3DefaultWorldDef();
	b3WorldId id;
	(void)args;
	def.workerCount = 1;
	def.frictionCallback = mix_friction;
	def.restitutionCallback = mix_bounce;
	id = b3CreateWorld(&def);
	if (!b3World_IsValid(id)) fail("there are too many worlds");
	set_int(result, b3World_IsValid(id) ? ((FZInt)id.index1 << 16) | id.generation : 0);
}

METHOD(destroy_world) {
	b3WorldId w;
	int ok = get_world(&args[0], &w);
	if (ok) {
		b3DestroyWorld(w);
		sweep_meshes();
	}
	set_bool(result, ok);
}

METHOD(set_gravity) {
	b3WorldId w;
	int ok = get_world(&args[0], &w);
	if (ok) b3World_SetGravity(w, vec3(args[1].f, args[2].f, args[3].f));
	set_bool(result, ok);
}

static int is_monitored(b3ShapeId shape) {
	return b3Body_GetUserData(b3Shape_GetBody(shape)) != NULL;
}

/* Returns five arrays: the dynamic bodies that moved (each its handle, whether it fell asleep and its
 * transform); the contacts that began (body, shape, body, shape) and ended (shape, shape) of monitored
 * bodies; and what came into sensors (sensor's body and shape, body, shape) and left them (shape, shape).
 * What ended may be about a shape that is gone. */
METHOD(step) {
	b3WorldId w;
	b3BodyEvents moved;
	b3ContactEvents contacts;
	b3SensorEvents sensors;
	FZVariantPtr list[5];
	int i;
	if (!get_world(&args[0], &w)) return;
	if (args[1].f <= 0) {
		fail("the time step must be more than zero");
		return;
	}
	b3World_Step(w, args[1].f, args[2].i < 1 ? 1 : args[2].i > 64 ? 64 : (int)args[2].i);
	for (i = 0; i < 5; ++i) set_array(list[i] = new_variant());
	moved = b3World_GetBodyEvents(w);
	for (i = 0; i < moved.moveCount; ++i) {
		const b3BodyMoveEvent *e = &moved.moveEvents[i];
		if (!b3Body_IsValid(e->bodyId) || b3Body_GetType(e->bodyId) != b3_dynamicBody) continue;
		push_int(list[0], body_handle(e->bodyId));
		push_int(list[0], e->fellAsleep);
		push_transform(list[0], e->transform);
	}
	contacts = b3World_GetContactEvents(w);
	for (i = 0; i < contacts.beginCount; ++i) {
		const b3ContactBeginTouchEvent *e = &contacts.beginEvents[i];
		if (!b3Shape_IsValid(e->shapeIdA) || !b3Shape_IsValid(e->shapeIdB)) continue;
		if (!is_monitored(e->shapeIdA) && !is_monitored(e->shapeIdB)) continue;
		push_int(list[1], body_handle(b3Shape_GetBody(e->shapeIdA)));
		push_int(list[1], shape_handle(e->shapeIdA));
		push_int(list[1], body_handle(b3Shape_GetBody(e->shapeIdB)));
		push_int(list[1], shape_handle(e->shapeIdB));
	}
	for (i = 0; i < contacts.endCount; ++i) {
		const b3ContactEndTouchEvent *e = &contacts.endEvents[i];
		if (b3Shape_IsValid(e->shapeIdA) && b3Shape_IsValid(e->shapeIdB) && !is_monitored(e->shapeIdA)
				&& !is_monitored(e->shapeIdB)) continue;
		push_int(list[2], shape_handle(e->shapeIdA));
		push_int(list[2], shape_handle(e->shapeIdB));
	}
	sensors = b3World_GetSensorEvents(w);
	for (i = 0; i < sensors.beginCount; ++i) {
		const b3SensorBeginTouchEvent *e = &sensors.beginEvents[i];
		if (!b3Shape_IsValid(e->sensorShapeId) || !b3Shape_IsValid(e->visitorShapeId)) continue;
		push_int(list[3], body_handle(b3Shape_GetBody(e->sensorShapeId)));
		push_int(list[3], shape_handle(e->sensorShapeId));
		push_int(list[3], body_handle(b3Shape_GetBody(e->visitorShapeId)));
		push_int(list[3], shape_handle(e->visitorShapeId));
	}
	for (i = 0; i < sensors.endCount; ++i) {
		push_int(list[4], shape_handle(sensors.endEvents[i].sensorShapeId));
		push_int(list[4], shape_handle(sensors.endEvents[i].visitorShapeId));
	}
	set_array(result);
	for (i = 0; i < 5; ++i) {
		array_append(result, list[i]);
		destroy_variant(list[i]);
	}
}

/* ------------------------------------------------------------------ bodies */

/* world, type (0 static, 1 kinematic, 2 dynamic), transform */
METHOD(create_body) {
	b3WorldId w;
	b3BodyDef def = b3DefaultBodyDef();
	b3Vec3 p;
	set_int(result, 0);
	if (!get_world(&args[0], &w) || !read_transform(args[2].v, &def.rotation, &p)) return;
	if (args[1].i < 0 || args[1].i > 2) {
		fail("there is no such type of body");
		return;
	}
	def.type = (b3BodyType)args[1].i;
	def.position = to_pos(p);
	set_int(result, body_handle(b3CreateBody(w, &def)));
}

METHOD(destroy_body) {
	b3BodyId b;
	int ok = get_body(&args[0], &b);
	if (ok) {
		b3DestroyBody(b);
		sweep_meshes();
	}
	set_bool(result, ok);
}

METHOD(set_body_type) {
	b3BodyId b;
	int ok = get_body(&args[0], &b) && ((args[1].i >= 0 && args[1].i <= 2) || fail("there is no such type of body"));
	if (ok && b3Body_GetType(b) != (b3BodyType)args[1].i) b3Body_SetType(b, (b3BodyType)args[1].i);
	set_bool(result, ok);
}

/* Puts it there at once. */
METHOD(set_body_transform) {
	b3BodyId b;
	b3Quat q;
	b3Vec3 p;
	int ok = get_body(&args[0], &b) && read_transform(args[1].v, &q, &p);
	if (ok) b3Body_SetTransform(b, to_pos(p), q);
	set_bool(result, ok);
}

/* Gives a kinematic body the velocity that takes it there in one step, so that it pushes what is in the way. */
METHOD(move_body) {
	b3BodyId b;
	b3WorldTransform t;
	b3Vec3 p;
	int ok = get_body(&args[0], &b) && read_transform(args[1].v, &t.q, &p);
	if (ok) {
		t.p = to_pos(p);
		b3Body_SetTargetTransform(b, t, args[2].f, true);
	}
	set_bool(result, ok);
}

METHOD(get_body_transform) {
	b3BodyId b;
	if (!get_body(&args[0], &b)) return;
	set_array(result);
	push_transform(result, b3Body_GetTransform(b));
}

METHOD(set_velocity) {
	b3BodyId b;
	int ok = get_body(&args[0], &b);
	if (ok) {
		b3Body_SetLinearVelocity(b, vec3(args[1].f, args[2].f, args[3].f));
		b3Body_SetAngularVelocity(b, vec3(args[4].f, args[5].f, args[6].f));
	}
	set_bool(result, ok);
}

METHOD(get_velocity) {
	b3BodyId b;
	if (!get_body(&args[0], &b)) return;
	set_array(result);
	push_vec3(result, b3Body_GetLinearVelocity(b));
	push_vec3(result, b3Body_GetAngularVelocity(b));
}

/* body, what, x, y, z, and the point for those that have one */
enum { APPLY_FORCE, APPLY_FORCE_AT, APPLY_TORQUE, APPLY_IMPULSE, APPLY_IMPULSE_AT, APPLY_TORQUE_IMPULSE };

METHOD(apply) {
	b3BodyId b;
	int ok = get_body(&args[0], &b);
	if (ok) {
		b3Vec3 v = vec3(args[2].f, args[3].f, args[4].f);
		b3Pos at = to_pos(vec3(args[5].f, args[6].f, args[7].f));
		switch (args[1].i) {
			case APPLY_FORCE: b3Body_ApplyForceToCenter(b, v, true); break;
			case APPLY_FORCE_AT: b3Body_ApplyForce(b, v, at, true); break;
			case APPLY_TORQUE: b3Body_ApplyTorque(b, v, true); break;
			case APPLY_IMPULSE: b3Body_ApplyLinearImpulseToCenter(b, v, true); break;
			case APPLY_IMPULSE_AT: b3Body_ApplyLinearImpulse(b, v, at, true); break;
			case APPLY_TORQUE_IMPULSE: b3Body_ApplyAngularImpulse(b, v, true); break;
			default: ok = fail("there is nothing like that to apply");
		}
	}
	set_bool(result, ok);
}

/* body, gravity scale, linear and angular damping, whether it can sleep, is a bullet and never turns */
METHOD(configure_body) {
	b3BodyId b;
	int ok = get_body(&args[0], &b);
	if (ok) {
		b3Body_SetGravityScale(b, args[1].f);
		b3Body_SetLinearDamping(b, args[2].f < 0 ? 0 : args[2].f);
		b3Body_SetAngularDamping(b, args[3].f < 0 ? 0 : args[3].f);
		b3Body_EnableSleep(b, args[4].b != 0);
		b3Body_SetBullet(b, args[5].b != 0);
		b3Body_SetFixedRotation(b, args[6].b != 0);
	}
	set_bool(result, ok);
}

/* Spreads a mass over the shapes that the body has now. */
METHOD(set_mass) {
	b3BodyId b;
	int ok = get_body(&args[0], &b) && (args[1].f > 0 || fail("the mass must be more than zero"));
	if (ok) {
		b3MassData m;
		b3Body_ApplyMassFromShapes(b);
		m = b3Body_GetMassData(b);
		if (m.mass > 0) {
			float by = args[1].f / m.mass;
			m.inertia = b3MulSM(by, m.inertia);
		} else {
			/* No shape: as a ball of radius 1. */
			m.center = b3Vec3_zero;
			m.inertia = b3MulSM(0.4f * args[1].f, b3Mat3_identity);
		}
		m.mass = args[1].f;
		b3Body_SetMassData(b, m);
	}
	set_bool(result, ok);
}

METHOD(set_awake) {
	b3BodyId b;
	int ok = get_body(&args[0], &b);
	if (ok) b3Body_SetAwake(b, args[1].b != 0);
	set_bool(result, ok);
}

METHOD(is_awake) {
	b3BodyId b;
	set_bool(result, get_body(&args[0], &b) && b3Body_IsAwake(b));
}

/* Whether step tells of its contacts. */
METHOD(set_monitored) {
	b3BodyId b;
	int ok = get_body(&args[0], &b);
	if (ok) b3Body_SetUserData(b, args[1].b ? (void *)&meshes : NULL);
	set_bool(result, ok);
}

static void push_once(FZVariantPtr array, FZInt value) {
	FZInt i, n = array_size(array);
	for (i = 0; i < n; ++i) {
		array_get(array, i, scratch);
		if (as_int(scratch) == value) return;
	}
	push_int(array, value);
}

/* The bodies that touch it. */
METHOD(get_contacts) {
	b3BodyId b;
	b3ContactData *data;
	int i, count;
	if (!get_body(&args[0], &b)) return;
	set_array(result);
	count = b3Body_GetContactCapacity(b);
	if (count <= 0) return;
	data = (b3ContactData *)malloc(sizeof(b3ContactData) * count);
	if (!data) return;
	count = b3Body_GetContactData(b, data, count);
	for (i = 0; i < count; ++i) {
		FZInt one = body_handle(b3Shape_GetBody(data[i].shapeIdA));
		if (one == args[0].i) one = body_handle(b3Shape_GetBody(data[i].shapeIdB));
		push_once(result, one);
	}
	free(data);
}

/* ------------------------------------------------------------------ shapes */

enum { KIND_BOX, KIND_SPHERE, KIND_CAPSULE, KIND_CYLINDER, KIND_CONVEX, KIND_CONCAVE };
#define MAX_CONVEX_POINTS 128
#define CYLINDER_SIDES 24

/* Reads any number of points. */
static b3Vec3 *read_points(FZConstVariantPtr array, int *count) {
	FZInt n = array_size(array);
	b3Vec3 *points;
	int i;
	if (n < 9 || n % 3 || n > 3 * 1000000) {
		fail("there are too few or too many points");
		return NULL;
	}
	*count = (int)(n / 3);
	points = (b3Vec3 *)malloc(sizeof(float) * (size_t)n);
	if (!points || !read_floats(array, (float *)points, (int)n)) {
		free(points);
		return NULL;
	}
	for (i = 0; i < *count; ++i) {
		if (!b3IsValidVec3(points[i])) {
			fail("a point is not valid");
			free(points);
			return NULL;
		}
	}
	return points;
}

static b3ShapeId add_convex(b3BodyId b, const b3ShapeDef *def, FZConstVariantPtr array, b3Transform t) {
	b3ShapeId id = b3_nullShapeId;
	int count;
	b3Vec3 *points = read_points(array, &count);
	b3HullData *hull;
	if (!points) return id;
	hull = count < 4 ? NULL : b3CreateHull(points, count, MAX_CONVEX_POINTS);
	free(points);
	if (!hull) {
		fail("the points of a convex shape must have a volume");
		return id;
	}
	id = b3CreateTransformedHullShape(b, def, hull, t, vec3(1, 1, 1));
	b3DestroyHull(hull);
	return id;
}

static b3ShapeId add_concave(b3BodyId b, const b3ShapeDef *def, FZConstVariantPtr array, b3Transform t) {
	b3ShapeId id = b3_nullShapeId;
	int count, i;
	b3Vec3 *points = read_points(array, &count);
	int32_t *indices = NULL;
	b3MeshDef mesh_def;
	b3MeshData *mesh = NULL;
	MeshNode *node = NULL;
	if (!points) return id;
	if (count % 3) fail("a concave shape needs three points for each triangle");
	else if ((indices = (int32_t *)malloc(sizeof(int32_t) * count)) != NULL && (node = (MeshNode *)malloc(sizeof(MeshNode))) != NULL) {
		for (i = 0; i < count; ++i) {
			points[i] = b3TransformPoint(t, points[i]);
			indices[i] = i;
		}
		memset(&mesh_def, 0, sizeof(mesh_def));
		mesh_def.vertices = points;
		mesh_def.indices = indices;
		mesh_def.vertexCount = count;
		mesh_def.triangleCount = count / 3;
		mesh_def.weldVertices = true;
		mesh_def.weldTolerance = 0.001f;
		mesh_def.identifyEdges = true;
		mesh = b3CreateMesh(&mesh_def, NULL, 0);
		if (!mesh) fail("the triangles of a concave shape are not valid");
	}
	if (mesh) {
		id = b3CreateMeshShape(b, def, mesh, vec3(1, 1, 1));
		if (b3Shape_IsValid(id)) {
			node->shape = id;
			node->mesh = mesh;
			node->next = meshes;
			meshes = node;
			node = NULL;
		} else {
			b3DestroyMesh(mesh);
		}
	}
	free(node);
	free(indices);
	free(points);
	return id;
}

/* body, kind, size, transform on the body, layer, mask, friction, bounce, flags. The size is half of the
 * box's; the sphere's radius; half of the distance between the capsule's centers, and its radius; the
 * cylinder's height and radius; or the points of the convex shape, or of the concave one's triangles,
 * which run counterclockwise. Follow the last one with set_mass. */
METHOD(add_shape) {
	b3BodyId b;
	b3ShapeId id = b3_nullShapeId;
	b3ShapeDef def = b3DefaultShapeDef();
	b3Transform t;
	float size[3];
	int kind = (int)args[1].i, i;
	static const int sizes[] = {3, 1, 2, 2};
	set_int(result, 0);
	if (!get_body(&args[0], &b) || !read_transform(args[3].v, &t.q, &t.p)) return;
	if (kind < KIND_BOX || kind > KIND_CONCAVE) {
		fail("there is no such kind of shape");
		return;
	}
	def.density = 1;
	/* Dynamic bodies wait for set_mass. */
	def.updateBodyMass = b3Body_GetType(b) != b3_dynamicBody;
	def.isSensor = (args[8].i & SHAPE_SENSOR) != 0;
	def.enableSensorEvents = true;
	def.enableContactEvents = !def.isSensor;
	def.filter = make_filter(args[4].i, args[5].i, def.isSensor);
	set_material(&def.baseMaterial, args[6].f, args[7].f, args[8].i);
	if (kind < KIND_CONVEX) {
		if (!read_floats(args[2].v, size, sizes[kind])) return;
		for (i = 0; i < sizes[kind]; ++i) {
			/* A capsule may be a sphere. */
			if (size[i] < 0 || (size[i] == 0 && !(kind == KIND_CAPSULE && i == 0))) {
				fail("the size of a shape must be more than zero");
				return;
			}
		}
	}
	if (kind == KIND_BOX) {
		b3BoxHull box = b3MakeTransformedBoxHull(size[0], size[1], size[2], t);
		id = b3CreateHullShape(b, &def, &box.base);
	} else if (kind == KIND_SPHERE || (kind == KIND_CAPSULE && size[0] < 0.005f)) {
		b3Sphere sphere;
		sphere.center = t.p;
		sphere.radius = size[kind == KIND_CAPSULE];
		id = b3CreateSphereShape(b, &def, &sphere);
	} else if (kind == KIND_CAPSULE) {
		b3Capsule capsule;
		capsule.center1 = b3TransformPoint(t, vec3(0, -size[0], 0));
		capsule.center2 = b3TransformPoint(t, vec3(0, size[0], 0));
		capsule.radius = size[1];
		id = b3CreateCapsuleShape(b, &def, &capsule);
	} else if (kind == KIND_CYLINDER) {
		b3HullData *hull = b3CreateCylinder(size[0], size[1], -size[0] / 2, CYLINDER_SIDES);
		if (!hull) {
			fail("the cylinder is too small or too flat");
			return;
		}
		id = b3CreateTransformedHullShape(b, &def, hull, t, vec3(1, 1, 1));
		b3DestroyHull(hull);
	} else if (kind == KIND_CONVEX) {
		id = add_convex(b, &def, args[2].v, t);
	} else {
		id = add_concave(b, &def, args[2].v, t);
	}
	if (b3Shape_IsValid(id)) set_int(result, shape_handle(id));
}

METHOD(remove_shape) {
	b3ShapeId s;
	int ok = get_shape(&args[0], &s);
	if (ok) {
		b3DestroyShape(s, b3Body_GetType(b3Shape_GetBody(s)) != b3_dynamicBody);
		sweep_meshes();
	}
	set_bool(result, ok);
}

METHOD(set_shape_filter) {
	b3ShapeId s;
	int ok = get_shape(&args[0], &s);
	if (ok) b3Shape_SetFilter(s, make_filter(args[1].i, args[2].i, b3Shape_IsSensor(s)), true);
	set_bool(result, ok);
}

/* shape, friction, bounce, flags, and the velocity of its surface, for a conveyor belt */
METHOD(set_shape_material) {
	b3ShapeId s;
	int ok = get_shape(&args[0], &s);
	if (ok) {
		b3SurfaceMaterial m = b3Shape_GetSurfaceMaterial(s);
		set_material(&m, args[1].f, args[2].f, args[3].i);
		m.tangentVelocity = vec3(args[4].f, args[5].f, args[6].f);
		b3Shape_SetSurfaceMaterial(s, m);
	}
	set_bool(result, ok);
}

/* ------------------------------------------------------------------ queries */

typedef struct {
	b3BodyId exclude;
	b3ShapeId shape;
	b3Pos point;
	b3Vec3 normal;
	float fraction;
	int hit;
} RayContext;

static float ray_hit(b3ShapeId shape, b3Pos point, b3Vec3 normal, float fraction, uint64_t material, int triangle,
		int child, void *context) {
	RayContext *ray = (RayContext *)context;
	(void)material;
	(void)triangle;
	(void)child;
	if (B3_ID_EQUALS(b3Shape_GetBody(shape), ray->exclude)) return -1;
	ray->shape = shape;
	ray->point = point;
	ray->normal = normal;
	ray->fraction = fraction;
	ray->hit = 1;
	return fraction;
}

/* world, from, to, mask, whether to hit bodies and sensors, a body to miss or 0. Returns the first body,
 * its shape, the point and the surface's normal there, or nil. */
METHOD(cast_ray) {
	b3WorldId w;
	RayContext ray;
	float a[3], b[3];
	memset(&ray, 0, sizeof(ray));
	if (!get_world(&args[0], &w) || !read_floats(args[1].v, a, 3) || !read_floats(args[2].v, b, 3)) return;
	if (args[6].i) get_body(&args[6], &ray.exclude);
	b3World_CastRay(w, to_pos(vec3(a[0], a[1], a[2])), vec3(b[0] - a[0], b[1] - a[1], b[2] - a[2]),
			make_query(args[3].i, args[4].b, args[5].b), ray_hit, &ray);
	if (!ray.hit) return;
	set_array(result);
	push_int(result, body_handle(b3Shape_GetBody(ray.shape)));
	push_int(result, shape_handle(ray.shape));
	push_vec3(result, from_pos(ray.point));
	push_vec3(result, ray.normal);
}

static bool overlap_hit(b3ShapeId shape, void *context) {
	push_once((FZVariantPtr)context, body_handle(b3Shape_GetBody(shape)));
	return true;
}

/* world, kind (box, sphere or capsule), size as add_shape's, transform, mask. Returns the bodies there. */
METHOD(overlap) {
	b3WorldId w;
	b3Quat q;
	b3Vec3 p, points[8];
	b3ShapeProxy proxy;
	float size[3];
	int i;
	if (!get_world(&args[0], &w) || !read_transform(args[3].v, &q, &p)) return;
	if (args[1].i < KIND_BOX || args[1].i > KIND_CAPSULE) {
		fail("only a box, sphere or capsule can look for bodies");
		return;
	}
	if (!read_floats(args[2].v, size, args[1].i == KIND_BOX ? 3 : args[1].i == KIND_SPHERE ? 1 : 2)) return;
	proxy.points = points;
	if (args[1].i == KIND_BOX) {
		for (i = 0; i < 8; ++i) points[i] = vec3(i & 1 ? size[0] : -size[0], i & 2 ? size[1] : -size[1], i & 4 ? size[2] : -size[2]);
		proxy.count = 8;
		proxy.radius = 0;
	} else if (args[1].i == KIND_SPHERE) {
		points[0] = b3Vec3_zero;
		proxy.count = 1;
		proxy.radius = size[0];
	} else {
		points[0] = vec3(0, -size[0], 0);
		points[1] = vec3(0, size[0], 0);
		proxy.count = 2;
		proxy.radius = size[1];
	}
	for (i = 0; i < proxy.count; ++i) points[i] = b3RotateVector(q, points[i]);
	set_array(result);
	b3World_OverlapShape(w, to_pos(p), &proxy, make_query(args[4].i, 1, 0), overlap_hit, result);
}

/* ------------------------------------------------------------------ the character mover */

#define MAX_PLANES 32
#define PROBE 0.02f /* How far from a surface it still counts as touched. Box3D leaves up to 0.005. */
#define ON_FLOOR 1
#define ON_WALL 2
#define ON_CEILING 4

typedef struct {
	b3BodyId self;
	b3CollisionPlane planes[MAX_PLANES];
	b3ShapeId shapes[MAX_PLANES];
	int count;
} MoverContext;

static bool mover_plane(b3ShapeId shape, const b3PlaneResult *planes, int count, void *context) {
	MoverContext *c = (MoverContext *)context;
	int i;
	if (B3_ID_EQUALS(b3Shape_GetBody(shape), c->self)) return true;
	for (i = 0; i < count && c->count < MAX_PLANES; ++i) {
		b3CollisionPlane *plane = &c->planes[c->count];
		if (b3LengthSquared(planes[i].plane.normal) < 0.5f) continue;
		plane->plane = planes[i].plane;
		plane->pushLimit = FLT_MAX;
		plane->push = 0;
		plane->clipVelocity = true;
		c->shapes[c->count++] = shape;
	}
	return true;
}

static bool mover_filter(b3ShapeId shape, void *context) {
	return !B3_ID_EQUALS(b3Shape_GetBody(shape), ((MoverContext *)context)->self);
}

typedef struct {
	int state;
	b3Vec3 floor_normal, wall_normal, floor_velocity;
	b3BodyId floor;
} Touching;

/* What a capsule at p stands on and leans against. */
static void probe(b3WorldId w, MoverContext *c, b3Capsule capsule, b3Pos p, b3QueryFilter filter, b3Vec3 up,
		float floor_cos, Touching *out) {
	float best = floor_cos;
	int i;
	memset(out, 0, sizeof(*out));
	capsule.radius += PROBE;
	c->count = 0;
	b3World_CollideMover(w, p, &capsule, filter, mover_plane, c);
	for (i = 0; i < c->count; ++i) {
		b3Vec3 n = c->planes[i].plane.normal;
		float slope = b3Dot(n, up);
		if (slope >= floor_cos) {
			b3BodyId body = b3Shape_GetBody(c->shapes[i]);
			if ((out->state & ON_FLOOR) && slope <= best) continue;
			best = slope;
			out->state |= ON_FLOOR;
			out->floor_normal = n;
			out->floor = body;
			out->floor_velocity = b3Body_GetType(body) == b3_staticBody
					? b3RotateVector(b3Body_GetRotation(body), b3Shape_GetSurfaceMaterial(c->shapes[i]).tangentVelocity)
					: b3Body_GetWorldPointVelocity(body, p);
		} else if (slope <= -floor_cos) {
			out->state |= ON_CEILING;
		} else {
			out->state |= ON_WALL;
			out->wall_normal = n;
		}
	}
}

/* body, capsule (its two centers from the body's position, and its radius), position, velocity, up, time
 * step, the steepest floor in radians, how far down to follow the floor, how often to slide, mask. Takes the
 * capsule along its velocity, sliding along what is in the way. It does not move the body. Returns its
 * new position and velocity, what it touches (1 floor, 2 wall, 4 ceiling), the normals of the floor and
 * wall, the velocity of the floor and the floor's body. */
METHOD(move_character) {
	b3BodyId b;
	b3WorldId w;
	b3Capsule capsule, wider;
	b3QueryFilter filter = make_query(args[9].i, 1, 0);
	b3Vec3 up, v, motion;
	b3Pos p, target;
	MoverContext c;
	Touching at;
	float n[7], x[3], y[3], z[3], dt = args[5].f, floor_cos = b3Cos(args[6].f), snap = args[7].f;
	int i, slides = args[8].i < 1 ? 1 : args[8].i > 32 ? 32 : (int)args[8].i, follow;
	if (!get_body(&args[0], &b) || !read_floats(args[1].v, n, 7) || !read_floats(args[2].v, x, 3)
			|| !read_floats(args[3].v, y, 3) || !read_floats(args[4].v, z, 3)) return;
	up = b3Normalize(vec3(z[0], z[1], z[2]));
	if (b3LengthSquared(up) < 0.5f || n[6] <= 0 || dt <= 0) {
		fail("a character needs a radius, an up direction and a time step");
		return;
	}
	w = b3Body_GetWorld(b);
	capsule.center1 = vec3(n[0], n[1], n[2]);
	capsule.center2 = vec3(n[3], n[4], n[5]);
	capsule.radius = n[6];
	p = to_pos(vec3(x[0], x[1], x[2]));
	v = vec3(y[0], y[1], y[2]);
	if (floor_cos < 0.05f) floor_cos = 0.05f;
	if (floor_cos > 0.9999f) floor_cos = 0.9999f;
	c.self = b;
	/* What is about to be touched counts too, or it would be stopped just short of it. */
	wider = capsule;
	wider.radius += PROBE;

	/* What stands on a floor stays on it, and is not pulled down its slope. */
	probe(w, &c, capsule, p, filter, up, floor_cos, &at);
	follow = (at.state & ON_FLOOR) && snap > 0 && b3Dot(v, up) <= 0.0001f;
	motion = follow ? b3MulSub(v, b3Dot(v, up), up) : v;
	if (at.state & ON_FLOOR) motion = b3Add(motion, at.floor_velocity);
	target = b3OffsetPos(p, b3MulSV(dt, motion));

	for (i = 0; i < slides; ++i) {
		b3Vec3 delta;
		int k;
		c.count = 0;
		b3World_CollideMover(w, p, &wider, filter, mover_plane, &c);
		for (k = 0; k < c.count; ++k) {
			/* A slope that is too steep is a wall, or it would be climbed. */
			b3Plane *plane = &c.planes[k].plane;
			float slope = b3Dot(plane->normal, up);
			plane->offset -= PROBE;
			if (slope > 0.01f && slope < floor_cos) {
				b3Vec3 flat = b3MulSub(plane->normal, slope, up);
				float length = b3Length(flat);
				plane->normal = b3MulSV(1 / length, flat);
				plane->offset /= length;
			}
		}
		delta = b3SolvePlanes(b3SubPos(target, p), c.planes, c.count).delta;
		delta = b3MulSV(b3World_CastMover(w, p, &capsule, delta, filter, mover_filter, &c), delta);
		p = b3OffsetPos(p, delta);
		if (b3LengthSquared(delta) < 0.001f * 0.001f) break;
	}
	/* Lose the speed that goes into walls and ceilings; floors take what goes down, below. */
	for (i = 0; i < c.count; ++i) {
		if (b3Dot(c.planes[i].plane.normal, up) >= floor_cos) c.planes[i].clipVelocity = false;
	}
	v = b3ClipVector(v, c.planes, c.count);

	probe(w, &c, capsule, p, filter, up, floor_cos, &at);
	if (follow && !(at.state & ON_FLOOR)) {
		/* Down a step or a slope, if there is a floor below. */
		b3Vec3 down = b3MulSV(-snap, up);
		float fraction = b3World_CastMover(w, p, &capsule, down, filter, mover_filter, &c);
		if (fraction < 1) {
			b3Pos below = b3OffsetPos(p, b3MulSV(fraction, down));
			Touching there;
			probe(w, &c, capsule, below, filter, up, floor_cos, &there);
			if (there.state & ON_FLOOR) {
				p = below;
				at = there;
			}
		}
	}
	if ((at.state & ON_FLOOR) && b3Dot(v, up) < 0) v = b3MulSub(v, b3Dot(v, up), up);

	set_array(result);
	push_vec3(result, from_pos(p));
	push_vec3(result, v);
	push_int(result, at.state);
	push_vec3(result, at.floor_normal);
	push_vec3(result, at.wall_normal);
	push_vec3(result, at.floor_velocity);
	push_int(result, at.state & ON_FLOOR ? body_handle(at.floor) : 0);
}

METHOD(get_error) {
	(void)args;
	set_string(result, last_error, -1);
}

/* ------------------------------------------------------------------ registration */

static const MethodSpec methods[] = {
	{"create_world", create_world, 'i', ""},
	{"destroy_world", destroy_world, 'b', "i"},
	{"set_gravity", set_gravity, 'b', "ifff"},
	{"step", step, 'a', "ifi"},
	{"create_body", create_body, 'i', "iia"},
	{"destroy_body", destroy_body, 'b', "i"},
	{"set_body_type", set_body_type, 'b', "ii"},
	{"set_body_transform", set_body_transform, 'b', "ia"},
	{"move_body", move_body, 'b', "iaf"},
	{"get_body_transform", get_body_transform, 'a', "i"},
	{"set_velocity", set_velocity, 'b', "iffffff"},
	{"get_velocity", get_velocity, 'a', "i"},
	{"apply", apply, 'b', "iiffffff"},
	{"configure_body", configure_body, 'b', "ifffbbb"},
	{"set_mass", set_mass, 'b', "if"},
	{"set_awake", set_awake, 'b', "ib"},
	{"is_awake", is_awake, 'b', "i"},
	{"set_monitored", set_monitored, 'b', "ib"},
	{"get_contacts", get_contacts, 'a', "i"},
	{"add_shape", add_shape, 'i', "iiaaiiffi"},
	{"remove_shape", remove_shape, 'b', "i"},
	{"set_shape_filter", set_shape_filter, 'b', "iii"},
	{"set_shape_material", set_shape_material, 'b', "iffifff"},
	{"cast_ray", cast_ray, 'a', "iaaibbi"},
	{"overlap", overlap, 'a', "iiaai"},
	{"move_character", move_character, 'a', "iaaaafffii"},
	{"get_error", get_error, 's', ""}
};

static int type_of(char c) {
	switch (c) {
		case 'b': return FZ_VARIANT_TYPE_BOOL;
		case 'i': return FZ_VARIANT_TYPE_INT;
		case 'f': return FZ_VARIANT_TYPE_FLOAT;
		case 's': return FZ_VARIANT_TYPE_STRING;
		case 'a': return FZ_VARIANT_TYPE_ARRAY;
		default: return FZ_VARIANT_TYPE_NIL;
	}
}

static void initialize(void *library, FZInitializationLevel level) {
	static const struct { const char *name; int value; } constants[] = {
		{"BODY_STATIC", b3_staticBody}, {"BODY_KINEMATIC", b3_kinematicBody}, {"BODY_DYNAMIC", b3_dynamicBody},
		{"KIND_BOX", KIND_BOX}, {"KIND_SPHERE", KIND_SPHERE}, {"KIND_CAPSULE", KIND_CAPSULE},
		{"KIND_CYLINDER", KIND_CYLINDER}, {"KIND_CONVEX", KIND_CONVEX}, {"KIND_CONCAVE", KIND_CONCAVE},
		{"SHAPE_SENSOR", SHAPE_SENSOR}, {"SHAPE_ROUGH", SHAPE_ROUGH}, {"SHAPE_ABSORBENT", SHAPE_ABSORBENT},
		{"APPLY_FORCE", APPLY_FORCE}, {"APPLY_FORCE_AT", APPLY_FORCE_AT}, {"APPLY_TORQUE", APPLY_TORQUE},
		{"APPLY_IMPULSE", APPLY_IMPULSE}, {"APPLY_IMPULSE_AT", APPLY_IMPULSE_AT},
		{"APPLY_TORQUE_IMPULSE", APPLY_TORQUE_IMPULSE}
	};
	FZClassCreationInfo cls;
	size_t i;
	if (level != FZ_INITIALIZATION_CORE) return;
	scratch = new_variant();
	b3SetLogFcn(on_log);
	b3SetAssertFcn(on_assert);
	memset(&cls, 0, sizeof(cls));
	cls.is_abstract = 1;
	if (!register_class(library, "Box3D", "Object", &cls)) return;
	for (i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) {
		FZClassMethodInfo m;
		int types[16], k, argc = (int)strlen(methods[i].types);
		for (k = 0; k < argc; ++k) types[k] = type_of(methods[i].types[k]);
		memset(&m, 0, sizeof(m));
		m.name = methods[i].name;
		m.method_userdata = (void *)&methods[i];
		m.call_func = call_method;
		m.method_flags = FZ_METHOD_FLAG_STATIC;
		m.has_return_value = 1;
		/* An array may be nil instead. */
		m.return_type = methods[i].returns == 'a' ? FZ_VARIANT_TYPE_NIL : type_of(methods[i].returns);
		m.argument_count = argc;
		m.argument_types = argc ? types : NULL;
		register_method(library, "Box3D", &m);
	}
	for (i = 0; i < sizeof(constants) / sizeof(constants[0]); ++i) {
		register_constant(library, "Box3D", NULL, constants[i].name, constants[i].value);
	}
}

static void deinitialize(void *library, FZInitializationLevel level) {
	MeshNode *node;
	(void)library;
	if (level != FZ_INITIALIZATION_CORE) return;
	/* Other worlds that were left go with the process. They have no threads. */
	while ((node = meshes) != NULL) {
		if (b3Shape_IsValid(node->shape)) b3DestroyWorld(b3Shape_GetWorld(node->shape));
		sweep_meshes();
	}
	destroy_variant(scratch);
	scratch = NULL;
}

#define LOAD(var, type, name) do { var = (type)get_proc(name); if (!var) return 0; } while (0)

#ifdef __cplusplus
extern "C"
#endif
FZ_EXTENSION_EXPORT FZBool box3d_extension_init(FZInterfaceGetProcAddress get_proc, FZLibraryPtr library,
		FZInitialization *init) {
	FZInterfaceGetVersion get_version;
	FZVersion version;
	LOAD(get_version, FZInterfaceGetVersion, "get_version");
	get_version(&version);
	if (version.major != FZ_EXTENSION_API_VERSION_MAJOR) return 0;
	LOAD(register_class, FZInterfaceClassdbRegisterClass, "classdb_register_class");
	LOAD(register_method, FZInterfaceClassdbRegisterMethod, "classdb_register_method");
	LOAD(register_constant, FZInterfaceClassdbRegisterConstant, "classdb_register_constant");
	LOAD(as_bool, FZInterfaceVariantAsBool, "variant_as_bool");
	LOAD(as_int, FZInterfaceVariantAsInt, "variant_as_int");
	LOAD(as_float, FZInterfaceVariantAsFloat, "variant_as_float");
	LOAD(set_bool, FZInterfaceVariantSetBool, "variant_set_bool");
	LOAD(set_int, FZInterfaceVariantSetInt, "variant_set_int");
	LOAD(set_float, FZInterfaceVariantSetFloat, "variant_set_float");
	LOAD(set_string, FZInterfaceVariantSetString, "variant_set_string");
	LOAD(set_array, FZInterfaceVariantSetArray, "variant_set_array");
	LOAD(new_variant, FZInterfaceVariantNew, "variant_new");
	LOAD(destroy_variant, FZInterfaceVariantDestroy, "variant_destroy");
	LOAD(array_size, FZInterfaceArraySize, "array_size");
	LOAD(array_get, FZInterfaceArrayGet, "array_get");
	LOAD(array_append, FZInterfaceArrayAppend, "array_append");
	LOAD(print_error, FZInterfacePrintError, "print_error");
	LOAD(print_warning, FZInterfacePrintWarning, "print_warning");
	init->minimum_initialization_level = FZ_INITIALIZATION_CORE;
	init->userdata = library;
	init->initialize = initialize;
	init->deinitialize = deinitialize;
	return 1;
}
