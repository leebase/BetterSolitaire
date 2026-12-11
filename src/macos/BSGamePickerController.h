#import <Cocoa/Cocoa.h>
#import "BSStatsStore.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, BSPickerFilterTab) {
    BSPickerTabAll = 0,
    BSPickerTabFlagships = 1,
    BSPickerTabFavorites = 2,
    BSPickerTabRecent = 3
};

@interface BSGamePickerController : NSWindowController

@property (nonatomic, copy, nullable) void (^onSelectGame)(NSString *gameID);
@property (nonatomic, copy, nullable) void (^onToggleFavorite)(NSString *gameID);
@property (nonatomic, assign, readonly) BSPickerFilterTab selectedFilterTab;

- (instancetype)initWithStatsStore:(BSStatsStore *)statsStore
                       currentGame:(NSString *)currentGameID;
- (void)reloadWithStatsStore:(BSStatsStore *)statsStore
                 currentGame:(NSString *)currentGameID;
- (void)selectFilterTab:(BSPickerFilterTab)tab;
- (void)setSearchFilterText:(NSString *)text;
- (NSArray<NSString *> *)visibleRowGameIDs;

@end

NS_ASSUME_NONNULL_END
