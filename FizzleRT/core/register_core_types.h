// register_core_types.h - start up and shut down the core.
#ifndef FZ_REGISTER_CORE_TYPES_H
#define FZ_REGISTER_CORE_TYPES_H

// Registers Object and RefCounted. Call once at startup, before other classes register.
void register_core_types();
// Frees ClassDB, singletons and deferred calls, and reports leaked objects. Call once at
// exit, after every object is gone.
void unregister_core_types();

#endif
