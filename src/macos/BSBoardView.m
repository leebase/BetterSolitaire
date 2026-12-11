#import "BSBoardView.h"

#include <math.h>

typedef NS_ENUM(NSInteger, BSGestureState) {
    BSGestureIdle = 0,
    BSGesturePressed = 1,
    BSGestureDragging = 2
};

@interface BSBoardView () {
    bs_board_layout_t _layout;
}

@property (nonatomic, assign) BSGestureState gestureState;
@property (nonatomic, assign) NSPoint pressPoint;
@property (nonatomic, assign) NSPoint currentPoint;
@property (nonatomic, assign) int pressedSlotID;
@property (nonatomic, assign) int pressedCardIndex;
@property (nonatomic, assign) bs_card_t pressedCardValue;
@property (nonatomic, assign) BOOL dragValid;
@property (nonatomic, strong) NSMutableData *draggedCardsData;
@property (nonatomic, assign) NSPoint dragAnchorOffset;
@property (nonatomic, assign) double dragStepX;
@property (nonatomic, assign) double dragStepY;
@property (nonatomic, assign) int highlightedDropSlotID;
@property (nonatomic, assign) BOOL consumeNextMouseUp;

@property (nonatomic, assign) BOOL hasLastClickIdentity;
@property (nonatomic, assign) int lastClickSlotID;
@property (nonatomic, assign) int lastClickCardIndex;
@property (nonatomic, assign) bs_card_t lastClickCardValue;
@property (nonatomic, assign, readwrite) NSUInteger singleClickDispatchCount;
@property (nonatomic, assign, readwrite) NSUInteger doubleClickDispatchCount;

@property (nonatomic, assign, readwrite) BOOL focusVisible;
@property (nonatomic, assign, readwrite) int focusedSlotID;
@property (nonatomic, assign, readwrite) int focusedCardIndex;
@property (nonatomic, assign, readwrite) BOOL hasKeyboardPickup;
@property (nonatomic, assign, readwrite) int pickupSlotID;
@property (nonatomic, assign, readwrite) int pickupCardIndex;
@property (nonatomic, assign, readwrite) size_t pickupDragCount;
@property (nonatomic, assign) bs_card_t pickupCardValue;

@end

@implementation BSBoardView

- (instancetype)initWithFrame:(NSRect)frameRect deckCache:(BSDeckCache *)deckCache {
    self = [super initWithFrame:frameRect];
    if (self) {
        bs_layout_init(&_layout);
        _deckCache = deckCache;
        _feltTheme = BSFeltThemeEmerald;
        _gestureState = BSGestureIdle;
        _pressedSlotID = -1;
        _pressedCardIndex = -1;
        _highlightedDropSlotID = -1;
        _lastClickSlotID = -1;
        _lastClickCardIndex = -1;
        _focusedSlotID = -1;
        _focusedCardIndex = -1;
        _pickupSlotID = -1;
        _pickupCardIndex = -1;
        _draggedCardsData = [NSMutableData data];
        [self setAccessibilityElement:YES];
        [self setAccessibilityRole:NSAccessibilityGroupRole];
        [self setAccessibilityLabel:@"Solitaire game board"];
    }
    return self;
}

- (void)dealloc {
    bs_layout_free(&_layout);
}

- (BOOL)isFlipped {
    return YES;
}

- (BOOL)acceptsFirstResponder {
    return YES;
}

- (BOOL)acceptsFirstMouse:(NSEvent *)event {
    (void)event;
    return YES;
}

- (const bs_board_layout_t *)currentLayout {
    return &_layout;
}

- (void)setFrameSize:(NSSize)newSize {
    [super setFrameSize:newSize];
    [self recomputeLayout];
}

- (void)recomputeLayout {
    const bs_engine_t *engine = [self.delegate engineForBoardView];
    if (!engine) {
        _layout.slot_count = 0;
        return;
    }
    NSSize sz = self.bounds.size;
    if (sz.width <= 0.0 || sz.height <= 0.0) {
        return;
    }
    int hiddenSlot = -1;
    size_t hiddenCount = 0;
    if (self.gestureState == BSGestureDragging && self.draggedCardsData.length > 0) {
        hiddenSlot = self.pressedSlotID;
        hiddenCount = self.draggedCardsData.length / sizeof(bs_card_t);
    }
    CGFloat aspect = self.deckCache.cardAspect > 0.0 ? self.deckCache.cardAspect : (240.0 / 336.0);
    bs_layout_compute(&_layout, engine, (double)sz.width, (double)sz.height, (double)aspect, hiddenSlot, hiddenCount);
    [self revalidateKeyboardFocusAndPickupWithEngine:engine];
}

- (void)revalidateKeyboardFocusAndPickupWithEngine:(const bs_engine_t *)engine {
    if (self.focusVisible) {
        int nsid = -1, ncidx = -1;
        if (bs_layout_revalidate_focus(&_layout, self.focusedSlotID, self.focusedCardIndex, &nsid, &ncidx)) {
            self.focusedSlotID = nsid;
            self.focusedCardIndex = ncidx;
        } else {
            self.focusVisible = NO;
            self.focusedSlotID = -1;
            self.focusedCardIndex = -1;
        }
    }

    if (self.hasKeyboardPickup) {
        BOOL validPickup = NO;
        const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&_layout, self.pickupSlotID);
        if (ls && ls->visible && self.pickupCardIndex >= 0 && engine) {
            const bs_slot_t *es = bs_engine_get_slot(engine, ls->slot_index);
            if (es && (size_t)self.pickupCardIndex < es->card_count) {
                size_t rem = es->card_count - (size_t)self.pickupCardIndex;
                if (rem == self.pickupDragCount && es->cards[self.pickupCardIndex] == self.pickupCardValue) {
                    validPickup = YES;
                }
            }
        }
        if (!validPickup) {
            self.hasKeyboardPickup = NO;
            self.pickupSlotID = -1;
            self.pickupCardIndex = -1;
            self.pickupDragCount = 0;
            self.pickupCardValue = 0;
        }
    }
}

- (void)reloadLayoutAndDisplay {
    [self recomputeLayout];
    [self setNeedsDisplay:YES];
}

- (void)clearKeyboardPickup {
    if (!self.hasKeyboardPickup) {
        return;
    }
    self.hasKeyboardPickup = NO;
    self.pickupSlotID = -1;
    self.pickupCardIndex = -1;
    self.pickupDragCount = 0;
    self.pickupCardValue = 0;
    [self setNeedsDisplay:YES];
}

- (void)clearKeyboardFocus {
    self.focusVisible = NO;
    self.focusedSlotID = -1;
    self.focusedCardIndex = -1;
    [self setNeedsDisplay:YES];
}

- (void)cancelActiveGesture {
    self.gestureState = BSGestureIdle;
    self.pressedSlotID = -1;
    self.pressedCardIndex = -1;
    self.dragValid = NO;
    [self.draggedCardsData setLength:0];
    self.highlightedDropSlotID = -1;
    self.consumeNextMouseUp = NO;
    [self clearKeyboardPickup];
    [self reloadLayoutAndDisplay];
}

+ (void)feltColorsForTheme:(BSFeltTheme)theme
                  topColor:(NSColor * _Nonnull * _Nonnull)outTop
               bottomColor:(NSColor * _Nonnull * _Nonnull)outBottom
               accentColor:(NSColor * _Nonnull * _Nonnull)outAccent {
    switch (theme) {
        case BSFeltThemeDeepNavy:
            *outTop = [NSColor colorWithSRGBRed:0.08 green:0.16 blue:0.30 alpha:1.0];
            *outBottom = [NSColor colorWithSRGBRed:0.04 green:0.09 blue:0.18 alpha:1.0];
            *outAccent = [NSColor colorWithSRGBRed:0.45 green:0.72 blue:0.95 alpha:0.35];
            break;
        case BSFeltThemeWarmSlate:
            *outTop = [NSColor colorWithSRGBRed:0.18 green:0.20 blue:0.22 alpha:1.0];
            *outBottom = [NSColor colorWithSRGBRed:0.10 green:0.11 blue:0.13 alpha:1.0];
            *outAccent = [NSColor colorWithSRGBRed:0.86 green:0.75 blue:0.48 alpha:0.35];
            break;
        case BSFeltThemeEmerald:
        default:
            *outTop = [NSColor colorWithSRGBRed:0.07 green:0.36 blue:0.21 alpha:1.0];
            *outBottom = [NSColor colorWithSRGBRed:0.04 green:0.22 blue:0.12 alpha:1.0];
            *outAccent = [NSColor colorWithSRGBRed:0.85 green:0.74 blue:0.42 alpha:0.35];
            break;
    }
}

+ (void)drawFeltBackgroundInRect:(NSRect)bounds theme:(BSFeltTheme)theme context:(CGContextRef)ctx {
    NSColor *topColor = nil;
    NSColor *bottomColor = nil;
    NSColor *accentColor = nil;
    [self feltColorsForTheme:theme topColor:&topColor bottomColor:&bottomColor accentColor:&accentColor];

    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    NSArray *colors = @[(__bridge id)topColor.CGColor, (__bridge id)bottomColor.CGColor];
    CGFloat locs[2] = {0.0, 1.0};
    CGGradientRef grad = CGGradientCreateWithColors(cs, (__bridge CFArrayRef)colors, locs);
    if (grad) {
        CGContextDrawLinearGradient(ctx, grad, CGPointMake(0, 0), CGPointMake(0, bounds.size.height), 0);
        CGGradientRelease(grad);
    }

    /* Subtle radial highlight in center */
    CGPoint center = CGPointMake(bounds.size.width * 0.5, bounds.size.height * 0.42);
    CGFloat radius = MAX(bounds.size.width, bounds.size.height) * 0.65;
    NSColor *centerGlow = [NSColor colorWithWhite:1.0 alpha:0.055];
    NSColor *edgeShade = [NSColor colorWithWhite:0.0 alpha:0.16];
    NSArray *radColors = @[(__bridge id)centerGlow.CGColor, (__bridge id)edgeShade.CGColor];
    CGGradientRef rad = CGGradientCreateWithColors(cs, (__bridge CFArrayRef)radColors, locs);
    if (rad) {
        CGContextDrawRadialGradient(ctx, rad, center, 0.0, center, radius,
                                    kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
        CGGradientRelease(rad);
    }
    CGColorSpaceRelease(cs);
}

+ (void)drawCardImage:(nullable CGImageRef)img
               inRect:(CGRect)rect
              context:(CGContextRef)ctx
               lifted:(BOOL)lifted {
    CGFloat radius = MAX(3.0, MIN(9.0, rect.size.width * 0.055));
    CGPathRef clipPath = CGPathCreateWithRoundedRect(rect, radius, radius, NULL);

    /* Crisp card shadow */
    CGContextSaveGState(ctx);
    CGColorRef shadowColor = CGColorCreateGenericRGB(0.0, 0.0, 0.0, lifted ? 0.48 : 0.30);
    CGContextSetShadowWithColor(ctx,
                                lifted ? CGSizeMake(0.0, 8.0) : CGSizeMake(0.0, 2.0),
                                lifted ? 14.0 : 4.5,
                                shadowColor);
    CGColorRelease(shadowColor);
    CGContextAddPath(ctx, clipPath);
    CGContextSetRGBFillColor(ctx, 1.0, 1.0, 1.0, 1.0);
    CGContextFillPath(ctx);
    CGContextRestoreGState(ctx);

    /* Draw clipped high-quality card image */
    CGContextSaveGState(ctx);
    CGContextAddPath(ctx, clipPath);
    CGContextClip(ctx);
    if (img) {
        CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
        CGContextTranslateCTM(ctx, rect.origin.x, rect.origin.y + rect.size.height);
        CGContextScaleCTM(ctx, 1.0, -1.0);
        CGContextDrawImage(ctx, CGRectMake(0.0, 0.0, rect.size.width, rect.size.height), img);
    } else {
        CGContextSetRGBFillColor(ctx, 0.96, 0.96, 0.95, 1.0);
        CGContextFillRect(ctx, rect);
    }
    CGContextRestoreGState(ctx);

    /* Subtle hairline edge */
    CGContextSaveGState(ctx);
    CGContextAddPath(ctx, clipPath);
    CGContextSetRGBStrokeColor(ctx, 0.0, 0.0, 0.0, 0.18);
    CGContextSetLineWidth(ctx, 0.75);
    CGContextStrokePath(ctx);
    CGContextRestoreGState(ctx);

    CGPathRelease(clipPath);
}

- (void)drawEmptySlot:(const bs_layout_slot_t *)ls inContext:(CGContextRef)ctx {
    CGRect r = CGRectMake(ls->slot_rect.x, ls->slot_rect.y, ls->slot_rect.w, ls->slot_rect.h);
    CGFloat radius = MAX(3.0, MIN(9.0, r.size.width * 0.055));
    CGPathRef path = CGPathCreateWithRoundedRect(r, radius, radius, NULL);

    CGContextSaveGState(ctx);
    CGContextAddPath(ctx, path);
    CGContextSetRGBFillColor(ctx, 0.0, 0.0, 0.0, 0.14);
    CGContextFillPath(ctx);

    CGContextAddPath(ctx, path);
    CGContextSetRGBStrokeColor(ctx, 1.0, 1.0, 1.0, 0.24);
    CGContextSetLineWidth(ctx, 1.25);
    CGContextStrokePath(ctx);

    /* Subtle inner symbol for Foundation / Stock */
    if (ls->type == BS_SLOT_FOUNDATION || ls->type == BS_SLOT_STOCK) {
        NSString *glyph = (ls->type == BS_SLOT_FOUNDATION) ? @"A" : @"↻";
        CGFloat fontSize = MAX(14.0, r.size.width * 0.26);
        NSFont *font = [NSFont systemFontOfSize:fontSize weight:NSFontWeightMedium];
        NSDictionary *attrs = @{
            NSFontAttributeName: font,
            NSForegroundColorAttributeName: [NSColor colorWithWhite:1.0 alpha:0.22]
        };
        NSSize gSize = [glyph sizeWithAttributes:attrs];
        NSPoint gp = NSMakePoint(r.origin.x + (r.size.width - gSize.width) * 0.5,
                                 r.origin.y + (r.size.height - gSize.height) * 0.5);
        [glyph drawAtPoint:gp withAttributes:attrs];
    }
    CGContextRestoreGState(ctx);
    CGPathRelease(path);
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
    if (!ctx) return;

    [BSBoardView drawFeltBackgroundInRect:self.bounds theme:self.feltTheme context:ctx];

    for (size_t i = 0; i < _layout.slot_count; ++i) {
        const bs_layout_slot_t *ls = &_layout.slots[i];
        if (!ls->visible) continue;
        [self drawEmptySlot:ls inContext:ctx];
    }

    for (size_t i = 0; i < _layout.slot_count; ++i) {
        const bs_layout_slot_t *ls = &_layout.slots[i];
        if (!ls->visible) continue;
        for (size_t k = 0; k < ls->visible_count; ++k) {
            const bs_layout_card_t *lc = &ls->cards[k];
            CGRect r = CGRectMake(lc->rect.x, lc->rect.y, lc->rect.w, lc->rect.h);
            CGImageRef img = [self.deckCache cgImageForCard:lc->card];
            [BSBoardView drawCardImage:img inRect:r context:ctx lifted:NO];
        }

        if (self.gestureState == BSGestureDragging && ls->slot_id == self.highlightedDropSlotID) {
            CGRect hr = (ls->visible_count > 0)
                ? CGRectMake(ls->cards[ls->visible_count - 1u].rect.x,
                             ls->cards[ls->visible_count - 1u].rect.y,
                             ls->cards[ls->visible_count - 1u].rect.w,
                             ls->cards[ls->visible_count - 1u].rect.h)
                : CGRectMake(ls->slot_rect.x, ls->slot_rect.y, ls->slot_rect.w, ls->slot_rect.h);
            hr = CGRectInset(hr, -2.0, -2.0);
            CGFloat radius = MAX(4.0, MIN(11.0, hr.size.width * 0.065));
            CGPathRef hp = CGPathCreateWithRoundedRect(hr, radius, radius, NULL);
            CGContextSaveGState(ctx);
            CGContextAddPath(ctx, hp);
            CGContextSetRGBStrokeColor(ctx, 1.0, 0.85, 0.25, 0.92);
            CGContextSetLineWidth(ctx, 3.0);
            CGContextStrokePath(ctx);
            CGContextRestoreGState(ctx);
            CGPathRelease(hp);
        }
    }

    /* Draw floating dragged cards on top */
    if (self.gestureState == BSGestureDragging && self.draggedCardsData.length > 0) {
        const bs_card_t *cards = (const bs_card_t *)self.draggedCardsData.bytes;
        size_t count = self.draggedCardsData.length / sizeof(bs_card_t);
        double baseX = self.currentPoint.x - self.dragAnchorOffset.x;
        double baseY = self.currentPoint.y - self.dragAnchorOffset.y;
        for (size_t k = 0; k < count; ++k) {
            CGRect cr = CGRectMake(baseX + (double)k * self.dragStepX,
                                   baseY + (double)k * self.dragStepY,
                                   _layout.card_w,
                                   _layout.card_h);
            CGImageRef img = [self.deckCache cgImageForCard:cards[k]];
            [BSBoardView drawCardImage:img inRect:cr context:ctx lifted:YES];
        }
    }

    /* Draw keyboard pickup highlight */
    if (self.hasKeyboardPickup && self.pickupSlotID >= 0 && self.pickupCardIndex >= 0) {
        const bs_layout_slot_t *pls = bs_layout_find_slot_by_id(&_layout, self.pickupSlotID);
        if (pls && pls->visible && pls->visible_count > 0) {
            CGRect pickupRect = CGRectNull;
            for (size_t k = 0; k < pls->visible_count; ++k) {
                if ((int)pls->cards[k].card_index >= self.pickupCardIndex) {
                    CGRect cr = CGRectMake(pls->cards[k].rect.x, pls->cards[k].rect.y,
                                           pls->cards[k].rect.w, pls->cards[k].rect.h);
                    pickupRect = CGRectIsNull(pickupRect) ? cr : CGRectUnion(pickupRect, cr);
                }
            }
            if (!CGRectIsNull(pickupRect)) {
                CGRect hr = CGRectInset(pickupRect, -2.5, -2.5);
                CGFloat radius = MAX(4.0, MIN(11.0, hr.size.width * 0.065));
                CGPathRef hp = CGPathCreateWithRoundedRect(hr, radius, radius, NULL);
                CGContextSaveGState(ctx);
                CGContextAddPath(ctx, hp);
                CGContextSetRGBFillColor(ctx, 1.0, 0.85, 0.25, 0.14);
                CGContextFillPath(ctx);
                CGContextAddPath(ctx, hp);
                CGContextSetRGBStrokeColor(ctx, 1.0, 0.85, 0.20, 0.96);
                CGContextSetLineWidth(ctx, 3.0);
                CGContextStrokePath(ctx);
                CGContextRestoreGState(ctx);
                CGPathRelease(hp);
            }
        }
    }

    /* Draw keyboard focus ring */
    if (self.focusVisible && self.focusedSlotID >= 0) {
        const bs_layout_slot_t *fls = bs_layout_find_slot_by_id(&_layout, self.focusedSlotID);
        if (fls && fls->visible) {
            CGRect fr = CGRectMake(fls->slot_rect.x, fls->slot_rect.y, fls->slot_rect.w, fls->slot_rect.h);
            if (self.focusedCardIndex >= 0) {
                for (size_t k = 0; k < fls->visible_count; ++k) {
                    if ((int)fls->cards[k].card_index == self.focusedCardIndex) {
                        fr = CGRectMake(fls->cards[k].rect.x, fls->cards[k].rect.y,
                                        fls->cards[k].rect.w, fls->cards[k].rect.h);
                        break;
                    }
                }
            }
            CGRect outer = CGRectInset(fr, -3.0, -3.0);
            CGFloat radius = MAX(4.5, MIN(12.0, outer.size.width * 0.068));
            CGPathRef fp = CGPathCreateWithRoundedRect(outer, radius, radius, NULL);
            CGContextSaveGState(ctx);
            CGContextAddPath(ctx, fp);
            CGContextSetRGBStrokeColor(ctx, 0.0, 0.0, 0.0, 0.55);
            CGContextSetLineWidth(ctx, 4.5);
            CGContextStrokePath(ctx);
            CGContextAddPath(ctx, fp);
            CGContextSetRGBStrokeColor(ctx, 0.30, 0.92, 1.0, 0.98);
            CGContextSetLineWidth(ctx, 2.5);
            CGContextStrokePath(ctx);
            CGContextRestoreGState(ctx);
            CGPathRelease(fp);
        }
    }
}

- (int)bestDropSlotForLeadRect:(bs_rect_t)leadRect dragCount:(size_t)dragCount {
    const bs_engine_t *engine = [self.delegate engineForBoardView];
    if (!engine) return -1;

    bs_drop_candidate_t cands[32];
    size_t nc = bs_layout_find_drop_candidates(&_layout, leadRect, cands, 32);
    if (nc == 0) return -1;

    uint32_t features = bs_engine_get_features(engine);
    if ((features & BS_FEATURE_DROPPABLE) != 0) {
        for (size_t i = 0; i < nc; ++i) {
            if ([self.delegate boardViewQueryDropValidFromSlot:self.pressedSlotID
                                                        toSlot:cands[i].slot_id
                                                     cardCount:dragCount]) {
                return cands[i].slot_id;
            }
        }
        return -1;
    }
    return cands[0].slot_id;
}

- (void)mouseDown:(NSEvent *)event {
    if (self.window && self.window.firstResponder != self) {
        [self.window makeFirstResponder:self];
    }
    /* Mouse takeover clears keyboard pickup & hides keyboard focus ring. */
    if (self.hasKeyboardPickup || self.focusVisible) {
        [self clearKeyboardPickup];
        [self clearKeyboardFocus];
    }

    if ([self.delegate isBoardInteractionBlocked]) {
        self.gestureState = BSGestureIdle;
        self.consumeNextMouseUp = NO;
        return;
    }

    NSPoint loc = [self convertPoint:event.locationInWindow fromView:nil];
    [self recomputeLayout];
    bs_hit_result_t hit = bs_layout_hit_test(&_layout, (double)loc.x, (double)loc.y);

    if (event.clickCount == 2) {
        BOOL qualified = NO;
        if (hit.hit && self.hasLastClickIdentity && hit.slot_id == self.lastClickSlotID) {
            if (hit.card_index >= 0) {
                const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&_layout, hit.slot_id);
                bs_card_t hitVal = 0;
                if (ls) {
                    for (size_t k = 0; k < ls->visible_count; ++k) {
                        if ((int)ls->cards[k].card_index == hit.card_index) {
                            hitVal = ls->cards[k].card;
                            break;
                        }
                    }
                }
                if (hit.card_index == self.lastClickCardIndex && hitVal == self.lastClickCardValue) {
                    qualified = YES;
                }
            } else if (self.lastClickCardIndex == -1) {
                qualified = YES;
            }
        }

        if (qualified) {
            self.consumeNextMouseUp = YES;
            self.gestureState = BSGestureIdle;
            [self.draggedCardsData setLength:0];
            self.highlightedDropSlotID = -1;
            self.hasLastClickIdentity = NO;
            self.doubleClickDispatchCount += 1;
            [self.delegate boardViewDidDoubleClickSlot:hit.slot_id];
            return;
        }
    }

    self.consumeNextMouseUp = NO;
    self.hasLastClickIdentity = NO;
    [self.draggedCardsData setLength:0];
    self.highlightedDropSlotID = -1;
    self.dragValid = NO;

    if (!hit.hit) {
        self.gestureState = BSGestureIdle;
        return;
    }

    self.gestureState = BSGesturePressed;
    self.pressPoint = loc;
    self.currentPoint = loc;
    self.pressedSlotID = hit.slot_id;
    self.pressedCardIndex = hit.card_index;
    self.pressedCardValue = 0;

    const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&_layout, hit.slot_id);
    const bs_engine_t *engine = [self.delegate engineForBoardView];
    if (hit.card_index >= 0 && ls != NULL && engine != NULL) {
        const bs_slot_t *es = bs_engine_get_slot(engine, ls->slot_index);
        if (es && (size_t)hit.card_index < es->card_count) {
            size_t count = es->card_count - (size_t)hit.card_index;
            self.pressedCardValue = es->cards[hit.card_index];
            [self.draggedCardsData appendBytes:(es->cards + hit.card_index)
                                        length:(count * sizeof(bs_card_t))];

            bs_rect_t hitRect = ls->slot_rect;
            for (size_t k = 0; k < ls->visible_count; ++k) {
                if ((int)ls->cards[k].card_index == hit.card_index) {
                    hitRect = ls->cards[k].rect;
                    break;
                }
            }
            self.dragAnchorOffset = NSMakePoint(loc.x - hitRect.x, loc.y - hitRect.y);
            self.dragStepX = ls->step_x;
            self.dragStepY = ls->step_y;
            if (count > 1 && fabs(self.dragStepX) < 0.01 && fabs(self.dragStepY) < 0.01) {
                self.dragStepY = 0.22 * _layout.card_h;
            }

            self.lastClickSlotID = hit.slot_id;
            self.lastClickCardIndex = hit.card_index;
            self.lastClickCardValue = self.pressedCardValue;
            self.hasLastClickIdentity = YES;

            self.dragValid = [self.delegate boardViewQueryDragValidForSlot:hit.slot_id cardCount:count];
            return;
        }
    }

    self.lastClickSlotID = hit.slot_id;
    self.lastClickCardIndex = -1;
    self.lastClickCardValue = 0;
    self.hasLastClickIdentity = YES;
}

- (void)mouseDragged:(NSEvent *)event {
    if (self.gestureState == BSGestureIdle || [self.delegate isBoardInteractionBlocked]) {
        return;
    }

    NSPoint loc = [self convertPoint:event.locationInWindow fromView:nil];
    self.currentPoint = loc;

    if (self.gestureState == BSGesturePressed) {
        double dist = hypot(loc.x - self.pressPoint.x, loc.y - self.pressPoint.y);
        if (dist < 4.0 || !self.dragValid || self.draggedCardsData.length == 0) {
            return;
        }
        self.gestureState = BSGestureDragging;
        [self recomputeLayout];
    }

    size_t dragCount = self.draggedCardsData.length / sizeof(bs_card_t);
    bs_rect_t leadRect = {
        (double)loc.x - (double)self.dragAnchorOffset.x,
        (double)loc.y - (double)self.dragAnchorOffset.y,
        _layout.card_w,
        _layout.card_h
    };
    self.highlightedDropSlotID = [self bestDropSlotForLeadRect:leadRect dragCount:dragCount];
    [self setNeedsDisplay:YES];
}

- (void)mouseUp:(NSEvent *)event {
    if (self.consumeNextMouseUp) {
        self.consumeNextMouseUp = NO;
        self.gestureState = BSGestureIdle;
        [self.draggedCardsData setLength:0];
        self.highlightedDropSlotID = -1;
        return;
    }

    if (self.gestureState == BSGestureIdle) {
        return;
    }

    NSPoint loc = [self convertPoint:event.locationInWindow fromView:nil];

    if (self.gestureState == BSGestureDragging) {
        int srcSlotID = self.pressedSlotID;
        size_t dragCount = self.draggedCardsData.length / sizeof(bs_card_t);
        bs_rect_t leadRect = {
            (double)loc.x - (double)self.dragAnchorOffset.x,
            (double)loc.y - (double)self.dragAnchorOffset.y,
            _layout.card_w,
            _layout.card_h
        };
        int dstSlotID = [self bestDropSlotForLeadRect:leadRect dragCount:dragCount];

        self.gestureState = BSGestureIdle;
        self.pressedSlotID = -1;
        self.pressedCardIndex = -1;
        self.dragValid = NO;
        [self.draggedCardsData setLength:0];
        self.highlightedDropSlotID = -1;

        if (dstSlotID >= 0) {
            (void)[self.delegate boardViewDidMoveFromSlot:srcSlotID toSlot:dstSlotID cardCount:dragCount];
        } else {
            [self reloadLayoutAndDisplay];
        }
        return;
    }

    int pressedSlot = self.pressedSlotID;
    self.gestureState = BSGestureIdle;
    self.pressedSlotID = -1;
    self.pressedCardIndex = -1;
    self.dragValid = NO;
    [self.draggedCardsData setLength:0];
    self.highlightedDropSlotID = -1;

    [self recomputeLayout];
    bs_hit_result_t upHit = bs_layout_hit_test(&_layout, (double)loc.x, (double)loc.y);
    if (upHit.hit && upHit.slot_id == pressedSlot) {
        self.singleClickDispatchCount += 1;
        [self.delegate boardViewDidClickSlot:pressedSlot];
    } else {
        [self setNeedsDisplay:YES];
    }
}

#pragma mark - Keyboard Navigation & Actions

- (BOOL)ensureInitialKeyboardFocus {
    if (self.focusVisible && self.focusedSlotID >= 0) {
        return YES;
    }
    [self recomputeLayout];
    int sid = -1, cidx = -1;
    if (bs_layout_revalidate_focus(&_layout, -1, -1, &sid, &cidx)) {
        self.focusVisible = YES;
        self.focusedSlotID = sid;
        self.focusedCardIndex = cidx;
        [self setNeedsDisplay:YES];
        return YES;
    }
    return NO;
}

- (void)moveKeyboardFocus:(bs_nav_dir_t)dir {
    [self recomputeLayout];
    int nsid = -1, ncidx = -1;
    int curSlot = self.focusVisible ? self.focusedSlotID : -1;
    int curCard = self.focusVisible ? self.focusedCardIndex : -1;
    if (bs_layout_nav_move(&_layout, curSlot, curCard, dir, &nsid, &ncidx)) {
        self.focusVisible = YES;
        self.focusedSlotID = nsid;
        self.focusedCardIndex = ncidx;
        [self setNeedsDisplay:YES];
    }
}

- (void)performKeyboardSpacePickupOrDrop {
    if (![self ensureInitialKeyboardFocus]) {
        return;
    }
    [self recomputeLayout];

    if (!self.hasKeyboardPickup) {
        if (self.focusedCardIndex < 0) {
            return;
        }
        const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&_layout, self.focusedSlotID);
        const bs_engine_t *engine = [self.delegate engineForBoardView];
        if (!ls || !ls->visible || !engine) {
            return;
        }
        const bs_slot_t *es = bs_engine_get_slot(engine, ls->slot_index);
        if (!es || (size_t)self.focusedCardIndex >= es->card_count) {
            return;
        }
        size_t dragCount = es->card_count - (size_t)self.focusedCardIndex;
        if ([self.delegate boardViewQueryDragValidForSlot:self.focusedSlotID cardCount:dragCount]) {
            self.hasKeyboardPickup = YES;
            self.pickupSlotID = self.focusedSlotID;
            self.pickupCardIndex = self.focusedCardIndex;
            self.pickupDragCount = dragCount;
            self.pickupCardValue = es->cards[self.focusedCardIndex];
            [self setNeedsDisplay:YES];
        }
        return;
    }

    int srcSlot = self.pickupSlotID;
    int srcCardIdx = self.pickupCardIndex;
    size_t dragCount = self.pickupDragCount;

    if (self.focusedSlotID == srcSlot) {
        if (self.focusedCardIndex == srcCardIdx) {
            [self clearKeyboardPickup];
            return;
        }
        if (self.focusedCardIndex == srcCardIdx - 1 && srcCardIdx > 0) {
            [self clearKeyboardPickup];
            (void)[self.delegate boardViewDidMoveFromSlot:srcSlot toSlot:srcSlot cardCount:dragCount];
            return;
        }
        /* Same-slot drop on any card other than sel_card_index - 1 is refused. */
        return;
    }

    int dstSlot = self.focusedSlotID;
    [self clearKeyboardPickup];
    (void)[self.delegate boardViewDidMoveFromSlot:srcSlot toSlot:dstSlot cardCount:dragCount];
}

- (BOOL)performKeyEquivalent:(NSEvent *)event {
    if (event.type == NSEventTypeKeyDown &&
        self.window &&
        self.window.firstResponder == self &&
        (event.modifierFlags & NSEventModifierFlagCommand) != 0) {
        unichar ch = event.charactersIgnoringModifiers.length > 0
            ? [event.charactersIgnoringModifiers characterAtIndex:0]
            : 0;
        if (event.keyCode == 36 || event.keyCode == 76 || ch == '\r' || ch == '\n' || ch == 0x0003) {
            [self keyDown:event];
            return YES;
        }
    }
    return [super performKeyEquivalent:event];
}

- (void)keyDown:(NSEvent *)event {
    NSString *chars = event.charactersIgnoringModifiers ?: @"";
    unichar ch = chars.length > 0 ? [chars characterAtIndex:0] : 0;
    NSEventModifierFlags mods = event.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask;

    /* Escape cancels active pickup/drag and clears focus ring even if blocked. */
    if (event.keyCode == 53 || ch == 0x1B) {
        [self cancelActiveGesture];
        [self clearKeyboardFocus];
        return;
    }

    /* Let Tab and unrelated Cmd/Ctrl/Option shortcuts pass cleanly through the responder chain. */
    if (ch == '\t' || ch == NSBackTabCharacter ||
        (mods & (NSEventModifierFlagControl | NSEventModifierFlagOption)) != 0) {
        [super keyDown:event];
        return;
    }

    BOOL isReturn = (event.keyCode == 36 || event.keyCode == 76 || ch == '\r' || ch == '\n' || ch == 0x0003);
    if ((mods & NSEventModifierFlagCommand) != 0 && !isReturn) {
        [super keyDown:event];
        return;
    }

    if ([self.delegate isBoardInteractionBlocked]) {
        return;
    }

    if (event.keyCode == 123 || ch == NSLeftArrowFunctionKey) {
        [self moveKeyboardFocus:BS_NAV_LEFT];
        return;
    }
    if (event.keyCode == 124 || ch == NSRightArrowFunctionKey) {
        [self moveKeyboardFocus:BS_NAV_RIGHT];
        return;
    }
    if (event.keyCode == 126 || ch == NSUpArrowFunctionKey) {
        [self moveKeyboardFocus:BS_NAV_UP];
        return;
    }
    if (event.keyCode == 125 || ch == NSDownArrowFunctionKey) {
        [self moveKeyboardFocus:BS_NAV_DOWN];
        return;
    }

    if (isReturn) {
        if (![self ensureInitialKeyboardFocus]) {
            return;
        }
        int targetSlot = self.focusedSlotID;
        [self clearKeyboardPickup];
        if ((mods & (NSEventModifierFlagShift | NSEventModifierFlagCommand)) != 0) {
            self.doubleClickDispatchCount += 1;
            [self.delegate boardViewDidDoubleClickSlot:targetSlot];
        } else {
            self.singleClickDispatchCount += 1;
            [self.delegate boardViewDidClickSlot:targetSlot];
        }
        return;
    }

    if (event.keyCode == 49 || ch == ' ') {
        [self performKeyboardSpacePickupOrDrop];
        return;
    }

    [super keyDown:event];
}

+ (nullable NSData *)pngDataFromBitmapRep:(NSBitmapImageRep *)rep {
    return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

- (nullable NSData *)renderPNGSnapshotWithSize:(NSSize)size {
    NSInteger w = (NSInteger)llround(size.width);
    NSInteger h = (NSInteger)llround(size.height);
    if (w <= 0 || h <= 0) return nil;

    NSRect prevFrame = self.frame;
    [self setFrameSize:size];
    [self recomputeLayout];

    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:NULL
                      pixelsWide:w
                      pixelsHigh:h
                   bitsPerSample:8
                 samplesPerPixel:4
                        hasAlpha:YES
                        isPlanar:NO
                  colorSpaceName:NSCalibratedRGBColorSpace
                     bytesPerRow:w * 4
                    bitsPerPixel:32];
    if (!rep) {
        [self setFrameSize:prevFrame.size];
        [self recomputeLayout];
        return nil;
    }

    NSGraphicsContext *repCtx = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    CGContextRef cg = repCtx ? repCtx.CGContext : NULL;
    if (!cg) {
        [self setFrameSize:prevFrame.size];
        [self recomputeLayout];
        return nil;
    }

    CGContextSaveGState(cg);
    CGContextTranslateCTM(cg, 0.0, (CGFloat)h);
    CGContextScaleCTM(cg, 1.0, -1.0);

    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext *nsCtx = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:YES];
    [NSGraphicsContext setCurrentContext:nsCtx];
    [self drawRect:NSMakeRect(0, 0, size.width, size.height)];
    [NSGraphicsContext restoreGraphicsState];
    CGContextRestoreGState(cg);

    [self setFrameSize:prevFrame.size];
    [self recomputeLayout];

    return [BSBoardView pngDataFromBitmapRep:rep];
}

+ (nullable NSData *)renderCardSpecialsStripPNGWithDeckCache:(BSDeckCache *)deckCache
                                                   feltTheme:(BSFeltTheme)theme
                                                        size:(NSSize)size {
    NSInteger w = (NSInteger)llround(size.width);
    NSInteger h = (NSInteger)llround(size.height);
    if (w <= 0 || h <= 0) return nil;

    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc]
        initWithBitmapDataPlanes:NULL
                      pixelsWide:w
                      pixelsHigh:h
                   bitsPerSample:8
                 samplesPerPixel:4
                        hasAlpha:YES
                        isPlanar:NO
                  colorSpaceName:NSCalibratedRGBColorSpace
                     bytesPerRow:w * 4
                    bitsPerPixel:32];
    NSGraphicsContext *repCtx = rep ? [NSGraphicsContext graphicsContextWithBitmapImageRep:rep] : nil;
    CGContextRef cg = repCtx ? repCtx.CGContext : NULL;
    if (!cg) return nil;
    CGContextSaveGState(cg);
    CGContextTranslateCTM(cg, 0.0, (CGFloat)h);
    CGContextScaleCTM(cg, 1.0, -1.0);
    [NSGraphicsContext saveGraphicsState];
    [NSGraphicsContext setCurrentContext:[NSGraphicsContext graphicsContextWithCGContext:cg flipped:YES]];

    NSRect bounds = NSMakeRect(0, 0, size.width, size.height);
    [self drawFeltBackgroundInRect:bounds theme:theme context:cg];

    bs_card_t cards[4] = {
        bs_card_make(14, 3, true),  /* Ace-high (rank 14, Spade) -> Ace of Spades */
        bs_card_make(0, 3, true),   /* Black Joker */
        bs_card_make(0, 2, true),   /* Red Joker */
        bs_card_make(1, 0, false),  /* Face-down card -> back */
    };
    NSString *labels[4] = {
        @"Rank 14 (Ace-High)",
        @"Black Joker",
        @"Red Joker",
        @"Face-Down Back"
    };

    CGFloat aspect = deckCache.cardAspect > 0.0 ? deckCache.cardAspect : (240.0 / 336.0);
    CGFloat margin = 28.0;
    CGFloat gap = 24.0;
    CGFloat cardW = (size.width - 2.0 * margin - 3.0 * gap) / 4.0;
    CGFloat cardH = cardW / aspect;
    if (cardH > size.height - 90.0) {
        cardH = size.height - 90.0;
        cardW = cardH * aspect;
    }
    CGFloat totalW = 4.0 * cardW + 3.0 * gap;
    CGFloat startX = (size.width - totalW) * 0.5;
    CGFloat startY = (size.height - cardH - 28.0) * 0.5;

    NSDictionary *labelAttrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:14.0 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName: [NSColor colorWithWhite:1.0 alpha:0.92]
    };

    for (int i = 0; i < 4; ++i) {
        CGRect cr = CGRectMake(startX + (CGFloat)i * (cardW + gap), startY, cardW, cardH);
        CGImageRef img = [deckCache cgImageForCard:cards[i]];
        [self drawCardImage:img inRect:cr context:cg lifted:NO];

        NSSize ls = [labels[i] sizeWithAttributes:labelAttrs];
        [labels[i] drawAtPoint:NSMakePoint(cr.origin.x + (cr.size.width - ls.width) * 0.5,
                                           cr.origin.y + cr.size.height + 10.0)
                withAttributes:labelAttrs];
    }

    [NSGraphicsContext restoreGraphicsState];
    CGContextRestoreGState(cg);
    return [self pngDataFromBitmapRep:rep];
}

@end
