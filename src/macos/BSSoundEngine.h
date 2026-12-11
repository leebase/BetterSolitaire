#import <Cocoa/Cocoa.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, BSSoundCue) {
    BSSoundCueMove = 0,
    BSSoundCueDeal = 1,
    BSSoundCueRejected = 2,
    BSSoundCueWin = 3
};

@interface BSSoundEngine : NSObject

@property (nonatomic, assign) BOOL enabled;
@property (nonatomic, assign, readonly) BOOL headlessMode;
@property (nonatomic, assign, readonly) NSUInteger actualPlaybackCount;
@property (nonatomic, copy, nullable) void (^playbackSpy)(BSSoundCue cue, NSData *wavData);

- (instancetype)initWithHeadlessMode:(BOOL)headlessMode;
- (NSData *)wavDataForCue:(BSSoundCue)cue;
- (void)playCue:(BSSoundCue)cue;
- (void)stopActiveSound;

@end

NS_ASSUME_NONNULL_END
