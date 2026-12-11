#import "BSSoundEngine.h"

#include <math.h>
#include <stdint.h>

static void write_le32(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void write_le16(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static NSData *synthesize_wav_pcm16(uint32_t sample_rate,
                                    size_t sample_count,
                                    double (^sample_fn)(size_t i, double t)) {
    const uint16_t channels = 1;
    const uint16_t bits_per_sample = 16;
    const uint32_t byte_rate = sample_rate * channels * (bits_per_sample / 8u);
    const uint16_t block_align = channels * (bits_per_sample / 8u);
    const uint32_t data_bytes = (uint32_t)(sample_count * sizeof(int16_t));
    const uint32_t riff_size = 36u + data_bytes;

    NSMutableData *buf = [NSMutableData dataWithLength:(44u + data_bytes)];
    uint8_t *p = (uint8_t *)buf.mutableBytes;

    memcpy(p + 0, "RIFF", 4);
    write_le32(p + 4, riff_size);
    memcpy(p + 8, "WAVE", 4);
    memcpy(p + 12, "fmt ", 4);
    write_le32(p + 16, 16u);
    write_le16(p + 20, 1u); /* PCM */
    write_le16(p + 22, channels);
    write_le32(p + 24, sample_rate);
    write_le32(p + 28, byte_rate);
    write_le16(p + 32, block_align);
    write_le16(p + 34, bits_per_sample);
    memcpy(p + 36, "data", 4);
    write_le32(p + 40, data_bytes);

    uint8_t *pcm = p + 44;
    for (size_t i = 0; i < sample_count; ++i) {
        double t = (double)i / (double)sample_rate;
        double v = sample_fn(i, t);
        if (v > 0.35) v = 0.35;
        if (v < -0.35) v = -0.35;
        long scaled = lrint(v * 32767.0);
        if (scaled > 32767L) scaled = 32767L;
        if (scaled < -32768L) scaled = -32768L;
        uint16_t u = (uint16_t)((int16_t)scaled);
        write_le16(pcm + i * 2u, u);
    }
    return [buf copy];
}

static double envelope(double t, double dur, double attack, double release) {
    if (t < 0.0 || t > dur) return 0.0;
    double env = 1.0;
    if (attack > 0.0 && t < attack) {
        env *= (t / attack);
    }
    if (release > 0.0 && t > (dur - release)) {
        double rem = (dur - t) / release;
        if (rem < 0.0) rem = 0.0;
        env *= rem;
    }
    return env;
}

@interface BSSoundEngine ()
@property (nonatomic, assign, readwrite) BOOL headlessMode;
@property (nonatomic, assign, readwrite) NSUInteger actualPlaybackCount;
@property (nonatomic, strong) NSDictionary<NSNumber *, NSData *> *clips;
@property (nonatomic, strong, nullable) NSSound *activeSound;
@end

@implementation BSSoundEngine

- (instancetype)initWithHeadlessMode:(BOOL)headlessMode {
    self = [super init];
    if (self) {
        _headlessMode = headlessMode;
        _enabled = YES;
        _clips = [self buildClips];
    }
    return self;
}

- (NSDictionary<NSNumber *, NSData *> *)buildClips {
    const uint32_t sr = 22050u;
    const double twoPi = 2.0 * M_PI;

    /* Move: short crisp soft tap (~48ms) */
    NSData *moveWav = synthesize_wav_pcm16(sr, (size_t)(sr * 0.048), ^double(size_t i, double t) {
        (void)i;
        double dur = 0.048;
        double env = envelope(t, dur, 0.004, 0.030);
        return 0.16 * env * (0.7 * sin(twoPi * 640.0 * t) + 0.3 * sin(twoPi * 1180.0 * t));
    });

    /* Deal: crisp light flip (~65ms) */
    NSData *dealWav = synthesize_wav_pcm16(sr, (size_t)(sr * 0.065), ^double(size_t i, double t) {
        (void)i;
        double dur = 0.065;
        double env = envelope(t, dur, 0.005, 0.040);
        double freq = 520.0 + 360.0 * (t / dur);
        return 0.14 * env * sin(twoPi * freq * t);
    });

    /* Rejected: subtle muted low thud (~85ms) */
    NSData *rejWav = synthesize_wav_pcm16(sr, (size_t)(sr * 0.085), ^double(size_t i, double t) {
        (void)i;
        double dur = 0.085;
        double env = envelope(t, dur, 0.006, 0.055);
        return 0.17 * env * (0.75 * sin(twoPi * 165.0 * t) + 0.25 * sin(twoPi * 110.0 * t));
    });

    /* Win: gentle ascending 3-note arpeggio C5-E5-G5 (~420ms) */
    NSData *winWav = synthesize_wav_pcm16(sr, (size_t)(sr * 0.420), ^double(size_t i, double t) {
        (void)i;
        static const double freqs[3] = {523.25, 659.25, 783.99};
        double sum = 0.0;
        for (int n = 0; n < 3; ++n) {
            double start = 0.08 * (double)n;
            double dur = 0.24;
            if (t >= start && t <= start + dur) {
                double lt = t - start;
                double env = envelope(lt, dur, 0.012, 0.140);
                sum += 0.11 * env * sin(twoPi * freqs[n] * lt);
            }
        }
        return sum;
    });

    return @{
        @(BSSoundCueMove): moveWav,
        @(BSSoundCueDeal): dealWav,
        @(BSSoundCueRejected): rejWav,
        @(BSSoundCueWin): winWav,
    };
}

- (NSData *)wavDataForCue:(BSSoundCue)cue {
    return self.clips[@(cue)] ?: self.clips[@(BSSoundCueMove)];
}

- (void)stopActiveSound {
    if (self.activeSound) {
        [self.activeSound stop];
        self.activeSound = nil;
    }
}

- (void)playCue:(BSSoundCue)cue {
    if (!self.enabled) {
        return;
    }
    NSData *data = [self wavDataForCue:cue];
    if (!data) {
        return;
    }
    if (self.playbackSpy) {
        self.playbackSpy(cue, data);
    }
    if (self.headlessMode) {
        return;
    }
    [self stopActiveSound];
    NSSound *snd = [[NSSound alloc] initWithData:data];
    if (snd) {
        self.activeSound = snd;
        self.actualPlaybackCount += 1;
        [snd play];
    }
}

@end
