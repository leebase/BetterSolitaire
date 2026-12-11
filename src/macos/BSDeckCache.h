#import <Cocoa/Cocoa.h>
#include "bs_engine.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, BSFeltTheme) {
    BSFeltThemeEmerald = 0,
    BSFeltThemeDeepNavy = 1,
    BSFeltThemeWarmSlate = 2
};

@interface BSDeckCache : NSObject

@property (nonatomic, copy, readonly) NSString *activeDeckName;
@property (nonatomic, assign, readonly) CGFloat cardAspect;
@property (nonatomic, assign, readonly) CGSize cardPixelSize;

+ (NSArray<NSString *> *)availableDeckNames;
+ (NSString *)displayNameForDeck:(NSString *)deckName;
+ (nullable NSString *)bundledGamesDirectory;
+ (nullable NSString *)bundledDecksDirectory;

- (BOOL)loadDeck:(NSString *)deckName error:(NSError * _Nullable * _Nullable)error;
- (nullable CGImageRef)cgImageForCard:(bs_card_t)card;
- (nullable CGImageRef)cgImageForCardKey:(NSString *)key;

@end

NS_ASSUME_NONNULL_END
