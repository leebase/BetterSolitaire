#import <Cocoa/Cocoa.h>
#import "BSDeckCache.h"
#include "bs_engine.h"
#include "bs_layout.h"

NS_ASSUME_NONNULL_BEGIN

@protocol BSBoardControllerDelegate <NSObject>
- (nullable const bs_engine_t *)engineForBoardView;
- (BOOL)isBoardInteractionBlocked;
- (BOOL)boardViewQueryDragValidForSlot:(int)slotID cardCount:(size_t)cardCount;
- (BOOL)boardViewQueryDropValidFromSlot:(int)srcSlotID toSlot:(int)dstSlotID cardCount:(size_t)cardCount;
- (bs_status_t)boardViewDidMoveFromSlot:(int)srcSlotID toSlot:(int)dstSlotID cardCount:(size_t)cardCount;
- (void)boardViewDidClickSlot:(int)slotID;
- (void)boardViewDidDoubleClickSlot:(int)slotID;
@end

@interface BSBoardView : NSView

@property (nonatomic, weak, nullable) id<BSBoardControllerDelegate> delegate;
@property (nonatomic, strong) BSDeckCache *deckCache;
@property (nonatomic, assign) BSFeltTheme feltTheme;
@property (nonatomic, assign, readonly) const bs_board_layout_t *currentLayout;
@property (nonatomic, assign, readonly) NSUInteger singleClickDispatchCount;
@property (nonatomic, assign, readonly) NSUInteger doubleClickDispatchCount;

/* Keyboard navigation & pickup observable state */
@property (nonatomic, assign, readonly) BOOL focusVisible;
@property (nonatomic, assign, readonly) int focusedSlotID;
@property (nonatomic, assign, readonly) int focusedCardIndex;
@property (nonatomic, assign, readonly) BOOL hasKeyboardPickup;
@property (nonatomic, assign, readonly) int pickupSlotID;
@property (nonatomic, assign, readonly) int pickupCardIndex;
@property (nonatomic, assign, readonly) size_t pickupDragCount;

- (instancetype)initWithFrame:(NSRect)frameRect deckCache:(BSDeckCache *)deckCache;
- (void)reloadLayoutAndDisplay;
- (void)cancelActiveGesture;
- (void)clearKeyboardPickup;
- (void)clearKeyboardFocus;
- (nullable NSData *)renderPNGSnapshotWithSize:(NSSize)size;
+ (nullable NSData *)renderCardSpecialsStripPNGWithDeckCache:(BSDeckCache *)deckCache
                                                   feltTheme:(BSFeltTheme)theme
                                                        size:(NSSize)size;

@end

NS_ASSUME_NONNULL_END
