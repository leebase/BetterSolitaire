#import <Cocoa/Cocoa.h>
#import "BSGameController.h"

NS_ASSUME_NONNULL_BEGIN

@interface BSAppDelegate : NSObject <NSApplicationDelegate>

@property (nonatomic, strong, nullable) BSGameController *gameController;
@property (nonatomic, copy, nullable) NSString *smokeTestOutDir;
@property (nonatomic, copy, nullable) NSString *verifyBundleGameID;

@end

NS_ASSUME_NONNULL_END
