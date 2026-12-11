#import <Cocoa/Cocoa.h>
#import "BSStatsStore.h"

NS_ASSUME_NONNULL_BEGIN

@interface BSStatsWindowController : NSWindowController

@property (nonatomic, copy, nullable) void (^onResetCurrentGame)(NSString *gameID);
@property (nonatomic, copy, nullable) void (^onResetAllStats)(void);

- (instancetype)initWithStatsStore:(BSStatsStore *)statsStore
                       currentGame:(NSString *)currentGameID;
- (void)reloadWithStatsStore:(BSStatsStore *)statsStore
                 currentGame:(NSString *)currentGameID;

@end

NS_ASSUME_NONNULL_END
