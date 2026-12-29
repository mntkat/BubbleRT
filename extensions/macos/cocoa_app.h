/* cocoa_app.h - the NSApplication that extensions with windows share on macOS: the program is a
 * command line tool, so it has no bundle, menu or delegate of its own. The first extension to need
 * them makes them.
 *
 * Every extension is a library of its own, so an includer names its delegate's class with
 * COCOA_APP_DELEGATE first: two Objective-C classes cannot share a name.
 */
#ifndef COCOA_APP_H
#define COCOA_APP_H

#import <Cocoa/Cocoa.h>
#import "cocoa_version.h"

/* Posted when the user quits (Command-Q, the Dock, logging out). The windows ask the script. */
static NSString *const CocoaAppQuit = @"BubbleRTQuit";

@interface COCOA_APP_DELEGATE : NSObject <NSApplicationDelegate>
@end

@implementation COCOA_APP_DELEGATE
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
	[[NSNotificationCenter defaultCenter] postNotificationName:CocoaAppQuit object:nil];
	return NSTerminateCancel;
}
- (BOOL)applicationSupportsSecureRestorableState:(NSApplication *)app {
	return YES;
}
@end

static NSMenuItem *cocoa_app_menu(NSMenu *bar, NSString *title) {
	NSMenuItem *item = [bar addItemWithTitle:title action:nil keyEquivalent:@""];
	item.submenu = [[NSMenu alloc] initWithTitle:title];
	return item;
}

/* Starts AppKit, without a Dock icon until a window shows. */
static void cocoa_app_start(void) {
	static COCOA_APP_DELEGATE *delegate;
	NSString *name;
	NSMenu *bar, *menu;
	if (NSApp && NSApp.delegate) return;
	[NSApplication sharedApplication];
	delegate = [[COCOA_APP_DELEGATE alloc] init];
	NSApp.delegate = delegate;
	/* On 10.6 it has none already, and one that is set now keeps the menu bar from it later. */
	if (!cocoa_is_10_6()) NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
	/* A held key repeats, as games need, instead of offering accents. */
	[[NSUserDefaults standardUserDefaults] registerDefaults:@{@"ApplePressAndHoldEnabled" : @NO}];
	NSWindow.allowsAutomaticWindowTabbing = NO;

	name = NSProcessInfo.processInfo.processName;
	bar = [[NSMenu alloc] init];
	menu = cocoa_app_menu(bar, name).submenu;
	[menu addItemWithTitle:[@"Hide " stringByAppendingString:name] action:@selector(hide:) keyEquivalent:@"h"];
	[menu addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:) keyEquivalent:@"h"]
			.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
	[menu addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
	[menu addItem:[NSMenuItem separatorItem]];
	[menu addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(terminate:) keyEquivalent:@"q"];
	menu = cocoa_app_menu(bar, @"Window").submenu;
	[menu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
	[menu addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""];
	[menu addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
	NSApp.mainMenu = bar;
	NSApp.windowsMenu = menu;
	if (!cocoa_is_10_6()) [NSApp finishLaunching];
}

/* Before the first window shows: the program is an app with a Dock icon from now on. */
static void cocoa_app_activate(void) {
	if (NSApp.activationPolicy != NSApplicationActivationPolicyRegular) {
		NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
		/* 10.6 gives the menu bar only to an app that was a regular one when it finished launching. */
		if (cocoa_is_10_6()) [NSApp finishLaunching];
	}
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
	if (!NSApp.active) [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
}

static void cocoa_app_send(NSEvent *event) {
	/* AppKit keeps the release of a key pressed with Command to itself. */
	if (event.type == NSEventTypeKeyUp && (event.modifierFlags & NSEventModifierFlagCommand)) {
		[NSApp.keyWindow sendEvent:event];
	} else {
		[NSApp sendEvent:event];
	}
}

/* The next event, waiting at most until the date. */
static NSEvent *cocoa_app_next_event(NSDate *until, BOOL dequeue) {
	return [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:dequeue];
}

#endif
