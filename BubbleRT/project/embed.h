// embed.h - running an app inside another program, such as a web page (see
// extension/bubblert_embed.h). The app is then not trusted: it may come from any web site.
#ifndef FZ_EMBED_H
#define FZ_EMBED_H

#include "../core/typedefs.h"

// `BubbleRT --embed`, before anything else: checks what the host gave the process, and gives up
// (on macOS), or checks that the host took away (on Windows), the right to anything but reading the system and the runtime, showing frames, playing sound, and
// the app's data folder ($BUBBLERT_USER_DIR). The process ends soon after the host does.
// Returns false, with a message printed, if any of that fails; the app must not run then.
bool embed_enter();

// Whether embed_enter() succeeded. Lua then has no way to run programs or load native code,
// and native extensions in packages are refused.
bool embed_is_active();

#endif
