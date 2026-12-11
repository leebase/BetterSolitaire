#import <Cocoa/Cocoa.h>
#import "BSAppDelegate.h"

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        BSAppDelegate *delegate = [[BSAppDelegate alloc] init];

        for (int i = 1; i < argc; ++i) {
            if (strcmp(argv[i], "--smoke-test") == 0 && i + 1 < argc) {
                delegate.smokeTestOutDir = [NSString stringWithUTF8String:argv[++i]];
            } else if (strcmp(argv[i], "--verify-bundle-game") == 0 && i + 1 < argc) {
                delegate.verifyBundleGameID = [NSString stringWithUTF8String:argv[++i]];
            }
        }

        if (delegate.smokeTestOutDir.length > 0 || delegate.verifyBundleGameID.length > 0) {
            [app setActivationPolicy:NSApplicationActivationPolicyProhibited];
        } else {
            [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        }

        app.delegate = delegate;
        [app run];
    }
    return 0;
}
