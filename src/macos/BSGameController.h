#import <Cocoa/Cocoa.h>
#import "BSBoardView.h"
#import "BSDeckCache.h"
#import "BSGamePickerController.h"
#import "BSSoundEngine.h"
#import "BSStatsStore.h"
#import "BSStatsWindowController.h"
#include "bs_engine.h"

NS_ASSUME_NONNULL_BEGIN

@interface BSGameController : NSObject <BSBoardControllerDelegate, NSMenuItemValidation>

@property (nonatomic, strong, readonly) NSWindow *window;
@property (nonatomic, strong, readonly) BSBoardView *boardView;
@property (nonatomic, strong, readonly) BSDeckCache *deckCache;
@property (nonatomic, strong, readonly) BSStatsStore *statsStore;
@property (nonatomic, strong, readonly) BSSoundEngine *soundEngine;
@property (nonatomic, copy, readonly) NSString *currentGameID;
@property (nonatomic, assign, readonly) uint64_t currentSeed;
@property (nonatomic, assign, readonly) uint64_t dealGen;
@property (nonatomic, assign) BOOL headlessTestMode;

@property (nonatomic, weak, nullable) NSMenu *optionsMenu;
@property (nonatomic, weak, nullable) NSMenu *recentsMenu;
@property (nonatomic, weak, nullable) NSMenu *decksMenu;
@property (nonatomic, weak, nullable) NSMenu *themesMenu;
@property (nonatomic, weak, nullable) NSMenuItem *soundMenuItem;
@property (nonatomic, weak, nullable) NSMenuItem *favoriteMenuItem;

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
- (void)showStatistics:(nullable id)sender;
- (void)toggleFavoriteAction:(nullable id)sender;
- (void)toggleSoundEffectsAction:(nullable id)sender;
- (void)switchToGameFromMenu:(NSMenuItem *)sender;
- (void)toggleOptionFromMenu:(NSMenuItem *)sender;
- (void)selectDeckAction:(NSMenuItem *)sender;
- (void)selectFeltThemeAction:(NSMenuItem *)sender;

- (BOOL)selectDeckByName:(NSString *)deckName;
- (BOOL)toggleOptionBit:(uint32_t)bit;
- (BOOL)toggleOptionMatchingSubstring:(NSString *)substring;
- (void)rebuildDynamicMenus;

/* Observable state helpers (used by HUD and smoke tests) */
- (nullable const bs_engine_t *)engineHandle;
- (NSString *)currentScoreText;
- (NSString *)currentStatusText;
- (NSString *)currentTimerText;
- (BOOL)isScoreHidden;
- (BOOL)isBannerVisible;
- (NSString *)bannerTitleText;
- (NSString *)bannerSubtitleText;
- (BOOL)canPerformDeal;
- (BOOL)canPerformUndo;
- (BOOL)canPerformRedo;
- (NSDictionary<NSString *, NSDictionary *> *)gameStatsSnapshot;
- (BSGamePickerController *)ensurePickerController;
- (BSStatsWindowController *)ensureStatsWindowController;

@end

NS_ASSUME_NONNULL_END
