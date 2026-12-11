#import <Cocoa/Cocoa.h>

NS_ASSUME_NONNULL_BEGIN

@interface BSGamePickerController : NSWindowController

@property (nonatomic, copy, nullable) void (^onSelectGame)(NSString *gameID);

- (instancetype)initWithStats:(NSDictionary<NSString *, NSDictionary *> *)stats
                  currentGame:(NSString *)currentGameID;
- (void)reloadWithStats:(NSDictionary<NSString *, NSDictionary *> *)stats
            currentGame:(NSString *)currentGameID;

@end

NS_ASSUME_NONNULL_END
