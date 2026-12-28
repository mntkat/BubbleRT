/* player.h - one app running in a sandboxed BubbleRT process: starting and ending it, its frames and
 * its input. Knows nothing about browsers; npapi.m does. All calls are for the main thread. */
#ifndef PLAYER_H
#define PLAYER_H

#import <Cocoa/Cocoa.h>
#include "bubblert_embed.h"

@class Player;

@protocol PlayerOwner
/* On another thread: something changed, so call update on the main thread. */
- (void)playerNeedsUpdate:(Player *)player;
@end

@interface Player : NSObject
/* runtime is the folder with BubbleRT in it. data is the app's user:// (made if missing), and temp a
 * folder of this player's own with the package in it, which is deleted when the app has ended. */
- (instancetype)initWithOwner:(id<PlayerOwner>)owner size:(NSSize)size scale:(int)scale;
- (BOOL)startRuntime:(NSString *)runtime
				 app:(NSString *)app
				data:(NSString *)data
				temp:(NSString *)temp
		   arguments:(NSArray<NSString *> *)arguments;
/* Asks the app to quit, and has it killed soon if it does not. The owner hears no more. */
- (void)stop;

/* Takes in what the app sent. Returns whether there is something new to draw. */
- (BOOL)update;
- (void)drawIn:(CGContextRef)context size:(NSSize)size; /* flipped, as NPAPI's are */

- (void)resize:(NSSize)size scale:(int)scale;
/* m's x and y are in the shown area; they are changed to the app's. */
- (void)sendMouse:(EmbedMessage)m;
- (void)sendKey:(EmbedMessage)m;
- (void)sendText:(NSString *)text;
- (void)sendFocus:(BOOL)focused;

@property(readonly) BOOL running; /* the process is there */
@property(readonly) BOOL shown; /* there has been a frame */
@property(readonly) int exitCode; /* once it is not running */
@property(readonly) NSString *output; /* the end of what the app printed */
@end

#endif
