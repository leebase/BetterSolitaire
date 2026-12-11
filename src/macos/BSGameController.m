#import "BSGameController.h"
#include "bs_catalog.h"

#include <stdlib.h>

@interface BSGameController () {
    bs_engine_t *_engine;
}

@property (nonatomic, copy) NSString *gamesDirectory;
@property (nonatomic, strong, readwrite) NSWindow *window;
@property (nonatomic, strong, readwrite) BSBoardView *boardView;
@property (nonatomic, strong, readwrite) BSDeckCache *deckCache;
@property (nonatomic, strong, readwrite) BSStatsStore *statsStore;
@property (nonatomic, strong, readwrite) BSSoundEngine *soundEngine;
@property (nonatomic, copy, readwrite) NSString *currentGameID;
@property (nonatomic, assign, readwrite) uint64_t currentSeed;
@property (nonatomic, assign, readwrite) uint64_t dealGen;

@property (nonatomic, strong, nullable) NSTimer *delayedCallTimer;
@property (nonatomic, strong, nullable) NSTimer *clockTimer;

@property (nonatomic, copy, nullable) NSString *transientHintText;

/* HUD Controls */
@property (nonatomic, strong) NSTextField *titleLabel;
@property (nonatomic, strong) NSTextField *scoreLabel;
@property (nonatomic, strong) NSTextField *timerLabel;
@property (nonatomic, strong) NSTextField *statusLabel;
@property (nonatomic, strong) NSTextField *seedLabel;

@property (nonatomic, strong) NSButton *btnNew;
@property (nonatomic, strong) NSButton *btnRestart;
@property (nonatomic, strong) NSButton *btnDeal;
@property (nonatomic, strong) NSButton *btnUndo;
@property (nonatomic, strong) NSButton *btnRedo;
@property (nonatomic, strong) NSButton *btnHint;
@property (nonatomic, strong) NSButton *btnGames;

/* Win / Game Over Banner */
@property (nonatomic, strong) NSView *bannerView;
@property (nonatomic, strong) NSTextField *bannerTitleLabel;
@property (nonatomic, strong) NSTextField *bannerSubtitleLabel;
@property (nonatomic, strong) NSButton *bannerUndoButton;

@property (nonatomic, strong, nullable) BSGamePickerController *pickerController;
@property (nonatomic, strong, nullable) BSStatsWindowController *statsWindowController;

@end

@implementation BSGameController

- (instancetype)initWithGamesDirectory:(NSString *)gamesDir {
    return [self initWithGamesDirectory:gamesDir headlessTestMode:NO];
}

- (instancetype)initWithGamesDirectory:(NSString *)gamesDir headlessTestMode:(BOOL)headlessTestMode {
    self = [super init];
    if (self) {
        _gamesDirectory = [gamesDir copy];
        _currentGameID = @"klondike";
        _dealGen = 1;
        _headlessTestMode = headlessTestMode;

        _statsStore = [[BSStatsStore alloc] initWithHeadlessMode:headlessTestMode];
        _soundEngine = [[BSSoundEngine alloc] initWithHeadlessMode:headlessTestMode];
        _soundEngine.enabled = _statsStore.soundEffectsEnabled;

        _deckCache = [[BSDeckCache alloc] init];
        NSString *savedDeck = _headlessTestMode ? @"anglo_poker" : [_statsStore savedActiveDeckName];
        if (!savedDeck || ![[BSDeckCache availableDeckNames] containsObject:savedDeck]) {
            savedDeck = @"anglo_poker";
        }
        NSError *deckErr = nil;
        if (![_deckCache loadDeck:savedDeck error:&deckErr]) {
            [_deckCache loadDeck:@"anglo_poker" error:nil];
        }

        char errBuf[512] = {0};
        _engine = bs_engine_create(BS_BACKEND_S7, _gamesDirectory.UTF8String, errBuf, sizeof(errBuf));
        if (!_engine) {
            NSLog(@"bs_engine_create failed: %s", errBuf);
        }

        [self buildWindowAndHUD];
        if (!_headlessTestMode) {
            NSInteger savedTheme = [_statsStore savedFeltTheme];
            if (savedTheme >= BSFeltThemeEmerald && savedTheme <= BSFeltThemeWarmSlate) {
                _boardView.feltTheme = (BSFeltTheme)savedTheme;
            }
        }
    }
    return self;
}

- (void)dealloc {
    [self shutdownEngine];
}

- (void)shutdownEngine {
    [self.statsStore abandonActiveDealIfNeeded];
    [self.soundEngine stopActiveSound];
    [self invalidateDelayedTimer];
    [self.clockTimer invalidate];
    self.clockTimer = nil;
    if (_engine) {
        bs_engine_destroy(_engine);
        _engine = NULL;
    }
}

- (void)buildWindowAndHUD {
    NSRect frame = NSMakeRect(0, 0, 1120, 740);
    self.window = [[NSWindow alloc] initWithContentRect:frame
                                              styleMask:(NSWindowStyleMaskTitled |
                                                         NSWindowStyleMaskClosable |
                                                         NSWindowStyleMaskMiniaturizable |
                                                         NSWindowStyleMaskResizable)
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.title = @"BetterSolitaire";
    self.window.releasedWhenClosed = NO;
    self.window.minSize = NSMakeSize(800, 560);
    self.window.autorecalculatesKeyViewLoop = YES;
    [self.window center];

    NSView *root = self.window.contentView;

    /* Top HUD Bar */
    NSView *topBar = [[NSView alloc] initWithFrame:NSZeroRect];
    topBar.translatesAutoresizingMaskIntoConstraints = NO;
    topBar.wantsLayer = YES;
    topBar.layer.backgroundColor = [NSColor colorWithSRGBRed:0.06 green:0.15 blue:0.10 alpha:0.96].CGColor;
    [root addSubview:topBar];

    self.titleLabel = [self makeHUDLabel:@"Klondike" size:16.0 weight:NSFontWeightSemibold];
    self.scoreLabel = [self makeHUDLabel:@"Score: 0" size:13.0 weight:NSFontWeightMedium];
    self.timerLabel = [self makeHUDLabel:@"00:00" size:13.0 weight:NSFontWeightMedium];
    self.timerLabel.font = [NSFont monospacedDigitSystemFontOfSize:13.0 weight:NSFontWeightMedium];

    [self.titleLabel setAccessibilityLabel:@"Current game title"];
    [self.scoreLabel setAccessibilityLabel:@"Current game score"];
    [self.timerLabel setAccessibilityLabel:@"Elapsed deal time"];

    self.btnGames = [self makeHUDButton:@"Games" action:@selector(showGamePicker:) a11y:@"Select solitaire game"];
    self.btnNew = [self makeHUDButton:@"New" action:@selector(newDeal:) a11y:@"Start new deal"];
    self.btnRestart = [self makeHUDButton:@"Restart" action:@selector(restartDeal:) a11y:@"Restart current deal"];
    self.btnDeal = [self makeHUDButton:@"Deal" action:@selector(dealAction:) a11y:@"Deal cards"];
    self.btnUndo = [self makeHUDButton:@"Undo" action:@selector(undoAction:) a11y:@"Undo last move"];
    self.btnRedo = [self makeHUDButton:@"Redo" action:@selector(redoAction:) a11y:@"Redo move"];
    self.btnHint = [self makeHUDButton:@"Hint" action:@selector(hintAction:) a11y:@"Show move hint"];

    for (NSView *v in @[self.titleLabel, self.btnGames, self.btnNew, self.btnRestart,
                        self.btnDeal, self.btnUndo, self.btnRedo, self.btnHint,
                        self.scoreLabel, self.timerLabel]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [topBar addSubview:v];
    }

    /* Board View */
    self.boardView = [[BSBoardView alloc] initWithFrame:NSZeroRect deckCache:self.deckCache];
    self.boardView.translatesAutoresizingMaskIntoConstraints = NO;
    self.boardView.delegate = self;
    [root addSubview:self.boardView];
    self.window.initialFirstResponder = self.boardView;

    /* Bottom Statusbar */
    NSView *bottomBar = [[NSView alloc] initWithFrame:NSZeroRect];
    bottomBar.translatesAutoresizingMaskIntoConstraints = NO;
    bottomBar.wantsLayer = YES;
    bottomBar.layer.backgroundColor = [NSColor colorWithSRGBRed:0.05 green:0.13 blue:0.09 alpha:0.96].CGColor;
    [root addSubview:bottomBar];

    self.statusLabel = [self makeHUDLabel:@"" size:12.0 weight:NSFontWeightRegular];
    self.statusLabel.textColor = [NSColor colorWithWhite:0.92 alpha:0.90];
    [self.statusLabel setAccessibilityLabel:@"Game status message"];
    self.seedLabel = [self makeHUDLabel:@"Seed #1" size:12.0 weight:NSFontWeightRegular];
    self.seedLabel.textColor = [NSColor colorWithWhite:0.85 alpha:0.78];
    self.seedLabel.alignment = NSTextAlignmentRight;
    [self.seedLabel setAccessibilityLabel:@"Current deal seed"];
    self.statusLabel.translatesAutoresizingMaskIntoConstraints = NO;
    self.seedLabel.translatesAutoresizingMaskIntoConstraints = NO;
    [bottomBar addSubview:self.statusLabel];
    [bottomBar addSubview:self.seedLabel];

    /* Win / Game Over Overlay Banner */
    self.bannerView = [[NSView alloc] initWithFrame:NSZeroRect];
    self.bannerView.translatesAutoresizingMaskIntoConstraints = NO;
    self.bannerView.wantsLayer = YES;
    self.bannerView.layer.backgroundColor = [NSColor colorWithSRGBRed:0.06 green:0.14 blue:0.10 alpha:0.94].CGColor;
    self.bannerView.layer.cornerRadius = 14.0;
    self.bannerView.layer.borderWidth = 1.5;
    self.bannerView.layer.borderColor = [NSColor colorWithSRGBRed:0.85 green:0.74 blue:0.42 alpha:0.70].CGColor;
    self.bannerView.hidden = YES;
    [self.bannerView setAccessibilityElement:YES];
    [self.bannerView setAccessibilityRole:NSAccessibilityGroupRole];
    [self.bannerView setAccessibilityLabel:@"Game outcome banner"];
    [root addSubview:self.bannerView];

    self.bannerTitleLabel = [self makeHUDLabel:@"You Won!" size:24.0 weight:NSFontWeightBold];
    self.bannerTitleLabel.alignment = NSTextAlignmentCenter;
    self.bannerSubtitleLabel = [self makeHUDLabel:@"Congratulations!" size:13.0 weight:NSFontWeightRegular];
    self.bannerSubtitleLabel.alignment = NSTextAlignmentCenter;
    self.bannerSubtitleLabel.textColor = [NSColor colorWithWhite:0.92 alpha:0.92];
    self.bannerSubtitleLabel.maximumNumberOfLines = 2;
    self.bannerSubtitleLabel.lineBreakMode = NSLineBreakByWordWrapping;

    NSButton *bannerNew = [self makeHUDButton:@"New Deal" action:@selector(newDeal:) a11y:@"Start a new deal"];
    NSButton *bannerRestart = [self makeHUDButton:@"Restart" action:@selector(restartDeal:) a11y:@"Restart current deal"];
    self.bannerUndoButton = [self makeHUDButton:@"Undo" action:@selector(undoAction:) a11y:@"Undo final move"];

    for (NSView *v in @[self.bannerTitleLabel, self.bannerSubtitleLabel,
                        bannerNew, bannerRestart, self.bannerUndoButton]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [self.bannerView addSubview:v];
    }

    [NSLayoutConstraint activateConstraints:@[
        [topBar.topAnchor constraintEqualToAnchor:root.topAnchor],
        [topBar.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
        [topBar.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
        [topBar.heightAnchor constraintEqualToConstant:44.0],

        [self.titleLabel.leadingAnchor constraintEqualToAnchor:topBar.leadingAnchor constant:14.0],
        [self.titleLabel.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],

        [self.btnGames.leadingAnchor constraintEqualToAnchor:self.titleLabel.trailingAnchor constant:14.0],
        [self.btnGames.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.btnNew.leadingAnchor constraintEqualToAnchor:self.btnGames.trailingAnchor constant:6.0],
        [self.btnNew.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.btnRestart.leadingAnchor constraintEqualToAnchor:self.btnNew.trailingAnchor constant:6.0],
        [self.btnRestart.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.btnDeal.leadingAnchor constraintEqualToAnchor:self.btnRestart.trailingAnchor constant:6.0],
        [self.btnDeal.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.btnUndo.leadingAnchor constraintEqualToAnchor:self.btnDeal.trailingAnchor constant:6.0],
        [self.btnUndo.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.btnRedo.leadingAnchor constraintEqualToAnchor:self.btnUndo.trailingAnchor constant:6.0],
        [self.btnRedo.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.btnHint.leadingAnchor constraintEqualToAnchor:self.btnRedo.trailingAnchor constant:6.0],
        [self.btnHint.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],

        [self.timerLabel.trailingAnchor constraintEqualToAnchor:topBar.trailingAnchor constant:-14.0],
        [self.timerLabel.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],
        [self.scoreLabel.trailingAnchor constraintEqualToAnchor:self.timerLabel.leadingAnchor constant:-14.0],
        [self.scoreLabel.centerYAnchor constraintEqualToAnchor:topBar.centerYAnchor],

        [bottomBar.bottomAnchor constraintEqualToAnchor:root.bottomAnchor],
        [bottomBar.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
        [bottomBar.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
        [bottomBar.heightAnchor constraintEqualToConstant:28.0],

        [self.statusLabel.leadingAnchor constraintEqualToAnchor:bottomBar.leadingAnchor constant:14.0],
        [self.statusLabel.centerYAnchor constraintEqualToAnchor:bottomBar.centerYAnchor],
        [self.seedLabel.trailingAnchor constraintEqualToAnchor:bottomBar.trailingAnchor constant:-14.0],
        [self.seedLabel.centerYAnchor constraintEqualToAnchor:bottomBar.centerYAnchor],
        [self.statusLabel.trailingAnchor constraintLessThanOrEqualToAnchor:self.seedLabel.leadingAnchor constant:-12.0],

        [self.boardView.topAnchor constraintEqualToAnchor:topBar.bottomAnchor],
        [self.boardView.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
        [self.boardView.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
        [self.boardView.bottomAnchor constraintEqualToAnchor:bottomBar.topAnchor],

        [self.bannerView.centerXAnchor constraintEqualToAnchor:self.boardView.centerXAnchor],
        [self.bannerView.centerYAnchor constraintEqualToAnchor:self.boardView.centerYAnchor],
        [self.bannerView.widthAnchor constraintEqualToConstant:400.0],
        [self.bannerView.heightAnchor constraintEqualToConstant:168.0],

        [self.bannerTitleLabel.topAnchor constraintEqualToAnchor:self.bannerView.topAnchor constant:18.0],
        [self.bannerTitleLabel.centerXAnchor constraintEqualToAnchor:self.bannerView.centerXAnchor],
        [self.bannerSubtitleLabel.topAnchor constraintEqualToAnchor:self.bannerTitleLabel.bottomAnchor constant:8.0],
        [self.bannerSubtitleLabel.leadingAnchor constraintEqualToAnchor:self.bannerView.leadingAnchor constant:18.0],
        [self.bannerSubtitleLabel.trailingAnchor constraintEqualToAnchor:self.bannerView.trailingAnchor constant:-18.0],

        [bannerRestart.bottomAnchor constraintEqualToAnchor:self.bannerView.bottomAnchor constant:-18.0],
        [bannerRestart.centerXAnchor constraintEqualToAnchor:self.bannerView.centerXAnchor],
        [bannerNew.centerYAnchor constraintEqualToAnchor:bannerRestart.centerYAnchor],
        [bannerNew.trailingAnchor constraintEqualToAnchor:bannerRestart.leadingAnchor constant:-10.0],
        [self.bannerUndoButton.centerYAnchor constraintEqualToAnchor:bannerRestart.centerYAnchor],
        [self.bannerUndoButton.leadingAnchor constraintEqualToAnchor:bannerRestart.trailingAnchor constant:10.0],
    ]];
}

- (NSTextField *)makeHUDLabel:(NSString *)text size:(CGFloat)size weight:(NSFontWeight)weight {
    NSTextField *tf = [NSTextField labelWithString:text];
    tf.font = [NSFont systemFontOfSize:size weight:weight];
    tf.textColor = [NSColor whiteColor];
    tf.lineBreakMode = NSLineBreakByTruncatingTail;
    return tf;
}

- (NSButton *)makeHUDButton:(NSString *)title action:(SEL)action a11y:(NSString *)a11yLabel {
    NSButton *btn = [NSButton buttonWithTitle:title target:self action:action];
    btn.bezelStyle = NSBezelStyleRounded;
    btn.controlSize = NSControlSizeSmall;
    [btn setAccessibilityLabel:a11yLabel];
    return btn;
}

- (uint64_t)randomSeed {
    uint64_t hi = (uint64_t)arc4random();
    uint64_t lo = (uint64_t)arc4random();
    uint64_t s = (hi << 32) | lo;
    return s == 0 ? 1ULL : s;
}

- (void)invalidateDelayedTimer {
    if (self.delayedCallTimer) {
        [self.delayedCallTimer invalidate];
        self.delayedCallTimer = nil;
    }
}

- (void)ensureClockTimer {
    if (!self.clockTimer) {
        __weak BSGameController *weakSelf = self;
        self.clockTimer = [NSTimer scheduledTimerWithTimeInterval:0.5
                                                          repeats:YES
                                                            block:^(NSTimer * _Nonnull t) {
            (void)t;
            BSGameController *strong = weakSelf;
            if (!strong || !strong->_engine) return;
            [strong updateTimerDisplay];
        }];
    }
    [self updateTimerDisplay];
}

- (void)updateTimerDisplay {
    self.timerLabel.stringValue = [self.statsStore formattedCurrentElapsedTime];
}

- (BOOL)loadGame:(NSString *)gameID seed:(uint64_t)seed {
    if (!_engine || gameID.length == 0) return NO;

    [self.boardView cancelActiveGesture];
    [self.boardView clearKeyboardFocus];
    [self invalidateDelayedTimer];
    self.dealGen += 1;

    bs_status_t st = bs_engine_load_game(_engine, gameID.UTF8String);
    if (st != BS_OK) {
        return NO;
    }

    uint64_t useSeed = seed != 0 ? seed : [self randomSeed];
    st = bs_engine_new_game(_engine, useSeed);
    if (st != BS_OK) {
        return NO;
    }

    self.currentGameID = gameID;
    self.currentSeed = useSeed;
    self.transientHintText = nil;

    [self.statsStore beginDealForGame:gameID];
    [self.statsStore recordRecentGame:gameID];
    [self.statsStore setSavedLastGameID:gameID];

    [self ensureClockTimer];
    [self rebuildDynamicMenus];
    [self refreshAfterEngineAction:NO];
    [self.window makeFirstResponder:self.boardView];
    return YES;
}

- (void)newDealWithSeed:(uint64_t)seed {
    if (!_engine) return;
    [self.boardView cancelActiveGesture];
    [self invalidateDelayedTimer];
    self.dealGen += 1;

    uint64_t useSeed = seed != 0 ? seed : [self randomSeed];
    if (bs_engine_new_game(_engine, useSeed) != BS_OK) {
        return;
    }

    self.currentSeed = useSeed;
    self.transientHintText = nil;
    [self.statsStore beginDealForGame:self.currentGameID];

    [self ensureClockTimer];
    [self rebuildDynamicMenus];
    [self refreshAfterEngineAction:NO];
}

- (void)newDeal:(nullable id)sender {
    (void)sender;
    [self newDealWithSeed:0];
}

- (void)promptSeededDeal:(nullable id)sender {
    (void)sender;
    [self.boardView cancelActiveGesture];
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = @"New Seeded Deal";
    alert.informativeText = @"Enter a positive integer seed for a reproducible deal:";
    [alert addButtonWithTitle:@"Deal"];
    [alert addButtonWithTitle:@"Cancel"];

    NSTextField *input = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 220, 24)];
    input.stringValue = [NSString stringWithFormat:@"%llu", (unsigned long long)self.currentSeed];
    alert.accessoryView = input;

    if ([alert runModal] == NSAlertFirstButtonReturn) {
        unsigned long long val = strtoull(input.stringValue.UTF8String, NULL, 10);
        if (val > 0) {
            [self newDealWithSeed:(uint64_t)val];
        }
    }
}

- (void)restartDeal:(nullable id)sender {
    (void)sender;
    if (!_engine) return;
    [self.boardView cancelActiveGesture];
    [self invalidateDelayedTimer];
    self.dealGen += 1;

    if (bs_engine_restart_game(_engine) != BS_OK) {
        return;
    }

    self.transientHintText = nil;
    /* Intentionally preserve statsStore.scoredDealId & monotonic elapsed clock across Restart! */
    [self ensureClockTimer];
    [self refreshAfterEngineAction:NO];
}

- (void)dealAction:(nullable id)sender {
    (void)sender;
    if (!_engine || [self isBoardInteractionBlocked]) return;
    [self.boardView cancelActiveGesture];
    self.transientHintText = nil;
    BOOL wasWon = self.statsStore.dealWon;
    bs_status_t st = bs_engine_deal(_engine);
    if (st == BS_OK) {
        [self.statsStore recordAcceptedMove];
    }
    [self refreshAfterEngineAction:NO];
    if (st == BS_OK) {
        if (!wasWon && bs_engine_get_state(_engine) == BS_STATE_WON) {
            [self.soundEngine playCue:BSSoundCueWin];
        } else {
            [self.soundEngine playCue:BSSoundCueDeal];
        }
    } else if (st == BS_REJECTED) {
        [self.soundEngine playCue:BSSoundCueRejected];
    }
}

- (void)undoAction:(nullable id)sender {
    (void)sender;
    if (!_engine) return;
    [self.boardView cancelActiveGesture];
    [self invalidateDelayedTimer];
    self.dealGen += 1;
    self.transientHintText = nil;
    (void)bs_engine_undo(_engine);
    [self refreshAfterEngineAction:NO];
}

- (void)redoAction:(nullable id)sender {
    (void)sender;
    if (!_engine || [self isBoardInteractionBlocked]) return;
    [self.boardView cancelActiveGesture];
    self.transientHintText = nil;
    (void)bs_engine_redo(_engine);
    [self refreshAfterEngineAction:NO];
}

- (void)hintAction:(nullable id)sender {
    (void)sender;
    if (!_engine || [self isBoardInteractionBlocked]) return;
    char *hintStr = NULL;
    bs_status_t st = bs_engine_get_hint(_engine, &hintStr);
    if (st == BS_OK && hintStr != NULL) {
        self.transientHintText = [NSString stringWithUTF8String:hintStr];
        bs_free(hintStr);
    } else {
        self.transientHintText = @"No hint available.";
    }
    [self refreshAfterEngineAction:YES];
}

- (BSGamePickerController *)ensurePickerController {
    if (!self.pickerController) {
        self.pickerController = [[BSGamePickerController alloc] initWithStatsStore:self.statsStore
                                                                       currentGame:self.currentGameID];
        __weak BSGameController *weakSelf = self;
        self.pickerController.onSelectGame = ^(NSString * _Nonnull selectedGame) {
            [weakSelf loadGame:selectedGame seed:0];
        };
        self.pickerController.onToggleFavorite = ^(NSString * _Nonnull gameID) {
            BSGameController *strong = weakSelf;
            if (!strong) return;
            [strong.statsStore toggleFavoriteForGame:gameID];
            [strong.pickerController reloadWithStatsStore:strong.statsStore currentGame:strong.currentGameID];
            [strong rebuildDynamicMenus];
        };
    } else {
        [self.pickerController reloadWithStatsStore:self.statsStore currentGame:self.currentGameID];
    }
    return self.pickerController;
}

- (void)showGamePicker:(nullable id)sender {
    (void)sender;
    BSGamePickerController *picker = [self ensurePickerController];
    [picker showWindow:nil];
    [picker.window makeKeyAndOrderFront:nil];
}

- (BSStatsWindowController *)ensureStatsWindowController {
    if (!self.statsWindowController) {
        self.statsWindowController = [[BSStatsWindowController alloc] initWithStatsStore:self.statsStore
                                                                             currentGame:self.currentGameID];
        __weak BSGameController *weakSelf = self;
        self.statsWindowController.onResetCurrentGame = ^(NSString * _Nonnull gameID) {
            BSGameController *strong = weakSelf;
            if (!strong) return;
            BOOL won = (strong->_engine && bs_engine_get_state(strong->_engine) == BS_STATE_WON);
            [strong.statsStore resetStatsForGame:gameID currentlyWon:won];
            [strong refreshOpenPanels];
        };
        self.statsWindowController.onResetAllStats = ^{
            BSGameController *strong = weakSelf;
            if (!strong) return;
            BOOL won = (strong->_engine && bs_engine_get_state(strong->_engine) == BS_STATE_WON);
            [strong.statsStore resetAllStatsWithCurrentlyWon:won];
            [strong refreshOpenPanels];
        };
    } else {
        [self.statsWindowController reloadWithStatsStore:self.statsStore currentGame:self.currentGameID];
    }
    return self.statsWindowController;
}

- (void)showStatistics:(nullable id)sender {
    (void)sender;
    BSStatsWindowController *sc = [self ensureStatsWindowController];
    [sc showWindow:nil];
    [sc.window makeKeyAndOrderFront:nil];
}

- (void)refreshOpenPanels {
    if (self.statsWindowController) {
        [self.statsWindowController reloadWithStatsStore:self.statsStore currentGame:self.currentGameID];
    }
    if (self.pickerController) {
        [self.pickerController reloadWithStatsStore:self.statsStore currentGame:self.currentGameID];
    }
}

- (void)toggleFavoriteAction:(nullable id)sender {
    (void)sender;
    if (self.currentGameID.length == 0) return;
    [self.statsStore toggleFavoriteForGame:self.currentGameID];
    [self rebuildDynamicMenus];
    [self refreshOpenPanels];
}

- (void)toggleSoundEffectsAction:(nullable id)sender {
    (void)sender;
    BOOL next = !self.soundEngine.enabled;
    self.soundEngine.enabled = next;
    self.statsStore.soundEffectsEnabled = next;
    if (!next) {
        [self.soundEngine stopActiveSound];
    }
    [self rebuildDynamicMenus];
}

- (void)switchToGameFromMenu:(NSMenuItem *)sender {
    NSString *gid = sender.representedObject;
    if ([gid isKindOfClass:[NSString class]] && gid.length > 0) {
        [self loadGame:gid seed:0];
    }
}

- (void)toggleOptionFromMenu:(NSMenuItem *)sender {
    uint32_t bit = (uint32_t)sender.tag;
    if (bit != 0) {
        [self toggleOptionBit:bit];
    }
}

- (BOOL)toggleOptionBit:(uint32_t)bit {
    if (!_engine || bit == 0) return NO;

    bs_option_t *opts = NULL;
    size_t count = 0;
    if (bs_engine_get_options(_engine, &opts, &count) != BS_OK) {
        return NO;
    }

    uint32_t mask = 0;
    uint32_t value = 0;
    BOOL found = NO;
    BOOL alreadySetRadio = NO;
    for (size_t i = 0; i < count; ++i) {
        if (opts[i].bit == bit) {
            found = YES;
            if (opts[i].type == BS_OPTION_RADIO && opts[i].set) {
                alreadySetRadio = YES;
                break;
            }
            mask = bit;
            if (opts[i].type == BS_OPTION_RADIO) {
                value = bit;
            } else {
                value = opts[i].set ? 0u : bit;
            }
            break;
        }
    }
    bs_options_free(opts, count);
    if (!found || alreadySetRadio) return NO;

    if (!self.headlessTestMode && bs_engine_get_state(_engine) == BS_STATE_RUNNING) {
        [self.boardView cancelActiveGesture];
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"Change Game Option?";
        alert.informativeText = @"Changing game options starts a new deal.";
        [alert addButtonWithTitle:@"Start New Deal"];
        [alert addButtonWithTitle:@"Cancel"];
        if ([alert runModal] != NSAlertFirstButtonReturn) {
            return NO;
        }
    }

    uint32_t newVal = 0;
    if (bs_engine_change_options(_engine, mask, value, &newVal) != BS_OK) {
        return NO;
    }

    [self newDealWithSeed:0];
    return YES;
}

- (BOOL)toggleOptionMatchingSubstring:(NSString *)substring {
    if (!_engine || substring.length == 0) return NO;
    bs_option_t *opts = NULL;
    size_t count = 0;
    if (bs_engine_get_options(_engine, &opts, &count) != BS_OK) {
        return NO;
    }
    uint32_t bit = 0;
    for (size_t i = 0; i < count; ++i) {
        if (opts[i].display_name) {
            NSString *dn = [NSString stringWithUTF8String:opts[i].display_name];
            if ([dn rangeOfString:substring options:NSCaseInsensitiveSearch].location != NSNotFound) {
                bit = opts[i].bit;
                break;
            }
        }
    }
    bs_options_free(opts, count);
    if (bit == 0) return NO;
    return [self toggleOptionBit:bit];
}

- (BOOL)selectDeckByName:(NSString *)deckName {
    if (deckName.length == 0) return NO;
    if (![self.deckCache loadDeck:deckName error:nil]) {
        return NO;
    }
    [self.boardView cancelActiveGesture];
    [self rebuildDynamicMenus];
    [self.statsStore setSavedActiveDeckName:deckName];
    return YES;
}

- (void)selectDeckAction:(NSMenuItem *)sender {
    NSString *deckName = sender.representedObject;
    if ([deckName isKindOfClass:[NSString class]]) {
        [self selectDeckByName:deckName];
    }
}

- (void)selectFeltThemeAction:(NSMenuItem *)sender {
    BSFeltTheme theme = (BSFeltTheme)sender.tag;
    self.boardView.feltTheme = theme;
    [self.boardView setNeedsDisplay:YES];
    [self rebuildDynamicMenus];
    [self.statsStore setSavedFeltTheme:(NSInteger)theme];
}

- (void)scheduleDelayedTimerForGen:(uint64_t)gen {
    [self invalidateDelayedTimer];
    __weak BSGameController *weakSelf = self;
    self.delayedCallTimer = [NSTimer scheduledTimerWithTimeInterval:0.06
                                                            repeats:NO
                                                              block:^(NSTimer * _Nonnull t) {
        (void)t;
        BSGameController *strong = weakSelf;
        if (!strong || !strong->_engine) return;
        strong.delayedCallTimer = nil;
        if (gen != strong.dealGen) return;
        if (bs_engine_has_delayed_call(strong->_engine)) {
            [strong.boardView clearKeyboardPickup];
            BOOL wasWon = strong.statsStore.dealWon;
            (void)bs_engine_run_delayed_call(strong->_engine);
            [strong refreshAfterEngineAction:NO];
            if (!wasWon && bs_engine_get_state(strong->_engine) == BS_STATE_WON) {
                [strong.soundEngine playCue:BSSoundCueWin];
            }
        }
    }];
}

- (void)refreshAfterEngineAction:(BOOL)preserveTransientHint {
    if (!_engine) return;
    if (!preserveTransientHint) {
        self.transientHintText = nil;
    }

    [self.boardView reloadLayoutAndDisplay];

    char dispBuf[128] = {0};
    bs_catalog_format_display_name(self.currentGameID.UTF8String, dispBuf, sizeof(dispBuf));
    NSString *displayTitle = [NSString stringWithUTF8String:dispBuf];
    self.titleLabel.stringValue = displayTitle;
    self.window.title = [NSString stringWithFormat:@"BetterSolitaire — %@", displayTitle];

    uint32_t feats = bs_engine_get_features(_engine);
    BOOL scoreHidden = (feats & BS_FEATURE_SCORE_HIDDEN) != 0;
    NSString *scoreStr = nil;
    if (scoreHidden) {
        self.scoreLabel.hidden = YES;
    } else {
        self.scoreLabel.hidden = NO;
        const char *sc = bs_engine_get_score(_engine);
        scoreStr = sc ? [NSString stringWithUTF8String:sc] : @"0";
        self.scoreLabel.stringValue = [NSString stringWithFormat:@"Score: %@", scoreStr];
    }

    if (self.transientHintText.length > 0) {
        self.statusLabel.stringValue = [NSString stringWithFormat:@"Hint: %@", self.transientHintText];
    } else {
        const char *sb = bs_engine_get_statusbar(_engine);
        self.statusLabel.stringValue = (sb && sb[0] != '\0') ? [NSString stringWithUTF8String:sb] : @"";
    }
    self.seedLabel.stringValue = [NSString stringWithFormat:@"Seed #%llu", (unsigned long long)self.currentSeed];

    BOOL autoplay = bs_engine_has_delayed_call(_engine);
    bs_game_state_t state = bs_engine_get_state(_engine);

    self.btnDeal.enabled = !autoplay && [self canPerformDeal];
    self.btnUndo.enabled = [self canPerformUndo];
    self.btnRedo.enabled = !autoplay && [self canPerformRedo];
    self.btnHint.enabled = !autoplay && (state == BS_STATE_BEGIN || state == BS_STATE_RUNNING);

    if (state == BS_STATE_WON) {
        [self.statsStore recordWinWithScoreText:scoreStr scoreHidden:scoreHidden];
        [self updateTimerDisplay];
        NSString *timeStr = [self.statsStore formattedCurrentElapsedTime];
        NSMutableString *sub = [NSMutableString stringWithFormat:@"%@ • Time: %@", displayTitle, timeStr];
        if (!scoreHidden && scoreStr.length > 0) {
            [sub appendFormat:@" • Score: %@", scoreStr];
        }
        if (self.statsStore.isNewBestTimeForDeal) {
            [sub appendString:@"\n★ New Best Time!"];
        }
        self.bannerTitleLabel.stringValue = @"You Won!";
        self.bannerSubtitleLabel.stringValue = sub;
        self.bannerUndoButton.enabled = [self canPerformUndo];
        self.bannerView.hidden = NO;
    } else if (state == BS_STATE_OVER) {
        [self updateTimerDisplay];
        self.bannerTitleLabel.stringValue = @"No More Moves";
        self.bannerSubtitleLabel.stringValue = @"Try Undo, Restart, or a New Deal.";
        self.bannerUndoButton.enabled = [self canPerformUndo];
        self.bannerView.hidden = NO;
    } else {
        [self updateTimerDisplay];
        self.bannerView.hidden = YES;
    }

    [self refreshOpenPanels];

    if (autoplay) {
        if (!self.delayedCallTimer) {
            [self scheduleDelayedTimerForGen:self.dealGen];
        }
    } else {
        [self invalidateDelayedTimer];
    }
}

- (void)rebuildDynamicMenus {
    if (self.optionsMenu && _engine) {
        [self.optionsMenu removeAllItems];
        bs_option_t *opts = NULL;
        size_t count = 0;
        if (bs_engine_get_options(_engine, &opts, &count) == BS_OK && count > 0) {
            uint32_t prevGroup = 0;
            bs_option_type_t prevType = opts[0].type;
            for (size_t i = 0; i < count; ++i) {
                if (i > 0 && (opts[i].type != prevType || opts[i].group_id != prevGroup)) {
                    [self.optionsMenu addItem:[NSMenuItem separatorItem]];
                }
                NSString *title = opts[i].display_name ? [NSString stringWithUTF8String:opts[i].display_name] : @"Option";
                NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title
                                                              action:@selector(toggleOptionFromMenu:)
                                                       keyEquivalent:@""];
                item.target = self;
                item.tag = (NSInteger)opts[i].bit;
                item.state = opts[i].set ? NSControlStateValueOn : NSControlStateValueOff;
                [self.optionsMenu addItem:item];
                prevGroup = opts[i].group_id;
                prevType = opts[i].type;
            }
            bs_options_free(opts, count);
        } else {
            if (opts) bs_options_free(opts, count);
            NSMenuItem *none = [[NSMenuItem alloc] initWithTitle:@"No Options for This Game" action:nil keyEquivalent:@""];
            none.enabled = NO;
            [self.optionsMenu addItem:none];
        }
    }

    if (self.recentsMenu) {
        [self.recentsMenu removeAllItems];
        NSArray<NSString *> *recents = [self.statsStore recentGameIDs];
        if (recents.count == 0) {
            NSMenuItem *empty = [[NSMenuItem alloc] initWithTitle:@"No Recent Games" action:nil keyEquivalent:@""];
            empty.enabled = NO;
            [self.recentsMenu addItem:empty];
        } else {
            NSUInteger limit = MIN((NSUInteger)8, recents.count);
            for (NSUInteger i = 0; i < limit; ++i) {
                NSString *gid = recents[i];
                char buf[128] = {0};
                bs_catalog_format_display_name(gid.UTF8String, buf, sizeof(buf));
                NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:[NSString stringWithUTF8String:buf]
                                                              action:@selector(switchToGameFromMenu:)
                                                       keyEquivalent:@""];
                item.target = self;
                item.representedObject = gid;
                item.state = [gid isEqualToString:self.currentGameID] ? NSControlStateValueOn : NSControlStateValueOff;
                [self.recentsMenu addItem:item];
            }
        }
    }

    if (self.decksMenu) {
        for (NSMenuItem *item in self.decksMenu.itemArray) {
            NSString *dn = item.representedObject;
            item.state = ([dn isKindOfClass:[NSString class]] && [dn isEqualToString:self.deckCache.activeDeckName])
                ? NSControlStateValueOn : NSControlStateValueOff;
        }
    }

    if (self.themesMenu) {
        for (NSMenuItem *item in self.themesMenu.itemArray) {
            item.state = (item.tag == (NSInteger)self.boardView.feltTheme)
                ? NSControlStateValueOn : NSControlStateValueOff;
        }
    }

    if (self.soundMenuItem) {
        self.soundMenuItem.state = self.soundEngine.enabled ? NSControlStateValueOn : NSControlStateValueOff;
    }

    if (self.favoriteMenuItem) {
        BOOL isFav = [self.statsStore isFavoriteGame:self.currentGameID];
        self.favoriteMenuItem.state = isFav ? NSControlStateValueOn : NSControlStateValueOff;
        self.favoriteMenuItem.title = isFav ? @"Remove from Favorites" : @"Add to Favorites";
    }
}

#pragma mark - NSMenuItemValidation

- (BOOL)validateMenuItem:(NSMenuItem *)menuItem {
    if (!_engine) return NO;
    SEL action = menuItem.action;
    BOOL autoplay = bs_engine_has_delayed_call(_engine);
    bs_game_state_t state = bs_engine_get_state(_engine);

    if (action == @selector(dealAction:)) {
        return !autoplay && [self canPerformDeal];
    }
    if (action == @selector(undoAction:)) {
        return [self canPerformUndo];
    }
    if (action == @selector(redoAction:)) {
        return !autoplay && [self canPerformRedo];
    }
    if (action == @selector(hintAction:)) {
        return !autoplay && (state == BS_STATE_BEGIN || state == BS_STATE_RUNNING);
    }
    if (action == @selector(restartDeal:)) {
        return state >= BS_STATE_BEGIN;
    }
    if (action == @selector(toggleSoundEffectsAction:)) {
        menuItem.state = self.soundEngine.enabled ? NSControlStateValueOn : NSControlStateValueOff;
        return YES;
    }
    if (action == @selector(toggleFavoriteAction:)) {
        BOOL isFav = [self.statsStore isFavoriteGame:self.currentGameID];
        menuItem.state = isFav ? NSControlStateValueOn : NSControlStateValueOff;
        return YES;
    }
    return YES;
}

#pragma mark - BSBoardControllerDelegate

- (nullable const bs_engine_t *)engineForBoardView {
    return _engine;
}

- (BOOL)isBoardInteractionBlocked {
    if (!_engine) return YES;
    if (bs_engine_has_delayed_call(_engine)) return YES;
    bs_game_state_t st = bs_engine_get_state(_engine);
    return (st != BS_STATE_BEGIN && st != BS_STATE_RUNNING);
}

- (BOOL)boardViewQueryDragValidForSlot:(int)slotID cardCount:(size_t)cardCount {
    if (!_engine) return NO;
    bool valid = false;
    (void)bs_engine_drag_valid(_engine, slotID, cardCount, &valid);
    /* Refresh HUD in case button-pressed updated the statusbar (e.g. Spider). */
    [self refreshAfterEngineAction:NO];
    return valid ? YES : NO;
}

- (BOOL)boardViewQueryDropValidFromSlot:(int)srcSlotID toSlot:(int)dstSlotID cardCount:(size_t)cardCount {
    if (!_engine) return NO;
    bool valid = false;
    (void)bs_engine_drop_valid(_engine, srcSlotID, dstSlotID, cardCount, &valid);
    return valid ? YES : NO;
}

- (bs_status_t)boardViewDidMoveFromSlot:(int)srcSlotID toSlot:(int)dstSlotID cardCount:(size_t)cardCount {
    if (!_engine) return BS_ERR_INVALID_ARG;
    [self.boardView clearKeyboardPickup];
    self.transientHintText = nil;
    BOOL wasWon = self.statsStore.dealWon;
    bs_status_t st = bs_engine_move_cards(_engine, srcSlotID, dstSlotID, cardCount);
    if (st == BS_OK) {
        [self.statsStore recordAcceptedMove];
    }
    [self refreshAfterEngineAction:NO];
    if (st == BS_OK) {
        if (!wasWon && bs_engine_get_state(_engine) == BS_STATE_WON) {
            [self.soundEngine playCue:BSSoundCueWin];
        } else {
            [self.soundEngine playCue:BSSoundCueMove];
        }
    } else if (st == BS_REJECTED) {
        [self.soundEngine playCue:BSSoundCueRejected];
    }
    return st;
}

- (void)boardViewDidClickSlot:(int)slotID {
    if (!_engine) return;
    [self.boardView clearKeyboardPickup];
    self.transientHintText = nil;
    BOOL wasWon = self.statsStore.dealWon;
    bs_status_t st = bs_engine_click(_engine, slotID);
    if (st == BS_OK) {
        [self.statsStore recordAcceptedMove];
    }
    [self refreshAfterEngineAction:NO];
    if (st == BS_OK) {
        if (!wasWon && bs_engine_get_state(_engine) == BS_STATE_WON) {
            [self.soundEngine playCue:BSSoundCueWin];
        } else {
            [self.soundEngine playCue:BSSoundCueMove];
        }
    } else if (st == BS_REJECTED) {
        [self.soundEngine playCue:BSSoundCueRejected];
    }
}

- (void)boardViewDidDoubleClickSlot:(int)slotID {
    if (!_engine) return;
    [self.boardView clearKeyboardPickup];
    self.transientHintText = nil;
    BOOL wasWon = self.statsStore.dealWon;
    bs_status_t st = bs_engine_double_click(_engine, slotID);
    if (st == BS_OK) {
        [self.statsStore recordAcceptedMove];
    }
    [self refreshAfterEngineAction:NO];
    if (st == BS_OK) {
        if (!wasWon && bs_engine_get_state(_engine) == BS_STATE_WON) {
            [self.soundEngine playCue:BSSoundCueWin];
        } else {
            [self.soundEngine playCue:BSSoundCueMove];
        }
    } else if (st == BS_REJECTED) {
        [self.soundEngine playCue:BSSoundCueRejected];
    }
}

#pragma mark - Observable State Helpers

- (nullable const bs_engine_t *)engineHandle {
    return _engine;
}

- (NSString *)currentScoreText {
    return self.scoreLabel.stringValue ?: @"";
}

- (NSString *)currentStatusText {
    return self.statusLabel.stringValue ?: @"";
}

- (NSString *)currentTimerText {
    return self.timerLabel.stringValue ?: @"";
}

- (BOOL)isScoreHidden {
    return self.scoreLabel.hidden;
}

- (BOOL)isBannerVisible {
    return !self.bannerView.hidden;
}

- (NSString *)bannerTitleText {
    return self.bannerTitleLabel.stringValue ?: @"";
}

- (NSString *)bannerSubtitleText {
    return self.bannerSubtitleLabel.stringValue ?: @"";
}

- (BOOL)canPerformDeal {
    if (!_engine) return NO;
    return (bs_engine_get_features(_engine) & BS_FEATURE_DEALABLE) != 0 && bs_engine_can_deal(_engine);
}

- (BOOL)canPerformUndo {
    return _engine ? (bs_engine_can_undo(_engine) ? YES : NO) : NO;
}

- (BOOL)canPerformRedo {
    return _engine ? (bs_engine_can_redo(_engine) ? YES : NO) : NO;
}

- (NSDictionary<NSString *, NSDictionary *> *)gameStatsSnapshot {
    return [self.statsStore statsDictionarySnapshot];
}

@end
