// static_extensions.cpp - the native extensions that are linked into a WebAssembly or 3DS build, where
// there are no DLLs to load. build_web.py and build_3ds.py define STATIC_EXTENSIONS as X(name, entry_symbol) X(...).
#include "../../BubbleRT/extension/native_extension.h"

#define X(m_name, m_entry) extern "C" FZBool m_entry(FZInterfaceGetProcAddress, FZLibraryPtr, FZInitialization *);
STATIC_EXTENSIONS
#undef X

static struct AddStaticExtensions {
	AddStaticExtensions() {
#define X(m_name, m_entry) NativeExtensionManager::add_static_extension(#m_name, m_entry);
		STATIC_EXTENSIONS
#undef X
	}
} add_static_extensions;
