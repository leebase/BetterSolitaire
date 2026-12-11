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
        initWithString:@"BetterSolitaire (Phase 1)\n"
                       @"91 Solitaire games derived from GNOME AisleRiot (GPL-3.0-or-later).\n"
                       @"Embedded Scheme runtime: s7 (0BSD).\n"
                       @"Card decks: Anglo Poker, Simplistic, Tango Nuevo, Minimum (LGPL-3.0+ / GPL-3.0+ / CC0)."];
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
    [ctrl shutdownEngine];
    bs_engine_destroy(eng);
    if (!ok) return 1;

    printf("VERIFY BUNDLE OK: %s (games=%s, decks=%s, slots=%zu)\n",
           gameID.UTF8String, gamesDir.UTF8String, decksDir.UTF8String,
           ctrl.boardView.currentLayout->slot_count);
    return 0;
}

#pragma mark - --smoke-test

- (int)runSmokeTest:(NSString *)outDir {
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

    [ctrl shutdownEngine];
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
