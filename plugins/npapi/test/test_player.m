/* test_player.m - runs an app as the plugin does, without a browser.
 *
 *   test_player <runtime folder> <app.fzx> <frame.png> [seconds] [-- app arguments]
 *
 * Halfway through it clicks the middle and types "a". It writes the last frame, prints what the app
 * printed, and returns the app's exit code, 98 if it was still running, or 99 if it showed nothing. */
#import "player.h"

@interface Owner : NSObject <PlayerOwner>
@end
@implementation Owner
- (void)playerNeedsUpdate:(Player *)player {
}
@end

int main(int argc, char **argv) {
	@autoreleasepool {
		Owner *owner = [[Owner alloc] init];
		NSMutableArray *args = [NSMutableArray array];
		double seconds = 3, start;
		int i, frames = 0, clicked = 0;
		char folder[] = "/tmp/bubblert-test.XXXXXX";
		NSString *temp, *app, *data;
		NSSize size = NSMakeSize(640, 400);
		Player *player;
		if (argc < 4) return 2;
		for (i = 4; i < argc; ++i) {
			if (!strcmp(argv[i], "--")) {
				for (++i; i < argc; ++i) [args addObject:@(argv[i])];
			} else {
				seconds = atof(argv[i]);
			}
		}
		mkdtemp(folder);
		temp = @(folder);
		data = [temp stringByAppendingString:@"-data"];
		app = [temp stringByAppendingPathComponent:@"app.fzx"];
		if (![[NSFileManager defaultManager] copyItemAtPath:@(argv[2]) toPath:app error:nil]) return 2;
		player = [[Player alloc] initWithOwner:owner size:size scale:2];
		if (![player startRuntime:@(argv[1]) app:app data:data temp:temp arguments:args]) return 2;
		start = NSProcessInfo.processInfo.systemUptime;
		while (NSProcessInfo.processInfo.systemUptime - start < seconds && player.running) {
			frames += [player update];
			if (!clicked && player.shown && NSProcessInfo.processInfo.systemUptime - start > seconds / 2) {
				EmbedMessage m = {.a = NSEventTypeMouseEntered, .x = 320, .y = 200};
				clicked = 1;
				[player sendFocus:YES];
				[player sendMouse:m];
				m.a = NSEventTypeLeftMouseDown;
				[player sendMouse:m];
				m.a = NSEventTypeLeftMouseUp;
				[player sendMouse:m];
				m = (EmbedMessage){.a = NSEventTypeKeyDown, .text = {'a'}, .plain = {'a'}};
				[player sendKey:m];
				m.a = NSEventTypeKeyUp;
				[player sendKey:m];
			}
			usleep(4000);
		}
		[player update];
		if (player.shown) {
			CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
			CGContextRef c = CGBitmapContextCreate(NULL, 1280, 800, 8, 0, srgb, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
			CGImageRef image;
			CGContextTranslateCTM(c, 0, 800);
			CGContextScaleCTM(c, 2, -2);
			[player drawIn:c size:size];
			image = CGBitmapContextCreateImage(c);
			[[[[NSBitmapImageRep alloc] initWithCGImage:image] representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
					writeToFile:@(argv[3]) atomically:YES];
		}
		printf("frames %d, running %d, exit %d\n%s", frames, player.running, player.exitCode, player.output.UTF8String);
		i = !player.shown ? 99 : player.running ? 98 : player.exitCode;
		[player stop];
		/* The process ends by itself within a few seconds; then its folder goes too. */
		start = NSProcessInfo.processInfo.systemUptime;
		while (player.running && NSProcessInfo.processInfo.systemUptime - start < 6) usleep(10000);
		usleep(50000);
		printf("ended after stop: %s, folder removed: %s\n", player.running ? "no" : "yes",
				[[NSFileManager defaultManager] fileExistsAtPath:temp] ? "no" : "yes");
		[[NSFileManager defaultManager] removeItemAtPath:data error:nil];
		return i;
	}
}
