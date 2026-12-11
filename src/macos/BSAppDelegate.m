#import "BSAppDelegate.h"
#include "bs_catalog.h"
#include "bs_layout.h"

#include <math.h>

@interface BSAppDelegate ()
@property (nonatomic, strong) NSMenuItem *dealMenuItem;
@property (nonatomic, strong) NSMenuItem *undoMenuItem;
@property (nonatomic, strong) NSMenuItem *redoMenuItem;
@end

@implementation BSAppDelegate

- (nullable NSString *)resolveGamesDirectoryForInteractiveLaunch {
    NSString *bundled = [BSDeckCache bundledGamesDirectory];
    if (bundled) return bundled;

    NSString *cwdCand = [[[NSFileManager defaultManager] currentDirectoryPath]
        stringByAppendingPathComponent:@"upstream/aisleriot/games"];
    if ([[NSFileManager defaultManager] fileExistsAtPath:[cwdCand stringByAppendingPathComponent:@"api.scm"]]) {
        return cwdCand;
    }
    return nil;
}

- (void)buildMainMenuForController:(BSGameController *)ctrl {
    NSMenu *menubar = [[NSMenu alloc] init];
    [NSApp setMainMenu:menubar];

    /* App Menu */
    NSMenuItem *appItem = [[NSMenuItem alloc] init];
    [menubar addItem:appItem];
    NSMenu *appMenu = [[NSMenu alloc] init];
    appItem.submenu = appMenu;

    [appMenu addItemWithTitle:@"About BetterSolitaire" action:@selector(showAboutPanel:) keyEquivalent:@""].target = self;
    [appMenu addItem:[NSMenuItem separatorItem]];
    NSMenuItem *quitItem = [appMenu addItemWithTitle:@"Quit BetterSolitaire" action:@selector(terminate:) keyEquivalent:@"q"];
    quitItem.target = NSApp;

    /* Game Menu */
    NSMenuItem *gameItem = [[NSMenuItem alloc] init];
    [menubar addItem:gameItem];
    NSMenu *gameMenu = [[NSMenu alloc] initWithTitle:@"Game"];
    gameItem.submenu = gameMenu;

    [gameMenu addItemWithTitle:@"New Deal" action:@selector(newDeal:) keyEquivalent:@"n"].target = ctrl;
    [gameMenu addItemWithTitle:@"Restart Deal" action:@selector(restartDeal:) keyEquivalent:@"r"].target = ctrl;
    NSMenuItem *seedItem = [gameMenu addItemWithTitle:@"New Seeded Deal…" action:@selector(promptSeededDeal:) keyEquivalent:@"N"];
    seedItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    seedItem.target = ctrl;

    [gameMenu addItem:[NSMenuItem separatorItem]];
    [gameMenu addItemWithTitle:@"Select Game…" action:@selector(showGamePicker:) keyEquivalent:@"g"].target = ctrl;

    ctrl.favoriteMenuItem = [gameMenu addItemWithTitle:@"Add to Favorites"
                                                action:@selector(toggleFavoriteAction:)
                                         keyEquivalent:@"F"];
    ctrl.favoriteMenuItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    ctrl.favoriteMenuItem.target = ctrl;

    [gameMenu addItemWithTitle:@"Statistics…" action:@selector(showStatistics:) keyEquivalent:@"i"].target = ctrl;

    NSMenuItem *quickItem = [[NSMenuItem alloc] initWithTitle:@"Quick Switch" action:nil keyEquivalent:@""];
    NSMenu *quickMenu = [[NSMenu alloc] initWithTitle:@"Quick Switch"];
    for (NSString *gid in @[@"klondike", @"freecell", @"spider"]) {
        char buf[128] = {0};
        bs_catalog_format_display_name(gid.UTF8String, buf, sizeof(buf));
        NSMenuItem *mi = [[NSMenuItem alloc] initWithTitle:[NSString stringWithUTF8String:buf]
                                                    action:@selector(switchToGameFromMenu:)
                                             keyEquivalent:@""];
        mi.target = ctrl;
        mi.representedObject = gid;
        [quickMenu addItem:mi];
    }
    quickItem.submenu = quickMenu;
    [gameMenu addItem:quickItem];

    NSMenuItem *recentsItem = [[NSMenuItem alloc] initWithTitle:@"Recent Games" action:nil keyEquivalent:@""];
    NSMenu *recentsMenu = [[NSMenu alloc] initWithTitle:@"Recent Games"];
    recentsItem.submenu = recentsMenu;
    ctrl.recentsMenu = recentsMenu;
    [gameMenu addItem:recentsItem];

    [gameMenu addItem:[NSMenuItem separatorItem]];
    self.dealMenuItem = [gameMenu addItemWithTitle:@"Deal" action:@selector(dealAction:) keyEquivalent:@"d"];
    self.dealMenuItem.target = ctrl;
    self.undoMenuItem = [gameMenu addItemWithTitle:@"Undo" action:@selector(undoAction:) keyEquivalent:@"z"];
    self.undoMenuItem.target = ctrl;
    self.redoMenuItem = [gameMenu addItemWithTitle:@"Redo" action:@selector(redoAction:) keyEquivalent:@"Z"];
    self.redoMenuItem.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    self.redoMenuItem.target = ctrl;
    [gameMenu addItemWithTitle:@"Hint" action:@selector(hintAction:) keyEquivalent:@"h"].target = ctrl;

    /* Options Menu (populated dynamically per game) */
    NSMenuItem *optsItem = [[NSMenuItem alloc] init];
    [menubar addItem:optsItem];
    NSMenu *optsMenu = [[NSMenu alloc] initWithTitle:@"Options"];
    optsItem.submenu = optsMenu;
    ctrl.optionsMenu = optsMenu;

    /* View Menu */
    NSMenuItem *viewItem = [[NSMenuItem alloc] init];
    [menubar addItem:viewItem];
    NSMenu *viewMenu = [[NSMenu alloc] initWithTitle:@"View"];
    viewItem.submenu = viewMenu;

    NSMenuItem *decksItem = [[NSMenuItem alloc] initWithTitle:@"Card Deck" action:nil keyEquivalent:@""];
    NSMenu *decksMenu = [[NSMenu alloc] initWithTitle:@"Card Deck"];
    for (NSString *dn in [BSDeckCache availableDeckNames]) {
        NSMenuItem *di = [[NSMenuItem alloc] initWithTitle:[BSDeckCache displayNameForDeck:dn]
                                                    action:@selector(selectDeckAction:)
                                             keyEquivalent:@""];
        di.target = ctrl;
        di.representedObject = dn;
        [decksMenu addItem:di];
    }
    decksItem.submenu = decksMenu;
    ctrl.decksMenu = decksMenu;
    [viewMenu addItem:decksItem];

    NSMenuItem *themesItem = [[NSMenuItem alloc] initWithTitle:@"Table Felt" action:nil keyEquivalent:@""];
    NSMenu *themesMenu = [[NSMenu alloc] initWithTitle:@"Table Felt"];
    NSArray<NSArray *> *themeDefs = @[
        @[@"Emerald Felt", @(BSFeltThemeEmerald)],
        @[@"Deep Navy", @(BSFeltThemeDeepNavy)],
        @[@"Warm Slate", @(BSFeltThemeWarmSlate)],
    ];
    for (NSArray *pair in themeDefs) {
        NSMenuItem *ti = [[NSMenuItem alloc] initWithTitle:pair[0]
                                                    action:@selector(selectFeltThemeAction:)
                                             keyEquivalent:@""];
        ti.target = ctrl;
        ti.tag = [pair[1] integerValue];
        [themesMenu addItem:ti];
    }
    themesItem.submenu = themesMenu;
    ctrl.themesMenu = themesMenu;
    [viewMenu addItem:themesItem];

    [viewMenu addItem:[NSMenuItem separatorItem]];
    ctrl.soundMenuItem = [viewMenu addItemWithTitle:@"Sound Effects"
                                             action:@selector(toggleSoundEffectsAction:)
                                      keyEquivalent:@""];
    ctrl.soundMenuItem.target = ctrl;

    /* Window Menu */
    NSMenuItem *winItem = [[NSMenuItem alloc] init];
    [menubar addItem:winItem];
    NSMenu *winMenu = [[NSMenu alloc] initWithTitle:@"Window"];
    winItem.submenu = winMenu;
    [winMenu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [winMenu addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""];
    [NSApp setWindowsMenu:winMenu];

    [ctrl rebuildDynamicMenus];
}

- (void)showAboutPanel:(id)sender {
    (void)sender;
    NSAttributedString *credits = [[NSAttributedString alloc]
        initWithString:@"BetterSolitaire (Phase 2)\n"
                       @"91 Solitaire games derived from GNOME AisleRiot (GPL-3.0-or-later).\n"
                       @"Embedded Scheme runtime: s7 (0BSD).\n"
                       @"Card decks: Anglo Poker, Simplistic, Tango Nuevo, Minimum, Minimum Dark, Neoclassical, Neoclassical 4-Color (LGPL-3.0+ / GPL-3.0+ / CC0 / CC-BY-4.0 / OFL-1.1)."];
    [NSApp orderFrontStandardAboutPanelWithOptions:@{
        NSAboutPanelOptionApplicationName: @"BetterSolitaire",
        NSAboutPanelOptionApplicationVersion: @"1.0",
        NSAboutPanelOptionCredits: credits,
    }];
}

#pragma mark - Synthetic AppKit Mouse Event Helpers

- (NSEvent *)syntheticMouseEventType:(NSEventType)type
                        boardPoint:(NSPoint)boardPt
                        clickCount:(NSInteger)clickCount
                         boardView:(BSBoardView *)boardView {
    NSPoint winPt = [boardView convertPoint:boardPt toView:nil];
    return [NSEvent mouseEventWithType:type
                              location:winPt
                         modifierFlags:0
                             timestamp:[[NSProcessInfo processInfo] systemUptime]
                          windowNumber:boardView.window.windowNumber
                               context:nil
                           eventNumber:0
                            clickCount:clickCount
                              pressure:(type == NSEventTypeLeftMouseUp ? 0.0f : 1.0f)];
}

- (void)sendSyntheticClickAt:(NSPoint)boardPt boardView:(BSBoardView *)boardView clickCount:(NSInteger)clicks {
    NSEvent *down = [self syntheticMouseEventType:NSEventTypeLeftMouseDown
                                       boardPoint:boardPt
                                       clickCount:clicks
                                        boardView:boardView];
    NSEvent *up = [self syntheticMouseEventType:NSEventTypeLeftMouseUp
                                     boardPoint:boardPt
                                     clickCount:clicks
                                      boardView:boardView];
    [boardView mouseDown:down];
    [boardView mouseUp:up];
}

- (void)sendSyntheticDragFrom:(NSPoint)fromPt to:(NSPoint)toPt boardView:(BSBoardView *)boardView {
    NSEvent *down = [self syntheticMouseEventType:NSEventTypeLeftMouseDown
                                       boardPoint:fromPt
                                       clickCount:1
                                        boardView:boardView];
    NSPoint midPt = NSMakePoint((fromPt.x + toPt.x) * 0.5, (fromPt.y + toPt.y) * 0.5);
    NSEvent *drag1 = [self syntheticMouseEventType:NSEventTypeLeftMouseDragged
                                        boardPoint:midPt
                                        clickCount:1
                                         boardView:boardView];
    NSEvent *drag2 = [self syntheticMouseEventType:NSEventTypeLeftMouseDragged
                                        boardPoint:toPt
                                        clickCount:1
                                         boardView:boardView];
    NSEvent *up = [self syntheticMouseEventType:NSEventTypeLeftMouseUp
                                     boardPoint:toPt
                                     clickCount:1
                                      boardView:boardView];
    [boardView mouseDown:down];
    [boardView mouseDragged:drag1];
    [boardView mouseDragged:drag2];
    [boardView mouseUp:up];
}

- (void)sendSyntheticKey:(NSString *)chars
                 keyCode:(unsigned short)keyCode
               modifiers:(NSEventModifierFlags)modifiers
                  window:(NSWindow *)window {
    NSEvent *ev = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                   location:NSMakePoint(10, 10)
                              modifierFlags:modifiers
                                  timestamp:[[NSProcessInfo processInfo] systemUptime]
                               windowNumber:window.windowNumber
                                    context:nil
                                 characters:chars
                charactersIgnoringModifiers:chars
                                  isARepeat:NO
                                    keyCode:keyCode];
    [window sendEvent:ev];
}

- (BOOL)navigateViaArrowsToSlotID:(int)targetSlotID controller:(BSGameController *)ctrl {
    BSBoardView *bv = ctrl.boardView;
    if (!bv.focusVisible) {
        NSString *rightStr = [NSString stringWithFormat:@"%C", (unichar)NSRightArrowFunctionKey];
        [self sendSyntheticKey:rightStr keyCode:124 modifiers:0 window:ctrl.window];
    }
    for (int step = 0; step < 36; ++step) {
        if (bv.focusVisible && bv.focusedSlotID == targetSlotID) {
            return YES;
        }
        const bs_board_layout_t *lay = bv.currentLayout;
        const bs_layout_slot_t *cur = bs_layout_find_slot_by_id(lay, bv.focusedSlotID);
        const bs_layout_slot_t *dst = bs_layout_find_slot_by_id(lay, targetSlotID);
        if (!cur || !dst || !dst->visible) {
            return NO;
        }
        double cx = cur->slot_rect.x + cur->slot_rect.w * 0.5;
        double cy = cur->slot_rect.y + cur->slot_rect.h * 0.5;
        double tx = dst->slot_rect.x + dst->slot_rect.w * 0.5;
        double ty = dst->slot_rect.y + dst->slot_rect.h * 0.5;
        if (fabs(ty - cy) > lay->card_h * 0.5) {
            if (ty < cy) {
                [self sendSyntheticKey:[NSString stringWithFormat:@"%C", (unichar)NSUpArrowFunctionKey]
                               keyCode:126 modifiers:0 window:ctrl.window];
            } else {
                [self sendSyntheticKey:[NSString stringWithFormat:@"%C", (unichar)NSDownArrowFunctionKey]
                               keyCode:125 modifiers:0 window:ctrl.window];
            }
        } else if (fabs(tx - cx) > 1.0) {
            if (tx < cx) {
                [self sendSyntheticKey:[NSString stringWithFormat:@"%C", (unichar)NSLeftArrowFunctionKey]
                               keyCode:123 modifiers:0 window:ctrl.window];
            } else {
                [self sendSyntheticKey:[NSString stringWithFormat:@"%C", (unichar)NSRightArrowFunctionKey]
                               keyCode:124 modifiers:0 window:ctrl.window];
            }
        } else {
            break;
        }
    }
    return bv.focusVisible && bv.focusedSlotID == targetSlotID;
}

- (BOOL)verifyPNGNonBlank:(NSData *)pngData label:(NSString *)label {
    if (!pngData || pngData.length < 1000) {
        fprintf(stderr, "FAIL [%s]: PNG missing or too small\n", label.UTF8String);
        return NO;
    }
    NSBitmapImageRep *rep = [NSBitmapImageRep imageRepWithData:pngData];
    if (!rep || rep.pixelsWide < 100 || rep.pixelsHigh < 100) {
        fprintf(stderr, "FAIL [%s]: Could not decode PNG\n", label.UTF8String);
        return NO;
    }
    const uint8_t *px = rep.bitmapData;
    NSInteger w = rep.pixelsWide;
    NSInteger h = rep.pixelsHigh;
    NSInteger bpr = rep.bytesPerRow;
    int minR = 255, maxR = 0, minG = 255, maxG = 0;
    for (NSInteger y = 0; y < h; y += 8) {
        for (NSInteger x = 0; x < w; x += 8) {
            const uint8_t *p = px + y * bpr + x * 4;
            if (p[0] < minR) minR = p[0];
            if (p[0] > maxR) maxR = p[0];
            if (p[1] < minG) minG = p[1];
            if (p[1] > maxG) maxG = p[1];
        }
    }
    if ((maxR - minR) < 40 || (maxG - minG) < 40) {
        fprintf(stderr, "FAIL [%s]: PNG lacks contrast (%d..%d)\n", label.UTF8String, minR, maxR);
        return NO;
    }
    return YES;
}

#pragma mark - --verify-bundle-game

- (int)runVerifyBundleGame:(NSString *)gameID {
    NSString *gamesDir = [BSDeckCache bundledGamesDirectory];
    NSString *decksDir = [BSDeckCache bundledDecksDirectory];
    if (!gamesDir || !decksDir) {
        fprintf(stderr, "FAIL: Bundle Resources/games or Resources/decks missing from %s\n",
                [[[NSBundle mainBundle] bundlePath] UTF8String]);
        return 1;
    }

    BSDeckCache *deck = [[BSDeckCache alloc] init];
    NSError *err = nil;
    if (![deck loadDeck:@"anglo_poker" error:&err]) {
        fprintf(stderr, "FAIL: Could not load bundled deck: %s\n", err.localizedDescription.UTF8String);
        return 1;
    }

    char errBuf[512] = {0};
    bs_engine_t *eng = bs_engine_create(BS_BACKEND_S7, gamesDir.UTF8String, errBuf, sizeof(errBuf));
    if (!eng) {
        fprintf(stderr, "FAIL: bs_engine_create failed: %s\n", errBuf);
        return 1;
    }

    if (bs_engine_load_game(eng, gameID.UTF8String) != BS_OK ||
        bs_engine_new_game(eng, 42ULL) != BS_OK ||
        bs_engine_get_state(eng) != BS_STATE_BEGIN) {
        fprintf(stderr, "FAIL: Could not load/deal bundled game '%s': %s\n",
                gameID.UTF8String, bs_engine_get_last_error(eng));
        bs_engine_destroy(eng);
        return 1;
    }

    BSGameController *ctrl = [[BSGameController alloc] initWithGamesDirectory:gamesDir headlessTestMode:YES];
    if (![ctrl loadGame:gameID seed:42ULL]) {
        fprintf(stderr, "FAIL: Controller failed loading '%s'\n", gameID.UTF8String);
        bs_engine_destroy(eng);
        return 1;
    }
    NSData *png = [ctrl.boardView renderPNGSnapshotWithSize:NSMakeSize(1120, 740)];
    BOOL ok = [self verifyPNGNonBlank:png label:gameID];
    BOOL zeroSideEffects = (ctrl.statsStore.defaultsWriteCount == 0 && ctrl.soundEngine.actualPlaybackCount == 0);
    [ctrl shutdownEngine];
    bs_engine_destroy(eng);
    if (!ok || !zeroSideEffects) {
        fprintf(stderr, "FAIL: Verify bundle side-effect check failed (ok=%d, writes=%lu, audio=%lu)\n",
                ok, (unsigned long)ctrl.statsStore.defaultsWriteCount,
                (unsigned long)ctrl.soundEngine.actualPlaybackCount);
        return 1;
    }

    printf("VERIFY BUNDLE OK: %s (games=%s, decks=%s, slots=%zu, writes=0, audio=0)\n",
           gameID.UTF8String, gamesDir.UTF8String, decksDir.UTF8String,
           ctrl.boardView.currentLayout->slot_count);
    return 0;
}

- (BOOL)verifyWavData:(NSData *)wav label:(NSString *)label {
    if (!wav || wav.length <= 44) {
        fprintf(stderr, "FAIL [sound:%s]: WAV missing or too short (%lu)\n",
                label.UTF8String, (unsigned long)wav.length);
        return NO;
    }
    const uint8_t *b = (const uint8_t *)wav.bytes;
    if (memcmp(b + 0, "RIFF", 4) != 0 || memcmp(b + 8, "WAVE", 4) != 0 ||
        memcmp(b + 12, "fmt ", 4) != 0 || memcmp(b + 36, "data", 4) != 0) {
        fprintf(stderr, "FAIL [sound:%s]: invalid RIFF/WAVE header\n", label.UTF8String);
        return NO;
    }
    uint32_t riffSz = (uint32_t)b[4] | ((uint32_t)b[5] << 8) | ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
    uint16_t audioFmt = (uint16_t)b[20] | ((uint16_t)b[21] << 8);
    uint16_t channels = (uint16_t)b[22] | ((uint16_t)b[23] << 8);
    uint16_t bitsPerSample = (uint16_t)b[34] | ((uint16_t)b[35] << 8);
    uint32_t dataSz = (uint32_t)b[40] | ((uint32_t)b[41] << 8) | ((uint32_t)b[42] << 16) | ((uint32_t)b[43] << 24);
    if (riffSz + 8u != wav.length || dataSz + 44u != wav.length ||
        audioFmt != 1u || channels != 1u || bitsPerSample != 16u) {
        fprintf(stderr, "FAIL [sound:%s]: unexpected WAV format (fmt=%u ch=%u bps=%u data=%u len=%lu)\n",
                label.UTF8String, audioFmt, channels, bitsPerSample, dataSz, (unsigned long)wav.length);
        return NO;
    }
    size_t nSamples = dataSz / 2u;
    int maxAbs = 0;
    for (size_t i = 0; i < nSamples; ++i) {
        uint16_t u = (uint16_t)b[44 + i * 2u] | ((uint16_t)b[44 + i * 2u + 1u] << 8);
        int16_t s = (int16_t)u;
        int a = s < 0 ? -s : s;
        if (a > maxAbs) maxAbs = a;
    }
    if (maxAbs == 0 || maxAbs > 12000) {
        fprintf(stderr, "FAIL [sound:%s]: sample peak %d out of quiet bounds (1..12000)\n",
                label.UTF8String, maxAbs);
        return NO;
    }
    return YES;
}

#pragma mark - --smoke-test

- (int)runSmokeTest:(NSString *)outDir {
    NSDictionary *prefsBefore = [[[NSUserDefaults standardUserDefaults]
        persistentDomainForName:@"com.bettersolitaire.app"] copy];

    NSError *fmErr = nil;
    [[NSFileManager defaultManager] createDirectoryAtPath:outDir
                              withIntermediateDirectories:YES
                                               attributes:nil
                                                    error:&fmErr];

    NSString *gamesDir = [self resolveGamesDirectoryForInteractiveLaunch];
    if (!gamesDir) {
        fprintf(stderr, "FAIL: Cannot locate games directory for smoke test\n");
        return 1;
    }

    BSGameController *ctrl = [[BSGameController alloc] initWithGamesDirectory:gamesDir headlessTestMode:YES];
    self.gameController = ctrl;
    [self buildMainMenuForController:ctrl];
    [ctrl.boardView setFrameSize:NSMakeSize(1120, 668)];

    /* 1. Klondike: stock click, rapid stock clickCount=2 fallthrough, qualified Ace double-click, drag-drop, controller rejection, hint, undo/redo, draw-3 redeal */
    if (![ctrl loadGame:@"klondike" seed:1ULL]) {
        fprintf(stderr, "FAIL [klondike]: load failed\n");
        return 1;
    }
    /* Ensure draw-1 first */
    bs_option_t *kopts = NULL;
    size_t kcount = 0;
    bs_engine_get_options((bs_engine_t *)[ctrl engineHandle], &kopts, &kcount);
    for (size_t i = 0; i < kcount; ++i) {
        if (kopts[i].display_name && strstr(kopts[i].display_name, "Three") && kopts[i].set) {
            [ctrl toggleOptionBit:kopts[i].bit];
            break;
        }
    }
    bs_options_free(kopts, kcount);

    /* Find a seed where Klondike has BOTH an exposed tableau Ace (for qualified double-click)
       AND a separate legal tableau move (for drag-drop). */
    uint64_t klondikeSeed = 0;
    int aceSlotID = -1;
    int legalSrc = -1, legalDst = -1;
    for (uint64_t s = 1; s <= 100 && klondikeSeed == 0; ++s) {
        [ctrl loadGame:@"klondike" seed:s];
        const bs_engine_t *eng = [ctrl engineHandle];
        size_t sc = bs_engine_get_slot_count(eng);
        int foundAce = -1;
        for (size_t i = 0; i < sc; ++i) {
            const bs_slot_t *sl = bs_engine_get_slot(eng, i);
            if (sl && sl->type == BS_SLOT_TABLEAU && sl->card_count > 0) {
                bs_card_t top = sl->cards[sl->card_count - 1u];
                if (bs_card_face_up(top) && bs_card_rank(top) == 1) {
                    foundAce = sl->id;
                    break;
                }
            }
        }
        if (foundAce < 0) continue;

        int candSrc = -1, candDst = -1;
        for (size_t i = 2; i < sc && candSrc < 0; ++i) {
            const bs_slot_t *src = bs_engine_get_slot(eng, i);
            if (!src || src->card_count == 0 || src->id == foundAce) continue;
            bool dragOk = false;
            bs_engine_drag_valid((bs_engine_t *)eng, src->id, 1, &dragOk);
            if (!dragOk) continue;
            for (size_t j = 2; j < sc; ++j) {
                if (i == j) continue;
                const bs_slot_t *dst = bs_engine_get_slot(eng, j);
                if (dst->id == foundAce) continue;
                bool dropOk = false;
                bs_engine_drop_valid((bs_engine_t *)eng, src->id, dst->id, 1, &dropOk);
                if (dropOk) {
                    candSrc = src->id;
                    candDst = dst->id;
                    break;
                }
            }
        }
        if (candSrc >= 0) {
            klondikeSeed = s;
            aceSlotID = foundAce;
            legalSrc = candSrc;
            legalDst = candDst;
        }
    }
    if (klondikeSeed == 0 || aceSlotID < 0 || legalSrc < 0) {
        fprintf(stderr, "FAIL [klondike]: could not find seed with exposed Ace and legal move in seeds 1..100\n");
        return 1;
    }

    [ctrl loadGame:@"klondike" seed:klondikeSeed];
    [ctrl.boardView reloadLayoutAndDisplay];

    if (![ctrl validateMenuItem:self.dealMenuItem] ||
        [ctrl validateMenuItem:self.undoMenuItem] ||
        [ctrl validateMenuItem:self.redoMenuItem]) {
        fprintf(stderr, "FAIL [klondike]: initial menu validation wrong\n");
        return 1;
    }

    /* B2 (part 1): Synthetic click on stock (slot 0), then rapid clickCount=2 on stock.
       Because top card of stock changed after click #1, clickCount=2 must NOT qualify as double-click
       and must fall through to deal a second card cleanly! */
    const bs_layout_slot_t *kStock = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, 0);
    if (!kStock) return 1;
    NSPoint stockPt = NSMakePoint(kStock->slot_rect.x + kStock->slot_rect.w * 0.5,
                                  kStock->slot_rect.y + kStock->slot_rect.h * 0.5);
    const bs_engine_t *kEng = [ctrl engineHandle];
    size_t stockStart = bs_engine_get_slot(kEng, 0)->card_count;
    NSUInteger scBeforeRapid = ctrl.boardView.singleClickDispatchCount;
    NSUInteger dcBeforeRapid = ctrl.boardView.doubleClickDispatchCount;

    [self sendSyntheticClickAt:stockPt boardView:ctrl.boardView clickCount:1];
    if (bs_engine_get_slot(kEng, 1)->card_count != 1 ||
        bs_engine_get_slot(kEng, 0)->card_count != stockStart - 1u ||
        ![ctrl canPerformUndo] || ![ctrl validateMenuItem:self.undoMenuItem]) {
        fprintf(stderr, "FAIL [klondike]: stock click #1 delta failed\n");
        return 1;
    }

    [self sendSyntheticClickAt:stockPt boardView:ctrl.boardView clickCount:2];
    if (bs_engine_get_slot(kEng, 1)->card_count != 2 ||
        bs_engine_get_slot(kEng, 0)->card_count != stockStart - 2u ||
        ctrl.boardView.singleClickDispatchCount != scBeforeRapid + 2u ||
        ctrl.boardView.doubleClickDispatchCount != dcBeforeRapid) {
        fprintf(stderr, "FAIL [klondike]: rapid clickCount=2 on stock was dropped or misclassified (waste=%zu, stock=%zu)\n",
                bs_engine_get_slot(kEng, 1)->card_count,
                bs_engine_get_slot(kEng, 0)->card_count);
        return 1;
    }

    /* B2 (part 2): Qualified double-click on exposed tableau Ace -> executes bs_engine_double_click
       and consumes trailing mouseUp without firing a single click! */
    const bs_layout_slot_t *aceSlotL = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, aceSlotID);
    if (!aceSlotL || aceSlotL->visible_count == 0) {
        fprintf(stderr, "FAIL [klondike]: Ace slot %d missing\n", aceSlotID);
        return 1;
    }
    bs_rect_t aceR = aceSlotL->cards[aceSlotL->visible_count - 1u].rect;
    NSPoint acePt = NSMakePoint(aceR.x + aceR.w * 0.5, aceR.y + aceR.h * 0.5);
    size_t kFoundBefore = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(kEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(kEng, i);
        if (s->type == BS_SLOT_FOUNDATION) kFoundBefore += s->card_count;
    }
    size_t aceCountBefore = bs_engine_get_slot(kEng, aceSlotL->slot_index)->card_count;
    NSUInteger scBeforeDbl = ctrl.boardView.singleClickDispatchCount;
    NSUInteger dcBeforeDbl = ctrl.boardView.doubleClickDispatchCount;

    [self sendSyntheticClickAt:acePt boardView:ctrl.boardView clickCount:1];
    [self sendSyntheticClickAt:acePt boardView:ctrl.boardView clickCount:2];

    size_t kFoundAfter = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(kEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(kEng, i);
        if (s->type == BS_SLOT_FOUNDATION) kFoundAfter += s->card_count;
    }
    if (kFoundAfter != kFoundBefore + 1u ||
        bs_engine_get_slot(kEng, aceSlotL->slot_index)->card_count != aceCountBefore - 1u ||
        ctrl.boardView.doubleClickDispatchCount != dcBeforeDbl + 1u ||
        ctrl.boardView.singleClickDispatchCount != scBeforeDbl + 1u) {
        fprintf(stderr, "FAIL [klondike]: qualified double-click on Ace failed (found %zu->%zu, sc=%lu->%lu, dc=%lu->%lu)\n",
                kFoundBefore, kFoundAfter,
                (unsigned long)scBeforeDbl, (unsigned long)ctrl.boardView.singleClickDispatchCount,
                (unsigned long)dcBeforeDbl, (unsigned long)ctrl.boardView.doubleClickDispatchCount);
        return 1;
    }

    /* Explicit legal drag move via synthetic mouseDown -> mouseDragged -> mouseUp */
    const bs_layout_slot_t *srcL = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, legalSrc);
    const bs_layout_slot_t *dstL = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, legalDst);
    size_t dstBefore = bs_engine_get_slot(kEng, dstL->slot_index)->card_count;
    bs_rect_t srcCardR = srcL->cards[srcL->visible_count - 1u].rect;
    bs_rect_t dstTargetR = dstL->visible_count > 0 ? dstL->cards[dstL->visible_count - 1u].rect : dstL->slot_rect;
    [self sendSyntheticDragFrom:NSMakePoint(srcCardR.x + srcCardR.w * 0.5, srcCardR.y + srcCardR.h * 0.5)
                             to:NSMakePoint(dstTargetR.x + dstTargetR.w * 0.5, dstTargetR.y + dstTargetR.h * 0.5)
                      boardView:ctrl.boardView];
    if (bs_engine_get_slot(kEng, dstL->slot_index)->card_count != dstBefore + 1u) {
        fprintf(stderr, "FAIL [klondike]: synthetic drag move did not land on slot %d\n", legalDst);
        return 1;
    }

    /* B3: Hint -> assert concrete non-empty Hint (NOT "No hint available") */
    [ctrl hintAction:nil];
    NSString *kHint = [ctrl currentStatusText];
    if (![kHint hasPrefix:@"Hint: "] ||
        kHint.length <= 6 ||
        [kHint rangeOfString:@"No hint available" options:NSCaseInsensitiveSearch].location != NSNotFound) {
        fprintf(stderr, "FAIL [klondike]: expected concrete hint, got '%s'\n", kHint.UTF8String);
        return 1;
    }

    /* B3: Rejected move routed through BSGameController -> returns BS_REJECTED, keeps board intact, refreshes HUD */
    size_t stockBeforeRej = bs_engine_get_slot(kEng, 0)->card_count;
    size_t wasteBeforeRej = bs_engine_get_slot(kEng, 1)->card_count;
    bs_status_t rejSt = [ctrl boardViewDidMoveFromSlot:0 toSlot:1 cardCount:1];
    if (rejSt != BS_REJECTED ||
        bs_engine_get_slot(kEng, 0)->card_count != stockBeforeRej ||
        bs_engine_get_slot(kEng, 1)->card_count != wasteBeforeRej ||
        [[ctrl currentStatusText] hasPrefix:@"Hint: "]) {
        fprintf(stderr, "FAIL [klondike]: controller rejected move check failed (st=%d, status='%s')\n",
                (int)rejSt, [ctrl currentStatusText].UTF8String);
        return 1;
    }

    /* Undo -> Redo */
    [ctrl undoAction:nil];
    if (bs_engine_get_slot(kEng, dstL->slot_index)->card_count != dstBefore ||
        ![ctrl canPerformRedo] || ![ctrl validateMenuItem:self.redoMenuItem]) {
        fprintf(stderr, "FAIL [klondike]: undo did not revert move\n");
        return 1;
    }
    [ctrl redoAction:nil];
    if (bs_engine_get_slot(kEng, dstL->slot_index)->card_count != dstBefore + 1u) {
        fprintf(stderr, "FAIL [klondike]: redo did not restore move\n");
        return 1;
    }

    /* Draw-3 option redeal + click stock -> waste shows 3 visible cards */
    uint64_t genBeforeOpt = ctrl.dealGen;
    if (![ctrl toggleOptionMatchingSubstring:@"Three"] || ctrl.dealGen == genBeforeOpt) {
        fprintf(stderr, "FAIL [klondike]: draw-3 option redeal failed\n");
        return 1;
    }
    const bs_layout_slot_t *kStock3 = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, 0);
    [self sendSyntheticClickAt:NSMakePoint(kStock3->slot_rect.x + kStock3->slot_rect.w * 0.5,
                                           kStock3->slot_rect.y + kStock3->slot_rect.h * 0.5)
                     boardView:ctrl.boardView
                    clickCount:1];
    [self sendSyntheticClickAt:NSMakePoint(kStock3->slot_rect.x + kStock3->slot_rect.w * 0.5,
                                           kStock3->slot_rect.y + kStock3->slot_rect.h * 0.5)
                     boardView:ctrl.boardView
                    clickCount:1];
    const bs_layout_slot_t *kWaste3 = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, 1);
    if (!kWaste3 || kWaste3->total_cards != 6 || kWaste3->visible_count != 3) {
        fprintf(stderr, "FAIL [klondike]: draw-3 waste fan check failed\n");
        return 1;
    }
    NSData *klondikePNG = [ctrl.boardView renderPNGSnapshotWithSize:NSMakeSize(1280, 800)];
    if (![self verifyPNGNonBlank:klondikePNG label:@"klondike"]) return 1;
    [klondikePNG writeToFile:[outDir stringByAppendingPathComponent:@"klondike.png"] atomically:YES];
    printf("SMOKE OK: Klondike (stock click + rapid clickCount=2, qualified Ace dbl-click, drag-drop, hint, controller rejection, undo/redo, draw-3)\n");

    /* 2. FreeCell: legal move + real chained delayed-call timer */
    uint64_t fcSeed = 0;
    int fcSrc = -1, fcDst = -1;
    for (uint64_t s = 1; s <= 100 && fcSrc < 0; ++s) {
        [ctrl loadGame:@"freecell" seed:s];
        const bs_engine_t *eng = [ctrl engineHandle];
        size_t sc = bs_engine_get_slot_count(eng);
        for (size_t i = 0; i < sc && fcSrc < 0; ++i) {
            const bs_slot_t *src = bs_engine_get_slot(eng, i);
            if (!src || src->card_count == 0) continue;
            bool dok = false;
            bs_engine_drag_valid((bs_engine_t *)eng, src->id, 1, &dok);
            if (!dok) continue;
            for (size_t j = 0; j < sc; ++j) {
                if (i == j) continue;
                const bs_slot_t *dst = bs_engine_get_slot(eng, j);
                bool dropOk = false;
                bs_engine_drop_valid((bs_engine_t *)eng, src->id, dst->id, 1, &dropOk);
                if (!dropOk) continue;
                /* Test if this move triggers delayed-call auto-foundation */
                bs_engine_move_cards((bs_engine_t *)eng, src->id, dst->id, 1);
                if (bs_engine_has_delayed_call(eng)) {
                    fcSeed = s;
                    fcSrc = src->id;
                    fcDst = dst->id;
                    break;
                }
                bs_engine_undo((bs_engine_t *)eng);
            }
        }
    }
    if (fcSrc < 0) {
        fprintf(stderr, "FAIL [freecell]: could not find seed triggering delayed-call auto-foundation\n");
        return 1;
    }

    [ctrl loadGame:@"freecell" seed:fcSeed];
    const bs_engine_t *fcEng = [ctrl engineHandle];
    size_t foundBefore = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(fcEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(fcEng, i);
        if (s->type == BS_SLOT_FOUNDATION) foundBefore += s->card_count;
    }

    /* Perform move through controller so real 60ms NSTimer is armed */
    [ctrl boardViewDidMoveFromSlot:fcSrc toSlot:fcDst cardCount:1];
    if (!bs_engine_has_delayed_call(fcEng) || ![ctrl isBoardInteractionBlocked]) {
        fprintf(stderr, "FAIL [freecell]: delayed-call timer was not armed\n");
        return 1;
    }
    int ticks = 0;
    while ([ctrl isBoardInteractionBlocked] && ticks < 40) {
        [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.07]];
        ticks++;
    }
    if ([ctrl isBoardInteractionBlocked]) {
        fprintf(stderr, "FAIL [freecell]: delayed-call timer did not finish in time\n");
        return 1;
    }
    size_t foundAfter = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(fcEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(fcEng, i);
        if (s->type == BS_SLOT_FOUNDATION) foundAfter += s->card_count;
    }
    if (foundAfter <= foundBefore) {
        fprintf(stderr, "FAIL [freecell]: auto-foundation did not move cards (%zu -> %zu)\n", foundBefore, foundAfter);
        return 1;
    }
    NSData *freecellPNG = [ctrl.boardView renderPNGSnapshotWithSize:NSMakeSize(1280, 800)];
    if (![self verifyPNGNonBlank:freecellPNG label:@"freecell"]) return 1;
    [freecellPNG writeToFile:[outDir stringByAppendingPathComponent:@"freecell.png"] atomically:YES];
    printf("SMOKE OK: FreeCell (legal move + real 60ms chained delayed-call NSTimer, foundations %zu -> %zu)\n",
           foundBefore, foundAfter);

    /* 3. Spider: stock click + rapid clickCount=2, no-op already-selected radio option, controller rejected tableau->foundation drag, 2-suit option redeal */
    [ctrl loadGame:@"spider" seed:7ULL];
    const bs_engine_t *spEng = [ctrl engineHandle];
    if ([ctrl canPerformDeal] || [ctrl validateMenuItem:self.dealMenuItem]) {
        fprintf(stderr, "FAIL [spider]: Deal menu must be disabled for Spider\n");
        return 1;
    }
    /* NB4: Clicking already-selected Four Suits radio option must NOT trigger redeal */
    uint64_t spGenNoop = ctrl.dealGen;
    if ([ctrl toggleOptionMatchingSubstring:@"Four"] || ctrl.dealGen != spGenNoop) {
        fprintf(stderr, "FAIL [spider]: already-selected radio option triggered redundant redeal\n");
        return 1;
    }

    NSString *spStatusBefore = [ctrl currentStatusText];
    const bs_layout_slot_t *spStock = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, 0);
    NSPoint spStockPt = NSMakePoint(spStock->slot_rect.x + spStock->slot_rect.w * 0.5,
                                    spStock->slot_rect.y + spStock->slot_rect.h * 0.5);
    size_t spStockBefore = bs_engine_get_slot(spEng, spStock->slot_index)->card_count;
    [self sendSyntheticClickAt:spStockPt boardView:ctrl.boardView clickCount:1];
    if (bs_engine_get_slot(spEng, spStock->slot_index)->card_count != spStockBefore - 10u) {
        fprintf(stderr, "FAIL [spider]: stock click did not deal 10 cards\n");
        return 1;
    }
    NSString *spStatusAfter = [ctrl currentStatusText];
    if (spStatusAfter.length == 0 || [spStatusAfter isEqualToString:spStatusBefore]) {
        fprintf(stderr, "FAIL [spider]: statusbar did not update on stock deal ('%s' -> '%s')\n",
                spStatusBefore.UTF8String, spStatusAfter.UTF8String);
        return 1;
    }
    /* B2 on Spider stock: rapid clickCount=2 must fall through and deal another 10 cards */
    [self sendSyntheticClickAt:spStockPt boardView:ctrl.boardView clickCount:2];
    if (bs_engine_get_slot(spEng, spStock->slot_index)->card_count != spStockBefore - 20u) {
        fprintf(stderr, "FAIL [spider]: rapid clickCount=2 on stock did not deal second 10 cards\n");
        return 1;
    }
    NSString *spStatusAfter2 = [ctrl currentStatusText];

    /* B3: Spider rejected drag through BSGameController from occupied tableau slot -> foundation slot 1 */
    int occTabSlotID = -1;
    size_t occTabIdx = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(spEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(spEng, i);
        if (s && s->type == BS_SLOT_TABLEAU && s->card_count > 0) {
            occTabSlotID = s->id;
            occTabIdx = i;
            break;
        }
    }
    if (occTabSlotID < 0) {
        fprintf(stderr, "FAIL [spider]: no occupied tableau slot found\n");
        return 1;
    }
    /* Trigger hint first so we can verify controller refreshes statusbar back on rejected move */
    [ctrl hintAction:nil];
    size_t tabCountBeforeRej = bs_engine_get_slot(spEng, occTabIdx)->card_count;
    const bs_layout_slot_t *spFound1 = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, 1);
    size_t found1BeforeRej = bs_engine_get_slot(spEng, spFound1->slot_index)->card_count;
    bs_status_t spRej = [ctrl boardViewDidMoveFromSlot:occTabSlotID toSlot:1 cardCount:1];
    if (spRej != BS_REJECTED ||
        bs_engine_get_slot(spEng, occTabIdx)->card_count != tabCountBeforeRej ||
        bs_engine_get_slot(spEng, spFound1->slot_index)->card_count != found1BeforeRej ||
        ![[ctrl currentStatusText] isEqualToString:spStatusAfter2]) {
        fprintf(stderr, "FAIL [spider]: controller rejected tableau->foundation drag check failed (st=%d, status='%s' vs '%s')\n",
                (int)spRej, [ctrl currentStatusText].UTF8String, spStatusAfter2.UTF8String);
        return 1;
    }

    /* B3: Two suits option redeal + assert strictly 2 distinct suits across all dealt cards */
    uint64_t spGen = ctrl.dealGen;
    if (![ctrl toggleOptionMatchingSubstring:@"Two"] || ctrl.dealGen == spGen) {
        fprintf(stderr, "FAIL [spider]: suit option redeal failed\n");
        return 1;
    }
    uint32_t suitMask = 0;
    size_t totalSpiderCards = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(spEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(spEng, i);
        for (size_t k = 0; k < s->card_count; ++k) {
            suitMask |= (1u << bs_card_suit(s->cards[k]));
            totalSpiderCards++;
        }
    }
    int distinctSuits = __builtin_popcount(suitMask);
    if (totalSpiderCards != 104 || distinctSuits != 2) {
        fprintf(stderr, "FAIL [spider]: 2-suit redeal expected 104 cards and 2 distinct suits, got cards=%zu suits=%d\n",
                totalSpiderCards, distinctSuits);
        return 1;
    }
    NSData *spiderPNG = [ctrl.boardView renderPNGSnapshotWithSize:NSMakeSize(1280, 800)];
    if (![self verifyPNGNonBlank:spiderPNG label:@"spider"]) return 1;
    [spiderPNG writeToFile:[outDir stringByAppendingPathComponent:@"spider.png"] atomically:YES];
    printf("SMOKE OK: Spider (stock click + rapid clickCount=2, radio no-op, controller rejection, strictly 2-suit redeal)\n");

    /* 4. Treize: same-pile drag-drop pairing */
    uint64_t trSeed = 0;
    int trClicks = 0;
    for (uint64_t s = 1; s <= 200 && trSeed == 0; ++s) {
        [ctrl loadGame:@"treize" seed:s];
        const bs_engine_t *te = [ctrl engineHandle];
        for (int c = 1; c <= 12; ++c) {
            if (bs_engine_click((bs_engine_t *)te, 0) != BS_OK) break;
            const bs_slot_t *s2 = bs_engine_get_slot(te, 2);
            if (s2 && s2->card_count >= 2) {
                bool okDrop = false;
                bs_engine_drop_valid((bs_engine_t *)te, 2, 2, 1, &okDrop);
                if (okDrop) {
                    trSeed = s;
                    trClicks = c;
                    break;
                }
            }
        }
    }
    if (trSeed == 0) {
        fprintf(stderr, "FAIL [treize]: could not find same-pile pair in seeds 1..200\n");
        return 1;
    }
    [ctrl loadGame:@"treize" seed:trSeed];
    const bs_engine_t *trEng = [ctrl engineHandle];
    for (int c = 0; c < trClicks; ++c) {
        const bs_layout_slot_t *trStock = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, 0);
        [self sendSyntheticClickAt:NSMakePoint(trStock->slot_rect.x + trStock->slot_rect.w * 0.5,
                                               trStock->slot_rect.y + trStock->slot_rect.h * 0.5)
                         boardView:ctrl.boardView
                        clickCount:1];
    }
    const bs_layout_slot_t *trSlot2 = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, 2);
    size_t trCountBefore = bs_engine_get_slot(trEng, trSlot2->slot_index)->card_count;
    bs_rect_t topR = trSlot2->cards[trSlot2->visible_count - 1u].rect;
    bs_rect_t underR = trSlot2->cards[trSlot2->visible_count - 2u].rect;
    [self sendSyntheticDragFrom:NSMakePoint(topR.x + topR.w * 0.5, topR.y + topR.h * 0.5)
                             to:NSMakePoint(underR.x + underR.w * 0.5, underR.y + underR.h * 0.5)
                      boardView:ctrl.boardView];
    if (bs_engine_get_slot(trEng, trSlot2->slot_index)->card_count != trCountBefore - 2u) {
        fprintf(stderr, "FAIL [treize]: same-pile drag-drop did not pair top two cards\n");
        return 1;
    }
    printf("SMOKE OK: Treize (same-pile drag-drop pairing %zu -> %zu cards)\n",
           trCountBefore, bs_engine_get_slot(trEng, trSlot2->slot_index)->card_count);

    /* 5. Card specials strip (rank 14 Ace-high, joker_black, joker_red, face-down back) */
    NSData *specialsPNG = [BSBoardView renderCardSpecialsStripPNGWithDeckCache:ctrl.deckCache
                                                                    feltTheme:BSFeltThemeEmerald
                                                                         size:NSMakeSize(960, 360)];
    if (![self verifyPNGNonBlank:specialsPNG label:@"specials"]) return 1;
    [specialsPNG writeToFile:[outDir stringByAppendingPathComponent:@"specials.png"] atomically:YES];
    printf("SMOKE OK: Card specials strip rendered (rank 14 Ace-high, jokers, face-down back)\n");

    /* 6. Phase 2 Keyboard Responder Chain Tests (Return click, Space move, Shift+Return double-click, resize preserve, Escape, stale focus) */
    [ctrl loadGame:@"klondike" seed:klondikeSeed];
    [ctrl.boardView reloadLayoutAndDisplay];
    if (![ctrl.window makeFirstResponder:ctrl.boardView] || ctrl.window.firstResponder != ctrl.boardView) {
        fprintf(stderr, "FAIL [kbd]: boardView failed to become firstResponder\n");
        return 1;
    }

    const bs_engine_t *kbEng = [ctrl engineHandle];
    size_t kbStockStart = bs_engine_get_slot(kbEng, 0)->card_count;
    size_t kbWasteStart = bs_engine_get_slot(kbEng, 1)->card_count;
    if (![self navigateViaArrowsToSlotID:0 controller:ctrl]) {
        fprintf(stderr, "FAIL [kbd]: failed navigating to Klondike stock slot 0\n");
        return 1;
    }
    [self sendSyntheticKey:@"\r" keyCode:36 modifiers:0 window:ctrl.window];
    if (bs_engine_get_slot(kbEng, 0)->card_count != kbStockStart - 1u ||
        bs_engine_get_slot(kbEng, 1)->card_count != kbWasteStart + 1u) {
        fprintf(stderr, "FAIL [kbd]: Return on stock did not deal 1 card\n");
        return 1;
    }

    /* Space pickup on legalSrc, preserve focus/pickup across resize, Space drop on legalDst */
    const bs_layout_slot_t *kbDstL = bs_layout_find_slot_by_id(ctrl.boardView.currentLayout, legalDst);
    size_t kbDstBefore = bs_engine_get_slot(kbEng, kbDstL->slot_index)->card_count;
    if (![self navigateViaArrowsToSlotID:legalSrc controller:ctrl]) {
        fprintf(stderr, "FAIL [kbd]: failed navigating to legalSrc %d\n", legalSrc);
        return 1;
    }
    [self sendSyntheticKey:@" " keyCode:49 modifiers:0 window:ctrl.window];
    if (!ctrl.boardView.hasKeyboardPickup || ctrl.boardView.pickupSlotID != legalSrc) {
        fprintf(stderr, "FAIL [kbd]: Space did not activate pickup on slot %d\n", legalSrc);
        return 1;
    }
    /* Window resize alone must preserve valid focus & pickup */
    [ctrl.boardView setFrameSize:NSMakeSize(960, 600)];
    [ctrl.boardView setFrameSize:NSMakeSize(1120, 668)];
    if (!ctrl.boardView.focusVisible || ctrl.boardView.focusedSlotID != legalSrc ||
        !ctrl.boardView.hasKeyboardPickup || ctrl.boardView.pickupSlotID != legalSrc) {
        fprintf(stderr, "FAIL [kbd]: resize lost keyboard focus or pickup\n");
        return 1;
    }
    if (![self navigateViaArrowsToSlotID:legalDst controller:ctrl]) {
        fprintf(stderr, "FAIL [kbd]: failed navigating to legalDst %d\n", legalDst);
        return 1;
    }
    [self sendSyntheticKey:@" " keyCode:49 modifiers:0 window:ctrl.window];
    if (bs_engine_get_slot(kbEng, kbDstL->slot_index)->card_count != kbDstBefore + 1u ||
        ctrl.boardView.hasKeyboardPickup) {
        fprintf(stderr, "FAIL [kbd]: Space drop on legalDst %d failed\n", legalDst);
        return 1;
    }

    /* Shift+Return double-click on exposed Ace */
    size_t kbFoundBefore = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(kbEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(kbEng, i);
        if (s->type == BS_SLOT_FOUNDATION) kbFoundBefore += s->card_count;
    }
    if (![self navigateViaArrowsToSlotID:aceSlotID controller:ctrl]) {
        fprintf(stderr, "FAIL [kbd]: failed navigating to aceSlotID %d\n", aceSlotID);
        return 1;
    }
    [self sendSyntheticKey:@"\r" keyCode:36 modifiers:NSEventModifierFlagShift window:ctrl.window];
    size_t kbFoundAfter = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(kbEng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(kbEng, i);
        if (s->type == BS_SLOT_FOUNDATION) kbFoundAfter += s->card_count;
    }
    if (kbFoundAfter != kbFoundBefore + 1u) {
        fprintf(stderr, "FAIL [kbd]: Shift+Return on Ace did not move card to foundation\n");
        return 1;
    }

    /* Stale focus recovery when focused waste card is undone, plus Escape clear */
    if (![self navigateViaArrowsToSlotID:1 controller:ctrl]) return 1;
    [ctrl undoAction:nil]; /* Undo Ace double-click */
    [ctrl undoAction:nil]; /* Undo tableau move */
    [ctrl undoAction:nil]; /* Undo stock deal -> Waste becomes empty! */
    if (!ctrl.boardView.focusVisible || ctrl.boardView.focusedSlotID != 1 || ctrl.boardView.focusedCardIndex != -1) {
        fprintf(stderr, "FAIL [kbd]: stale focus recovery on emptied Waste failed (slot=%d, cidx=%d)\n",
                ctrl.boardView.focusedSlotID, ctrl.boardView.focusedCardIndex);
        return 1;
    }
    [self sendSyntheticKey:@"\x1b" keyCode:53 modifiers:0 window:ctrl.window];
    if (ctrl.boardView.focusVisible || ctrl.boardView.hasKeyboardPickup) {
        fprintf(stderr, "FAIL [kbd]: Escape did not clear focus ring\n");
        return 1;
    }
    printf("SMOKE OK: Keyboard Klondike (Return click, Space pickup/drop + resize preserve, Shift+Return Ace, stale recovery, Escape)\n");

    /* 7. Treize same-pile keyboard pairing + refusal on wrong card */
    uint64_t trKbdSeed = 0;
    int trKbdClicks = 0;
    for (uint64_t s = 1; s <= 300 && trKbdSeed == 0; ++s) {
        [ctrl loadGame:@"treize" seed:s];
        const bs_engine_t *te = [ctrl engineHandle];
        for (int c = 1; c <= 14; ++c) {
            if (bs_engine_click((bs_engine_t *)te, 0) != BS_OK) break;
            const bs_slot_t *s2 = bs_engine_get_slot(te, 2);
            if (s2 && s2->card_count >= 3) {
                bool okDrop = false;
                bs_engine_drop_valid((bs_engine_t *)te, 2, 2, 1, &okDrop);
                if (okDrop) {
                    trKbdSeed = s;
                    trKbdClicks = c;
                    break;
                }
            }
        }
    }
    if (trKbdSeed == 0) {
        fprintf(stderr, "FAIL [treize-kbd]: could not find >=3-card same-pile pair in seeds 1..300\n");
        return 1;
    }
    [ctrl loadGame:@"treize" seed:trKbdSeed];
    [ctrl.window makeFirstResponder:ctrl.boardView];
    for (int c = 0; c < trKbdClicks; ++c) {
        if (![self navigateViaArrowsToSlotID:0 controller:ctrl]) return 1;
        [self sendSyntheticKey:@"\r" keyCode:36 modifiers:0 window:ctrl.window];
    }
    const bs_engine_t *trkEng = [ctrl engineHandle];
    size_t trkCountBefore = bs_engine_get_slot(trkEng, 2)->card_count;
    if (trkCountBefore < 3 || ![self navigateViaArrowsToSlotID:2 controller:ctrl]) {
        fprintf(stderr, "FAIL [treize-kbd]: setup failed (count=%zu)\n", trkCountBefore);
        return 1;
    }
    int topCidx = (int)(trkCountBefore - 1u);
    if (ctrl.boardView.focusedCardIndex != topCidx) {
        fprintf(stderr, "FAIL [treize-kbd]: focus did not land on top card (%d vs %d)\n",
                ctrl.boardView.focusedCardIndex, topCidx);
        return 1;
    }
    [self sendSyntheticKey:@" " keyCode:49 modifiers:0 window:ctrl.window];
    if (!ctrl.boardView.hasKeyboardPickup || ctrl.boardView.pickupCardIndex != topCidx) {
        fprintf(stderr, "FAIL [treize-kbd]: Space pickup failed\n");
        return 1;
    }
    /* Slot 2 in Treize is BS_EXPAND_RIGHT, so Left x2 reaches wrong card (sel_card_index - 2) -> Space must REFUSE! */
    NSString *leftKey = [NSString stringWithFormat:@"%C", (unichar)NSLeftArrowFunctionKey];
    NSString *rightKey = [NSString stringWithFormat:@"%C", (unichar)NSRightArrowFunctionKey];
    [self sendSyntheticKey:leftKey keyCode:123 modifiers:0 window:ctrl.window];
    [self sendSyntheticKey:leftKey keyCode:123 modifiers:0 window:ctrl.window];
    if (ctrl.boardView.focusedSlotID != 2 || ctrl.boardView.focusedCardIndex != topCidx - 2) {
        fprintf(stderr, "FAIL [treize-kbd]: Left x2 did not reach card %d (got slot=%d cidx=%d)\n",
                topCidx - 2, ctrl.boardView.focusedSlotID, ctrl.boardView.focusedCardIndex);
        return 1;
    }
    [self sendSyntheticKey:@" " keyCode:49 modifiers:0 window:ctrl.window];
    if (bs_engine_get_slot(trkEng, 2)->card_count != trkCountBefore || !ctrl.boardView.hasKeyboardPickup) {
        fprintf(stderr, "FAIL [treize-kbd]: wrong-card drop in same pile was NOT refused\n");
        return 1;
    }
    /* Move Right once onto sel_card_index - 1 -> Space must PAIR! */
    [self sendSyntheticKey:rightKey keyCode:124 modifiers:0 window:ctrl.window];
    if (ctrl.boardView.focusedSlotID != 2 || ctrl.boardView.focusedCardIndex != topCidx - 1) {
        fprintf(stderr, "FAIL [treize-kbd]: Right did not reach card %d (got slot=%d cidx=%d)\n",
                topCidx - 1, ctrl.boardView.focusedSlotID, ctrl.boardView.focusedCardIndex);
        return 1;
    }
    [self sendSyntheticKey:@" " keyCode:49 modifiers:0 window:ctrl.window];
    if (bs_engine_get_slot(trkEng, 2)->card_count != trkCountBefore - 2u || ctrl.boardView.hasKeyboardPickup) {
        fprintf(stderr, "FAIL [treize-kbd]: valid same-pile pairing failed\n");
        return 1;
    }
    printf("SMOKE OK: Keyboard Treize (wrong-card same-pile refusal + valid sel_card_index-1 pairing %zu -> %zu)\n",
           trkCountBefore, trkCountBefore - 2u);

    /* 8. Blocked keyboard gameplay during FreeCell delayed-call autoplay */
    [ctrl loadGame:@"freecell" seed:fcSeed];
    [ctrl.window makeFirstResponder:ctrl.boardView];
    [self navigateViaArrowsToSlotID:0 controller:ctrl];
    [ctrl boardViewDidMoveFromSlot:fcSrc toSlot:fcDst cardCount:1];
    if (![ctrl isBoardInteractionBlocked]) {
        fprintf(stderr, "FAIL [autoplay-kbd]: expected interaction blocked during delayed-call\n");
        return 1;
    }
    NSUInteger scBlockedBefore = ctrl.boardView.singleClickDispatchCount;
    NSUInteger dcBlockedBefore = ctrl.boardView.doubleClickDispatchCount;
    int focusSlotBlockedBefore = ctrl.boardView.focusedSlotID;
    [self sendSyntheticKey:[NSString stringWithFormat:@"%C", (unichar)NSRightArrowFunctionKey] keyCode:124 modifiers:0 window:ctrl.window];
    [self sendSyntheticKey:@" " keyCode:49 modifiers:0 window:ctrl.window];
    [self sendSyntheticKey:@"\r" keyCode:36 modifiers:0 window:ctrl.window];
    [self sendSyntheticKey:@"\r" keyCode:36 modifiers:NSEventModifierFlagShift window:ctrl.window];
    if (ctrl.boardView.singleClickDispatchCount != scBlockedBefore ||
        ctrl.boardView.doubleClickDispatchCount != dcBlockedBefore ||
        ctrl.boardView.hasKeyboardPickup ||
        ctrl.boardView.focusedSlotID != focusSlotBlockedBefore) {
        fprintf(stderr, "FAIL [autoplay-kbd]: keyboard gameplay was NOT blocked during autoplay\n");
        return 1;
    }
    int blkTicks = 0;
    while ([ctrl isBoardInteractionBlocked] && blkTicks < 40) {
        [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.07]];
        blkTicks++;
    }
    printf("SMOKE OK: Keyboard actions blocked during FreeCell delayed-call autoplay\n");

    /* 9. Deterministic Win + Stats Store + Injected Clock (Restart, Undo/Redo, Streak Break, Reset) */
    uint64_t elimWinSeed = 0;
    for (uint64_t s = 1; s <= 150 && elimWinSeed == 0; ++s) {
        [ctrl loadGame:@"eliminator" seed:s];
        const bs_engine_t *ee = [ctrl engineHandle];
        for (int iter = 0; iter < 64; ++iter) {
            if (bs_engine_get_state(ee) == BS_STATE_WON) {
                elimWinSeed = s;
                break;
            }
            bool moved = false;
            /* Prefer non-empty foundations first so empty foundations stay in reserve. */
            for (int pass = 0; pass < 2 && !moved; ++pass) {
                for (int tab = 6; tab <= 9 && !moved; ++tab) {
                    if (bs_engine_get_slot(ee, (size_t)tab)->card_count == 0) continue;
                    for (int f = 0; f <= 5 && !moved; ++f) {
                        bool isEmpty = (bs_engine_get_slot(ee, (size_t)f)->card_count == 0);
                        if ((pass == 0 && isEmpty) || (pass == 1 && !isEmpty)) continue;
                        bool okDrop = false;
                        bs_engine_drop_valid((bs_engine_t *)ee, tab, f, 1, &okDrop);
                        if (okDrop && bs_engine_move_cards((bs_engine_t *)ee, tab, f, 1) == BS_OK) {
                            moved = true;
                        }
                    }
                }
            }
            if (!moved) break;
        }
        if (bs_engine_get_state(ee) == BS_STATE_WON) {
            elimWinSeed = s;
        }
    }
    if (elimWinSeed == 0) {
        fprintf(stderr, "FAIL [stats]: could not find winnable eliminator seed in 1..150\n");
        return 1;
    }

    __block NSTimeInterval fakeClock = 1000.0;
    ctrl.statsStore.clockProvider = ^NSTimeInterval {
        return fakeClock;
    };
    [ctrl.statsStore resetAllStatsWithCurrentlyWon:NO];

    /* Also attach sound spy and verify all 4 WAV buffers */
    NSMutableArray<NSNumber *> *routedCues = [NSMutableArray array];
    ctrl.soundEngine.enabled = YES;
    ctrl.soundEngine.playbackSpy = ^(BSSoundCue cue, NSData * _Nonnull wavData) {
        (void)wavData;
        [routedCues addObject:@(cue)];
    };
    for (int c = BSSoundCueMove; c <= BSSoundCueWin; ++c) {
        if (![self verifyWavData:[ctrl.soundEngine wavDataForCue:(BSSoundCue)c]
                           label:[NSString stringWithFormat:@"cue-%d", c]]) {
            return 1;
        }
    }

    /* Verify BSSoundCueDeal via auld-lang-syne dealAction: */
    [ctrl loadGame:@"auld-lang-syne" seed:1ULL];
    [ctrl dealAction:nil];
    if (routedCues.lastObject.integerValue != BSSoundCueDeal) {
        fprintf(stderr, "FAIL [sound]: dealAction did not route BSSoundCueDeal\n");
        return 1;
    }

    [ctrl loadGame:@"eliminator" seed:elimWinSeed];
    uint64_t scoredDeal1 = ctrl.statsStore.scoredDealId;

    /* Rejected move must NOT increment played, and MUST route BSSoundCueRejected */
    if ([ctrl boardViewDidMoveFromSlot:6 toSlot:7 cardCount:1] != BS_REJECTED) {
        fprintf(stderr, "FAIL [stats]: expected BS_REJECTED on tableau->tableau move in eliminator\n");
        return 1;
    }
    BSGameStatsEntry *stEntry = [ctrl.statsStore entryForGame:@"eliminator"];
    if ((stEntry && stEntry.played != 0) || routedCues.lastObject.integerValue != BSSoundCueRejected) {
        fprintf(stderr, "FAIL [stats]: rejected move incremented played or missed sound cue\n");
        return 1;
    }

    /* First accepted action at t=1000.0 -> played=1, BSSoundCueMove */
    bool firstMoved = false;
    for (int tab = 6; tab <= 9 && !firstMoved; ++tab) {
        if ([ctrl boardViewQueryDropValidFromSlot:tab toSlot:0 cardCount:1]) {
            if ([ctrl boardViewDidMoveFromSlot:tab toSlot:0 cardCount:1] == BS_OK) {
                firstMoved = true;
            }
        }
    }
    stEntry = [ctrl.statsStore entryForGame:@"eliminator"];
    if (!firstMoved || !stEntry || stEntry.played != 1 || stEntry.won != 0 ||
        routedCues.lastObject.integerValue != BSSoundCueMove) {
        fprintf(stderr, "FAIL [stats]: first accepted move did not record played=1 or sound cue\n");
        return 1;
    }

    /* Advance clock to 1012.0 and Restart -> scoredDealId unchanged, played stays 1, monotonic elapsed=12 */
    fakeClock = 1012.0;
    [ctrl restartDeal:nil];
    stEntry = [ctrl.statsStore entryForGame:@"eliminator"];
    if (ctrl.statsStore.scoredDealId != scoredDeal1 ||
        stEntry.played != 1 ||
        [ctrl.statsStore currentElapsedSeconds] != 12) {
        fprintf(stderr, "FAIL [stats]: Restart broke scoredDealId/played/monotonic clock (dealId=%llu vs %llu, played=%ld, elapsed=%ld)\n",
                (unsigned long long)ctrl.statsStore.scoredDealId, (unsigned long long)scoredDeal1,
                (long)stEntry.played, (long)[ctrl.statsStore currentElapsedSeconds]);
        return 1;
    }

    /* Advance clock to 1025.0 and play through controller to BS_STATE_WON */
    fakeClock = 1025.0;
    const bs_engine_t *eEng = [ctrl engineHandle];
    for (int iter = 0; iter < 64 && bs_engine_get_state(eEng) != BS_STATE_WON; ++iter) {
        bool moved = false;
        for (int pass = 0; pass < 2 && !moved; ++pass) {
            for (int tab = 6; tab <= 9 && !moved; ++tab) {
                if (bs_engine_get_slot(eEng, (size_t)tab)->card_count == 0) continue;
                for (int f = 0; f <= 5 && !moved; ++f) {
                    bool isEmpty = (bs_engine_get_slot(eEng, (size_t)f)->card_count == 0);
                    if ((pass == 0 && isEmpty) || (pass == 1 && !isEmpty)) continue;
                    if ([ctrl boardViewQueryDropValidFromSlot:tab toSlot:f cardCount:1]) {
                        if ([ctrl boardViewDidMoveFromSlot:tab toSlot:f cardCount:1] == BS_OK) {
                            moved = true;
                        }
                    }
                }
            }
        }
        if (!moved) break;
    }
    if (bs_engine_get_state(eEng) != BS_STATE_WON || ![ctrl isBannerVisible]) {
        fprintf(stderr, "FAIL [stats]: deterministic win did not complete\n");
        return 1;
    }
    stEntry = [ctrl.statsStore entryForGame:@"eliminator"];
    if (stEntry.played != 1 || stEntry.won != 1 || stEntry.currentStreak != 1 || stEntry.bestStreak != 1 ||
        stEntry.bestTimeSeconds != 25 || !stEntry.hasBestScore || stEntry.bestScore <= 0 ||
        routedCues.lastObject.integerValue != BSSoundCueWin) {
        fprintf(stderr, "FAIL [stats]: win metrics wrong (p=%ld w=%ld cs=%ld bs=%ld bt=%ld bsc=%ld cue=%ld)\n",
                (long)stEntry.played, (long)stEntry.won, (long)stEntry.currentStreak,
                (long)stEntry.bestStreak, (long)stEntry.bestTimeSeconds,
                (long)stEntry.bestScore, (long)routedCues.lastObject.integerValue);
        return 1;
    }
    NSString *bannerSub = [ctrl bannerSubtitleText];
    if (![bannerSub containsString:@"00:25"] || ![bannerSub containsString:@"New Best Time!"] ||
        ![bannerSub containsString:@"Score:"]) {
        fprintf(stderr, "FAIL [stats]: win banner missing time/score/badge: '%s'\n", bannerSub.UTF8String);
        return 1;
    }

    /* Undo + Redo after win at t=1099.0 must NOT double-count win or replay win chime */
    fakeClock = 1099.0;
    NSUInteger cuesBeforeUndoRedo = routedCues.count;
    [ctrl undoAction:nil];
    [ctrl redoAction:nil];
    stEntry = [ctrl.statsStore entryForGame:@"eliminator"];
    if (stEntry.played != 1 || stEntry.won != 1 || stEntry.currentStreak != 1 ||
        stEntry.bestTimeSeconds != 25 || routedCues.count != cuesBeforeUndoRedo) {
        fprintf(stderr, "FAIL [stats]: Undo+Redo after win mutated stats or replayed sound\n");
        return 1;
    }

    /* New Deal -> make 1 accepted move -> Switch Game breaks outgoing streak ONLY */
    [ctrl newDealWithSeed:elimWinSeed];
    [ctrl boardViewDidMoveFromSlot:6 toSlot:0 cardCount:1];
    [ctrl loadGame:@"klondike" seed:1ULL];
    stEntry = [ctrl.statsStore entryForGame:@"eliminator"];
    if (stEntry.played != 2 || stEntry.won != 1 || stEntry.currentStreak != 0 || stEntry.bestStreak != 1) {
        fprintf(stderr, "FAIL [stats]: abandoning un-won deal did not break streak cleanly\n");
        return 1;
    }

    /* Sound mute check */
    NSUInteger cuesBeforeMute = routedCues.count;
    [ctrl toggleSoundEffectsAction:nil];
    [ctrl boardViewDidClickSlot:0];
    if (routedCues.count != cuesBeforeMute || ctrl.soundEngine.actualPlaybackCount != 0) {
        fprintf(stderr, "FAIL [sound]: muted sound still routed cues or played NSSound\n");
        return 1;
    }
    [ctrl toggleSoundEffectsAction:nil];
    ctrl.soundEngine.playbackSpy = nil;
    printf("SMOKE OK: Deterministic win, stats lifecycle (Restart/Undo/Redo/Streak), banner, WAV & sound spy (0 actual playbacks)\n");

    /* 10. Picker tabs & Favorites filtering + Stats window */
    [ctrl.statsStore setFavorite:YES forGame:@"klondike"];
    [ctrl.statsStore setFavorite:YES forGame:@"athena"];
    BSGamePickerController *picker = [ctrl ensurePickerController];
    [picker selectFilterTab:BSPickerTabAll];
    NSArray<NSString *> *allIDs = [picker visibleRowGameIDs];
    if ([NSSet setWithArray:allIDs].count != 91u) {
        fprintf(stderr, "FAIL [picker]: All tab expected 91 unique games, got %lu\n",
                (unsigned long)[NSSet setWithArray:allIDs].count);
        return 1;
    }
    [picker selectFilterTab:BSPickerTabFlagships];
    NSArray<NSString *> *flagIDs = [picker visibleRowGameIDs];
    if (![flagIDs isEqualToArray:@[@"klondike", @"freecell", @"spider"]]) {
        fprintf(stderr, "FAIL [picker]: Flagships tab rows wrong\n");
        return 1;
    }
    [picker selectFilterTab:BSPickerTabFavorites];
    NSArray<NSString *> *favIDs = [picker visibleRowGameIDs];
    if (favIDs.count != 2 || ![favIDs containsObject:@"athena"] || ![favIDs containsObject:@"klondike"]) {
        fprintf(stderr, "FAIL [picker]: Favorites tab rows wrong\n");
        return 1;
    }
    [picker selectFilterTab:BSPickerTabRecent];
    NSArray<NSString *> *recIDs = [picker visibleRowGameIDs];
    if (recIDs.count == 0 || ![recIDs.firstObject isEqualToString:@"klondike"]) {
        fprintf(stderr, "FAIL [picker]: Recent tab rows wrong\n");
        return 1;
    }
    BSStatsWindowController *statsWin = [ctrl ensureStatsWindowController];
    if (!statsWin.window) {
        fprintf(stderr, "FAIL [stats-win]: window nil\n");
        return 1;
    }
    printf("SMOKE OK: Picker tabs (All=91, Flagships=3, Favorites=2, Recent) & Stats panel\n");

    /* 11. Active deck switching: neoclassical_4_color & minimum_dark screenshots */
    if (![ctrl selectDeckByName:@"neoclassical_4_color"]) {
        fprintf(stderr, "FAIL [deck]: failed loading neoclassical_4_color\n");
        return 1;
    }
    [ctrl loadGame:@"klondike" seed:1ULL];
    NSData *k4cPNG = [ctrl.boardView renderPNGSnapshotWithSize:NSMakeSize(1280, 800)];
    if (![self verifyPNGNonBlank:k4cPNG label:@"klondike_4color"]) return 1;
    [k4cPNG writeToFile:[outDir stringByAppendingPathComponent:@"klondike_4color.png"] atomically:YES];

    if (![ctrl selectDeckByName:@"minimum_dark"]) {
        fprintf(stderr, "FAIL [deck]: failed loading minimum_dark\n");
        return 1;
    }
    [ctrl loadGame:@"freecell" seed:1ULL];
    NSData *fcDarkPNG = [ctrl.boardView renderPNGSnapshotWithSize:NSMakeSize(1280, 800)];
    if (![self verifyPNGNonBlank:fcDarkPNG label:@"freecell_dark"]) return 1;
    [fcDarkPNG writeToFile:[outDir stringByAppendingPathComponent:@"freecell_dark.png"] atomically:YES];
    printf("SMOKE OK: Decks neoclassical_4_color & minimum_dark rendered (klondike_4color.png, freecell_dark.png)\n");

    NSUInteger writes = ctrl.statsStore.defaultsWriteCount;
    NSUInteger plays = ctrl.soundEngine.actualPlaybackCount;
    [ctrl shutdownEngine];

    NSDictionary *prefsAfter = [[NSUserDefaults standardUserDefaults]
        persistentDomainForName:@"com.bettersolitaire.app"];
    BOOL prefsMatch = ((prefsBefore == nil && prefsAfter == nil) ||
                       (prefsBefore != nil && [prefsBefore isEqualToDictionary:prefsAfter]));
    if (writes != 0 || plays != 0 || !prefsMatch) {
        fprintf(stderr, "FAIL [isolation]: writes=%lu plays=%lu prefsMatch=%d\n",
                (unsigned long)writes, (unsigned long)plays, prefsMatch);
        return 1;
    }
    printf("SMOKE OK: Zero real NSUserDefaults writes and zero audio playback calls verified\n");
    printf("ALL SMOKE TESTS PASSED\n");
    return 0;
}

#pragma mark - App Lifecycle

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;

    if (self.verifyBundleGameID.length > 0) {
        int rc = [self runVerifyBundleGame:self.verifyBundleGameID];
        exit(rc);
    }

    if (self.smokeTestOutDir.length > 0) {
        int rc = [self runSmokeTest:self.smokeTestOutDir];
        exit(rc);
    }

    NSString *gamesDir = [self resolveGamesDirectoryForInteractiveLaunch];
    if (!gamesDir) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"Missing Game Scripts";
        alert.informativeText = @"Could not locate bundled AisleRiot Scheme scripts.";
        [alert runModal];
        [NSApp terminate:nil];
        return;
    }

    self.gameController = [[BSGameController alloc] initWithGamesDirectory:gamesDir];
    [self buildMainMenuForController:self.gameController];

    NSString *lastGame = [[NSUserDefaults standardUserDefaults] stringForKey:@"BSLastGameID"];
    if (!lastGame || !bs_catalog_contains(lastGame.UTF8String)) {
        lastGame = @"klondike";
    }
    [self.gameController loadGame:lastGame seed:0];
    [self.gameController.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    (void)notification;
    [self.gameController shutdownEngine];
}

@end
