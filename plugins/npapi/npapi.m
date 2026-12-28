/* npapi.m - the BubbleRT browser plugin (NPAPI, macOS): <embed type="application/x-bubblert"
 * src="app.fzx" args="...">.
 *
 * The app runs in a process of its own (player.h), in a sandbox, since it can come from any site.
 * The plugin has the browser load the package, draws the app's frames with Core Graphics and hands
 * the app its input as Cocoa events.
 *
 * Scripts see the element's state ("empty", "loading", "running", "ended" or "failed"), error,
 * exitCode and version, and can call start(url) or start() and stop().
 */
#import "player.h"
#include <dlfcn.h>
#include <npapi.h>
#include <npfunctions.h>
#include <npruntime.h>

#define PLUGIN_NAME "BubbleRT"
#define PLUGIN_VERSION "1.0.0"
#define PLUGIN_DESCRIPTION "Runs BubbleRT apps (.fzx) in web pages."
#define PLUGIN_MIME "application/x-bubblert:fzx:BubbleRT app"
#define MAX_PACKAGE (256LL * 1024 * 1024)
#define EXPORT __attribute__((visibility("default")))

static NPNetscapeFuncs browser;

typedef enum { STATE_EMPTY, STATE_LOADING, STATE_RUNNING, STATE_ENDED, STATE_FAILED } State;
static const char *const state_names[] = {"empty", "loading", "running", "ended", "failed"};

@interface Instance : NSObject <PlayerOwner> {
@public
	NPP npp;
	State state;
	NSString *error, *url, *temp;
	NSString *source; /* the element's src or data, until it is loaded */
	BOOL embedded; /* in a page, rather than a page of its own */
	NSArray<NSString *> *arguments;
	NSSize size;
	double scale;
	Player *player;
	NPStream *stream; /* the package while it loads */
	FILE *file;
	int64_t received;
	intptr_t request; /* the last one's number */
	NPObject *object;
}
@end

static NSString *runtime_folder(void) {
	Dl_info info;
	NSString *binary;
	if (!dladdr((void *)runtime_folder, &info)) return @"";
	binary = [NSString stringWithUTF8String:info.dli_fname].stringByResolvingSymlinksInPath;
	/* BubbleRT.plugin/Contents/MacOS/BubbleRTPlugin */
	return [binary.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent
			stringByAppendingPathComponent:@"Resources/runtime"];
}

/* A site's apps share a folder, and no other site's do. Hex keeps any two names apart. */
static NSString *data_folder(NSString *address) {
	NSURLComponents *c = [NSURLComponents componentsWithString:address];
	NSString *scheme = c.scheme.lowercaseString ?: @"", *host = c.host.lowercaseString ?: @"";
	NSString *site = [NSString stringWithFormat:@"%@_%@_%@", scheme, host, c.port ?: @"0"];
	NSMutableString *name = [NSMutableString string];
	NSString *base = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject;
	const unsigned char *p;
	for (p = (const unsigned char *)site.UTF8String; *p; ++p) {
		if ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == '_') [name appendFormat:@"%c", *p];
		else [name appendFormat:@"%%%02x", *p];
	}
	if (name.length > 200) return nil;
	return [[base stringByAppendingPathComponent:@"BubbleRT/web"] stringByAppendingPathComponent:name];
}

static void update_instance(void *data);

@implementation Instance

- (void)playerNeedsUpdate:(Player *)p {
	browser.pluginthreadasynccall(npp, update_instance, npp);
}

- (void)redraw {
	NPRect r = {0, 0, (uint16_t)fmin(size.height, 65535), (uint16_t)fmin(size.width, 65535)};
	browser.invalidaterect(npp, &r);
}

- (void)fail:(NSString *)why {
	state = STATE_FAILED;
	error = why;
	[self redraw];
}

- (void)dropPackage {
	if (file) fclose(file);
	file = NULL;
	stream = NULL;
	if (temp) [[NSFileManager defaultManager] removeItemAtPath:temp error:nil];
	temp = nil;
}

- (void)stop {
	[player stop];
	player = nil;
	[self dropPackage];
	state = STATE_EMPTY;
	error = nil;
}

- (BOOL)beginStream:(NPStream *)s {
	char folder[PATH_MAX];
	if (stream || player || !s->url) return NO;
	url = [NSString stringWithUTF8String:s->url];
	if (!url) return NO;
	snprintf(folder, sizeof(folder), "%s/bubblert-web.XXXXXX", NSTemporaryDirectory().fileSystemRepresentation);
	if (!mkdtemp(folder)) {
		[self fail:@"Cannot make a temporary folder."];
		return NO;
	}
	temp = [NSString stringWithUTF8String:folder];
	file = fopen([temp stringByAppendingPathComponent:@"app.fzx"].fileSystemRepresentation, "wbx");
	if (!file) {
		[self dropPackage];
		[self fail:@"Cannot write a temporary file."];
		return NO;
	}
	stream = s;
	received = 0;
	state = STATE_LOADING;
	error = nil;
	[self redraw];
	return YES;
}

- (void)endStream:(NPReason)reason {
	int failed = file ? fclose(file) != 0 : 1;
	NSString *folder = temp;
	NSString *data = data_folder(url);
	file = NULL;
	if (reason != NPRES_DONE || failed || !received || !data) {
		[self dropPackage];
		[self fail:@"The app could not be loaded."];
		return;
	}
	stream = NULL;
	temp = nil; /* the player deletes it */
	player = [[Player alloc] initWithOwner:self size:size scale:(int)ceil(scale)];
	if (![player startRuntime:runtime_folder()
						  app:[folder stringByAppendingPathComponent:@"app.fzx"]
						 data:data
						 temp:folder
					arguments:arguments]) {
		player = nil;
		[[NSFileManager defaultManager] removeItemAtPath:folder error:nil];
		[self fail:@"BubbleRT could not start."];
		return;
	}
	state = STATE_RUNNING;
}

- (void)updatePlayer {
	BOOL changed = [player update];
	if (player && !player.running && state == STATE_RUNNING) {
		state = player.exitCode ? STATE_FAILED : STATE_ENDED;
		if (player.exitCode) {
			error = player.output.length ? player.output : [NSString stringWithFormat:@"The app ended with code %d.", player.exitCode];
		}
		changed = YES;
	}
	if (changed) [self redraw];
}

/* From a script, or a click on an app that has ended. */
- (BOOL)start:(NSString *)address {
	if (!address) address = url;
	if (!address) return NO;
	[self stop];
	url = address; /* to try again; the stream has the full one */
	state = STATE_LOADING;
	[self redraw];
	if (browser.geturlnotify(npp, address.UTF8String, NULL, (void *)++request) != NPERR_NO_ERROR) {
		[self fail:@"The app could not be loaded."];
		return NO;
	}
	return YES;
}

- (void)drawIn:(CGContextRef)context {
	NSString *text = nil;
	CGContextSaveGState(context);
	CGContextSetRGBFillColor(context, 0, 0, 0, 1);
	CGContextFillRect(context, CGRectMake(0, 0, size.width, size.height));
	if (player.shown) [player drawIn:context size:size];
	if (state == STATE_FAILED) {
		text = [NSString stringWithFormat:@"The app stopped.\n%@\n\nClick to start it again.", error];
	} else if (state == STATE_ENDED) {
		text = @"The app has ended. Click to start it again.";
	} else if (state == STATE_LOADING || (state == STATE_RUNNING && !player.shown)) {
		text = @"Loading…";
	}
	if (text) {
		NSRect r = NSInsetRect(NSMakeRect(0, 0, size.width, size.height), 12, 12);
		NSGraphicsContext *previous = NSGraphicsContext.currentContext;
		CGContextSetRGBFillColor(context, 0.08, 0.09, 0.13, 0.85);
		CGContextFillRect(context, CGRectMake(0, 0, size.width, size.height));
		NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context flipped:YES];
		[text drawWithRect:r
					options:NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingTruncatesLastVisibleLine
				 attributes:@{NSFontAttributeName : [NSFont systemFontOfSize:12], NSForegroundColorAttributeName : NSColor.whiteColor}
					context:nil];
		NSGraphicsContext.currentContext = previous;
	}
	CGContextRestoreGState(context);
}

static void copy_text(uint16_t out[8], NPNSString *in) {
	NSString *text = (__bridge NSString *)in;
	[text getCharacters:out range:NSMakeRange(0, MIN(text.length, (NSUInteger)8))];
}

- (int16_t)handle:(NPCocoaEvent *)e {
	EmbedMessage m = {0};
	static const int downs[] = {NSEventTypeLeftMouseDown, NSEventTypeRightMouseDown, NSEventTypeOtherMouseDown};
	static const int ups[] = {NSEventTypeLeftMouseUp, NSEventTypeRightMouseUp, NSEventTypeOtherMouseUp};
	int button;
	switch (e->type) {
		case NPCocoaEventDrawRect:
			[self drawIn:e->data.draw.context];
			return kNPEventHandled;
		case NPCocoaEventFocusChanged:
		case NPCocoaEventWindowFocusChanged:
			[player sendFocus:e->data.focus.hasFocus];
			return kNPEventHandled;
		case NPCocoaEventTextInput:
			[player sendText:(__bridge NSString *)e->data.text.text];
			return kNPEventHandled;
		case NPCocoaEventKeyDown:
		case NPCocoaEventKeyUp:
		case NPCocoaEventFlagsChanged:
			m.a = e->type == NPCocoaEventKeyDown ? NSEventTypeKeyDown : e->type == NPCocoaEventKeyUp ? NSEventTypeKeyUp : NSEventTypeFlagsChanged;
			m.b = e->data.key.keyCode;
			m.mods = e->data.key.modifierFlags;
			if (e->type != NPCocoaEventFlagsChanged) { /* it has no text */
				m.c = e->data.key.isARepeat;
				copy_text(m.text, e->data.key.characters);
				copy_text(m.plain, e->data.key.charactersIgnoringModifiers);
			}
			[player sendKey:m];
			return kNPEventHandled;
		default: break;
	}
	button = e->data.mouse.buttonNumber;
	if (button < 0 || button > 2) button = 0;
	m.b = button;
	m.x = e->data.mouse.pluginX;
	m.y = e->data.mouse.pluginY;
	m.mods = e->data.mouse.modifierFlags;
	switch (e->type) {
		case NPCocoaEventMouseDown:
			if (state == STATE_ENDED || state == STATE_FAILED) {
				[self start:nil];
				return kNPEventHandled;
			}
			m.a = downs[button];
			break;
		case NPCocoaEventMouseUp: m.a = ups[button]; break;
		case NPCocoaEventMouseMoved: m.a = NSEventTypeMouseMoved; break;
		case NPCocoaEventMouseDragged: m.a = NSEventTypeLeftMouseDragged; break;
		case NPCocoaEventMouseEntered: m.a = NSEventTypeMouseEntered; break;
		case NPCocoaEventMouseExited: m.a = NSEventTypeMouseExited; break;
		case NPCocoaEventScrollWheel:
			m.a = NSEventTypeScrollWheel;
			m.dy = e->data.mouse.deltaY;
			break;
		default: return kNPEventNotHandled;
	}
	[player sendMouse:m];
	return kNPEventHandled;
}
@end

static Instance *instance_of(NPP npp) {
	return npp && npp->pdata ? (__bridge Instance *)npp->pdata : nil;
}

/* The browser drops these calls when the instance is destroyed. */
static void update_instance(void *data) {
	@autoreleasepool {
		[instance_of(data) updatePlayer];
	}
}

/* ------------------------------------------------------------------ for scripts */

typedef struct {
	NPObject base;
	NPP npp;
} ScriptObject;

static NPObject *script_allocate(NPP npp, NPClass *c) {
	ScriptObject *o = calloc(1, sizeof(ScriptObject));
	if (o) o->npp = npp;
	return (NPObject *)o;
}
static void script_deallocate(NPObject *o) {
	free(o);
}
static void script_invalidate(NPObject *o) {
	((ScriptObject *)o)->npp = NULL;
}

static bool is_named(NPIdentifier id, const char *name) {
	return id == browser.getstringidentifier(name);
}
static bool script_has_method(NPObject *o, NPIdentifier name) {
	return is_named(name, "start") || is_named(name, "stop");
}
static bool script_has_property(NPObject *o, NPIdentifier name) {
	return is_named(name, "state") || is_named(name, "error") || is_named(name, "exitCode") || is_named(name, "version");
}

static bool script_invoke(NPObject *o, NPIdentifier name, const NPVariant *args, uint32_t count, NPVariant *result) {
	@autoreleasepool {
		Instance *i = instance_of(((ScriptObject *)o)->npp);
		if (!i) return false;
		if (is_named(name, "stop")) {
			[i stop];
			[i redraw];
			VOID_TO_NPVARIANT(*result);
			return true;
		}
		if (is_named(name, "start")) {
			NSString *address = nil;
			if (count > 1 || (count == 1 && !NPVARIANT_IS_STRING(args[0]))) {
				browser.setexception(o, "start takes an address, or nothing");
				return false;
			}
			if (count) {
				NPString s = NPVARIANT_TO_STRING(args[0]);
				address = [[NSString alloc] initWithBytes:s.UTF8Characters length:s.UTF8Length encoding:NSUTF8StringEncoding];
			}
			BOOLEAN_TO_NPVARIANT([i start:address], *result);
			return true;
		}
		return false;
	}
}

static bool return_string(NSString *text, NPVariant *result) {
	const char *utf8 = text.UTF8String ?: "";
	size_t length = strlen(utf8);
	char *copy = browser.memalloc((uint32_t)length + 1);
	if (!copy) return false;
	memcpy(copy, utf8, length + 1);
	STRINGN_TO_NPVARIANT(copy, (uint32_t)length, *result);
	return true;
}

static bool script_get(NPObject *o, NPIdentifier name, NPVariant *result) {
	@autoreleasepool {
		Instance *i = instance_of(((ScriptObject *)o)->npp);
		if (!i) return false;
		if (is_named(name, "version")) return return_string(@PLUGIN_VERSION, result);
		if (is_named(name, "state")) return return_string([NSString stringWithUTF8String:state_names[i->state]], result);
		if (is_named(name, "error")) return return_string(i->error ?: @"", result);
		if (is_named(name, "exitCode")) {
			if (i->player && !i->player.running) INT32_TO_NPVARIANT(i->player.exitCode, *result);
			else NULL_TO_NPVARIANT(*result);
			return true;
		}
		return false;
	}
}

static NPClass script_class = {
	NP_CLASS_STRUCT_VERSION, script_allocate, script_deallocate, script_invalidate, script_has_method, script_invoke, NULL,
	script_has_property, script_get, NULL, NULL, NULL, NULL
};

/* ------------------------------------------------------------------ for the browser */

static NPError npp_new(NPMIMEType type, NPP npp, uint16_t mode, int16_t argc, char *argn[], char *argv[], NPSavedData *saved) {
	@autoreleasepool {
		NPBool graphics = false, cocoa = false;
		Instance *i;
		int k;
		if (!npp) return NPERR_INVALID_INSTANCE_ERROR;
		if (browser.getvalue(npp, NPNVsupportsCoreGraphicsBool, &graphics) != NPERR_NO_ERROR || !graphics ||
				browser.getvalue(npp, NPNVsupportsCocoaBool, &cocoa) != NPERR_NO_ERROR || !cocoa) {
			return NPERR_INCOMPATIBLE_VERSION_ERROR;
		}
		browser.setvalue(npp, NPPVpluginDrawingModel, (void *)NPDrawingModelCoreGraphics);
		browser.setvalue(npp, NPPVpluginEventModel, (void *)NPEventModelCocoa);
		i = [[Instance alloc] init];
		i->npp = npp;
		i->scale = 1;
		i->size = NSMakeSize(1, 1);
		i->arguments = @[];
		browser.getvalue(npp, NPNVcontentsScaleFactor, &i->scale);
		i->embedded = mode == NP_EMBED;
		for (k = 0; k < argc; ++k) {
			if (argn[k] && argv[k] && *argv[k] && i->embedded && (!strcasecmp(argn[k], "src") || !strcasecmp(argn[k], "data"))) {
				i->source = [NSString stringWithUTF8String:argv[k]];
			}
			if (argn[k] && argv[k] && !strcasecmp(argn[k], "args")) {
				NSArray *all = [([NSString stringWithUTF8String:argv[k]] ?: @"") componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
				i->arguments = [all filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"length > 0"]];
			}
		}
		npp->pdata = (void *)CFBridgingRetain(i);
		return NPERR_NO_ERROR;
	}
}

static NPError npp_destroy(NPP npp, NPSavedData **save) {
	@autoreleasepool {
		Instance *i = instance_of(npp);
		if (!i) return NPERR_INVALID_INSTANCE_ERROR;
		[i stop];
		if (i->object) browser.releaseobject(i->object);
		i->object = NULL;
		CFRelease(npp->pdata);
		npp->pdata = NULL;
		return NPERR_NO_ERROR;
	}
}

static NPError npp_set_window(NPP npp, NPWindow *window) {
	@autoreleasepool {
		Instance *i = instance_of(npp);
		if (!i) return NPERR_INVALID_INSTANCE_ERROR;
		if (!window || !window->width || !window->height) return NPERR_NO_ERROR;
		if (window->width != i->size.width || window->height != i->size.height) {
			i->size = NSMakeSize(window->width, window->height);
			[i->player resize:i->size scale:(int)ceil(i->scale)];
		}
		if (i->source) {
			/* Not in npp_new, where the browser takes no requests yet. */
			NSString *source = i->source;
			i->source = nil;
			[i start:source];
		}
		return NPERR_NO_ERROR;
	}
}

static NPError npp_new_stream(NPP npp, NPMIMEType type, NPStream *stream, NPBool seekable, uint16_t *stype) {
	@autoreleasepool {
		Instance *i = instance_of(npp);
		if (!i) return NPERR_INVALID_INSTANCE_ERROR;
		*stype = NP_NORMAL;
		return [i beginStream:stream] ? NPERR_NO_ERROR : NPERR_GENERIC_ERROR;
	}
}

static NPError npp_destroy_stream(NPP npp, NPStream *stream, NPReason reason) {
	@autoreleasepool {
		Instance *i = instance_of(npp);
		if (i && stream == i->stream) [i endStream:reason];
		return NPERR_NO_ERROR;
	}
}

static int32_t npp_write_ready(NPP npp, NPStream *stream) {
	return 256 * 1024;
}

static int32_t npp_write(NPP npp, NPStream *stream, int32_t offset, int32_t length, void *buffer) {
	Instance *i = instance_of(npp);
	if (!i || stream != i->stream || !i->file || length < 0) return -1;
	i->received += length;
	if (i->received > MAX_PACKAGE || fwrite(buffer, 1, (size_t)length, i->file) != (size_t)length) return -1;
	return length;
}

/* A request that ended without a stream failed, whatever the reason says: a page that is not found is
 * NPRES_DONE. */
static void npp_url_notify(NPP npp, const char *url, NPReason reason, void *data) {
	@autoreleasepool {
		Instance *i = instance_of(npp);
		if (i && (intptr_t)data == i->request && i->state == STATE_LOADING && !i->stream) [i fail:@"The app could not be loaded."];
	}
}

static int16_t npp_event(NPP npp, void *event) {
	@autoreleasepool {
		return event ? [instance_of(npp) handle:event] : kNPEventNotHandled;
	}
}

static NPError npp_get_value(NPP npp, NPPVariable variable, void *value) {
	Instance *i;
	switch ((int)variable) {
		case NPPVpluginNameString: *(const char **)value = PLUGIN_NAME; return NPERR_NO_ERROR;
		case NPPVpluginDescriptionString: *(const char **)value = PLUGIN_DESCRIPTION; return NPERR_NO_ERROR;
		/* A thread per app may be running its code, and Objective-C classes cannot be unloaded. */
		case NPPVpluginKeepLibraryInMemory: *(NPBool *)value = true; return NPERR_NO_ERROR;
		/* The plugin asks for it itself, as it is not told when the browser's own request fails. */
		case NPPVpluginCancelSrcStream:
			i = instance_of(npp);
			*(NPBool *)value = i && i->embedded;
			return NPERR_NO_ERROR;
		case NPPVpluginScriptableNPObject:
			i = instance_of(npp);
			if (!i) return NPERR_INVALID_INSTANCE_ERROR;
			if (!i->object) i->object = browser.createobject(npp, &script_class);
			if (!i->object) return NPERR_OUT_OF_MEMORY_ERROR;
			*(NPObject **)value = browser.retainobject(i->object);
			return NPERR_NO_ERROR;
	}
	return NPERR_GENERIC_ERROR;
}

static NPError npp_set_value(NPP npp, NPNVariable variable, void *value) {
	@autoreleasepool {
		Instance *i = instance_of(npp);
		if (!i) return NPERR_INVALID_INSTANCE_ERROR;
		if (variable == NPNVcontentsScaleFactor && value) {
			i->scale = *(double *)value;
			[i->player resize:i->size scale:(int)ceil(i->scale)];
		}
		return NPERR_NO_ERROR;
	}
}

EXPORT NPError NP_Initialize(NPNetscapeFuncs *functions) {
	if (!functions) return NPERR_INVALID_FUNCTABLE_ERROR;
	if (functions->version >> 8 > NP_VERSION_MAJOR) return NPERR_INCOMPATIBLE_VERSION_ERROR;
	/* pluginthreadasynccall is the newest one that is needed. */
	if (functions->size < offsetof(NPNetscapeFuncs, construct)) return NPERR_INVALID_FUNCTABLE_ERROR;
	memset(&browser, 0, sizeof(browser));
	memcpy(&browser, functions, MIN(functions->size, sizeof(browser)));
	return NPERR_NO_ERROR;
}

EXPORT NPError NP_GetEntryPoints(NPPluginFuncs *f) {
	if (!f || f->size < offsetof(NPPluginFuncs, setvalue) + sizeof(f->setvalue)) return NPERR_INVALID_FUNCTABLE_ERROR;
	f->version = (NP_VERSION_MAJOR << 8) | NP_VERSION_MINOR;
	f->newp = npp_new;
	f->destroy = npp_destroy;
	f->setwindow = npp_set_window;
	f->newstream = npp_new_stream;
	f->destroystream = npp_destroy_stream;
	f->asfile = NULL;
	f->writeready = npp_write_ready;
	f->write = npp_write;
	f->print = NULL;
	f->event = npp_event;
	f->urlnotify = npp_url_notify;
	f->getvalue = npp_get_value;
	f->setvalue = npp_set_value;
	return NPERR_NO_ERROR;
}

EXPORT NPError NP_Shutdown(void) {
	return NPERR_NO_ERROR;
}

EXPORT const char *NP_GetMIMEDescription(void) {
	return PLUGIN_MIME;
}

EXPORT NPError NP_GetValue(void *future, NPPVariable variable, void *value) {
	return npp_get_value(NULL, variable, value);
}
