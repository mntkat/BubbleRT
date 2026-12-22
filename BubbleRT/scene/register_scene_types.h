// register_scene_types.h - the UI: controls, containers, themes and windows.
#ifndef FZ_REGISTER_SCENE_TYPES_H
#define FZ_REGISTER_SCENE_TYPES_H

// After register_core_types() and register_io_types().
void register_scene_types();
// Drops cached themes, fonts and pictures. Before the native extensions are unloaded, as the
// renderer has some of them.
void unregister_scene_types();

#endif
