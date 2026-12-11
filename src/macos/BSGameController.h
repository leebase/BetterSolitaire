#import <Cocoa/Cocoa.h>
#import "BSBoardView.h"
#import "BSDeckCache.h"
#include "bs_engine.h"

NS_ASSUME_NONNULL_BEGIN

@interface BSGameController : NSObject <BSBoardControllerDelegate, NSMenuItemValidation>

@property (nonatomic, strong, readonly) NSWindow *window;
@property (nonatomic, strong, readonly) BSBoardView *boardView;
@property (nonatomic, strong, readonly) BSDeckCache *deckCache;
@property (nonatomic, copy, readonly) NSString *currentGameID;
@property (nonatomic, assign, readonly) uint64_t currentSeed;
@property (nonatomic, assign, readonly) uint64_t dealGen;
@property (nonatomic, assign) BOOL headlessTestMode;

@property (nonatomic, weak, nullable) NSMenu *optionsMenu;
@property (nonatomic, weak, nullable) NSMenu *recentsMenu;
@property (nonatomic, weak, nullable) NSMenu *decksMenu;
@property (nonatomic, weak, nullable) NSMenu *themesMenu;

- (instancetype)initWithGamesDirectory:(NSString *)gamesDir;
- (instancetype)initWithGamesDirectory:(NSString *)gamesDir headlessTestMode:(BOOL)headlessTestMode;
- (void)shutdownEngine;

- (BOOL)loadGame:(NSString *)gameID seed:(uint64_t)seed;
- (void)newDeal:(nullable id)sender;
- (void)newDealWithSeed:(uint64_t)seed;
- (void)promptSeededDeal:(nullable id)sender;
- (void)restartDeal:(nullable id)sender;
- (void)dealAction:(nullable id)sender;
- (void)undoAction:(nullable id)sender;
- (void)redoAction:(nullable id)sender;
- (void)hintAction:(nullable id)sender;
- (void)showGamePicker:(nullable id)sender;
- (void)switchToGameFromMenu:(NSMenuItem *)sender;
- (void)toggleOptionFromMenu:(NSMenuItem *)sender;
- (void)selectDeckAction:(NSMenuItem *)sender;
- (void)selectFeltThemeAction:(NSMenuItem *)sender;

- (BOOL)toggleOptionBit:(uint32_t)bit;
- (BOOL)toggleOptionMatchingSubstring:(NSString *)substring;
- (void)rebuildDynamicMenus;

/* Observable state helpers (used by HUD and smoke tests) */
- (nullable const bs_engine_t *)engineHandle;
- (NSString *)currentScoreText;
- (NSString *)currentStatusText;
- (BOOL)isScoreHidden;
- (BOOL)isBannerVisible;
- (NSString *)bannerTitleText;
- (BOOL)canPerformDeal;
- (BOOL)canPerformUndo;
- (BOOL)canPerformRedo;
- (NSDictionary<NSString *, NSDictionary *> *)gameStatsSnapshot;

@end

NS_ASSUME_NONNULL_END
