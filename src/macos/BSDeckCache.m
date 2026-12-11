#import "BSDeckCache.h"

@interface BSCardImageHolder : NSObject
@property (nonatomic, assign) CGImageRef imageRef;
@end

@implementation BSCardImageHolder
- (instancetype)initWithCGImage:(CGImageRef)img {
    self = [super init];
    if (self) {
        _imageRef = img ? CGImageRetain(img) : NULL;
    }
    return self;
}
- (void)dealloc {
    if (_imageRef) {
        CGImageRelease(_imageRef);
        _imageRef = NULL;
    }
}
@end

@interface BSDeckCache ()
@property (nonatomic, copy, readwrite) NSString *activeDeckName;
@property (nonatomic, assign, readwrite) CGFloat cardAspect;
@property (nonatomic, assign, readwrite) CGSize cardPixelSize;
@property (nonatomic, strong) NSMutableDictionary<NSString *, BSCardImageHolder *> *images;
@end

@implementation BSDeckCache

- (instancetype)init {
    self = [super init];
    if (self) {
        _activeDeckName = @"anglo_poker";
        _cardAspect = 240.0 / 336.0;
        _cardPixelSize = CGSizeMake(240.0, 336.0);
        _images = [NSMutableDictionary dictionary];
    }
    return self;
}

+ (NSArray<NSString *> *)availableDeckNames {
    return @[
        @"anglo_poker",
        @"simplistic",
        @"tango_nuevo",
        @"minimum",
        @"minimum_dark",
        @"neoclassical",
        @"neoclassical_4_color"
    ];
}

+ (NSString *)displayNameForDeck:(NSString *)deckName {
    if ([deckName isEqualToString:@"anglo_poker"]) return @"Anglo Poker";
    if ([deckName isEqualToString:@"simplistic"]) return @"Simplistic";
    if ([deckName isEqualToString:@"tango_nuevo"]) return @"Tango Nuevo";
    if ([deckName isEqualToString:@"minimum"]) return @"Minimum";
    if ([deckName isEqualToString:@"minimum_dark"]) return @"Minimum Dark";
    if ([deckName isEqualToString:@"neoclassical"]) return @"Neoclassical";
    if ([deckName isEqualToString:@"neoclassical_4_color"]) return @"Neoclassical (4-Color)";
    return deckName;
}

+ (nullable NSString *)bundledGamesDirectory {
    NSString *resPath = [[NSBundle mainBundle] resourcePath];
    if (!resPath) return nil;
    NSString *cand = [resPath stringByAppendingPathComponent:@"games"];
    NSString *apiPath = [cand stringByAppendingPathComponent:@"api.scm"];
    if ([[NSFileManager defaultManager] fileExistsAtPath:apiPath]) {
        return cand;
    }
    return nil;
}

+ (nullable NSString *)bundledDecksDirectory {
    NSString *resPath = [[NSBundle mainBundle] resourcePath];
    if (!resPath) return nil;
    NSString *cand = [resPath stringByAppendingPathComponent:@"decks"];
    NSString *meta = [[cand stringByAppendingPathComponent:@"anglo_poker"] stringByAppendingPathComponent:@"deck.json"];
    if ([[NSFileManager defaultManager] fileExistsAtPath:meta]) {
        return cand;
    }
    return nil;
}

+ (nullable NSString *)resolveDecksRoot {
    NSString *bundled = [self bundledDecksDirectory];
    if (bundled) return bundled;

    NSString *cwdCand = [[[NSFileManager defaultManager] currentDirectoryPath] stringByAppendingPathComponent:@"build/decks"];
    if ([[NSFileManager defaultManager] fileExistsAtPath:[cwdCand stringByAppendingPathComponent:@"anglo_poker/deck.json"]]) {
        return cwdCand;
    }
    return nil;
}

+ (NSArray<NSString *> *)allCardKeys {
    static NSArray<NSString *> *keys = nil;
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        NSMutableArray<NSString *> *arr = [NSMutableArray arrayWithCapacity:55];
        NSArray<NSString *> *suits = @[@"club", @"diamond", @"heart", @"spade"];
        NSArray<NSString *> *ranks = @[@"1", @"2", @"3", @"4", @"5", @"6", @"7", @"8", @"9", @"10", @"jack", @"queen", @"king"];
        for (NSString *s in suits) {
            for (NSString *r in ranks) {
                [arr addObject:[NSString stringWithFormat:@"%@_%@", s, r]];
            }
        }
        [arr addObject:@"joker_black"];
        [arr addObject:@"joker_red"];
        [arr addObject:@"back"];
        keys = [arr copy];
    });
    return keys;
}

- (BOOL)loadDeck:(NSString *)deckName error:(NSError * _Nullable * _Nullable)error {
    NSString *decksRoot = [[self class] resolveDecksRoot];
    if (!decksRoot) {
        if (error) {
            *error = [NSError errorWithDomain:@"BetterSolitaire" code:1 userInfo:@{NSLocalizedDescriptionKey: @"Could not locate decks directory"}];
        }
        return NO;
    }

    NSString *deckDir = [decksRoot stringByAppendingPathComponent:deckName];
    NSString *metaPath = [deckDir stringByAppendingPathComponent:@"deck.json"];
    NSData *metaData = [NSData dataWithContentsOfFile:metaPath options:0 error:error];
    if (!metaData) {
        return NO;
    }
    NSDictionary *meta = [NSJSONSerialization JSONObjectWithData:metaData options:0 error:error];
    if (![meta isKindOfClass:[NSDictionary class]]) {
        return NO;
    }
    double cw = [meta[@"card_width"] doubleValue];
    double ch = [meta[@"card_height"] doubleValue];
    if (cw <= 0.0 || ch <= 0.0) {
        if (error) {
            *error = [NSError errorWithDomain:@"BetterSolitaire" code:2 userInfo:@{NSLocalizedDescriptionKey: @"Invalid card dimensions in deck.json"}];
        }
        return NO;
    }

    NSMutableDictionary<NSString *, BSCardImageHolder *> *loaded = [NSMutableDictionary dictionaryWithCapacity:55];
    for (NSString *key in [[self class] allCardKeys]) {
        NSString *pngPath = [deckDir stringByAppendingPathComponent:[NSString stringWithFormat:@"%@.png", key]];
        NSURL *url = [NSURL fileURLWithPath:pngPath];
        CGDataProviderRef provider = CGDataProviderCreateWithURL((__bridge CFURLRef)url);
        if (!provider) {
            if (error) {
                *error = [NSError errorWithDomain:@"BetterSolitaire" code:3 userInfo:@{NSLocalizedDescriptionKey: [NSString stringWithFormat:@"Missing card image %@", pngPath]}];
            }
            return NO;
        }
        CGImageRef img = CGImageCreateWithPNGDataProvider(provider, NULL, true, kCGRenderingIntentDefault);
        CGDataProviderRelease(provider);
        if (!img) {
            if (error) {
                *error = [NSError errorWithDomain:@"BetterSolitaire" code:4 userInfo:@{NSLocalizedDescriptionKey: [NSString stringWithFormat:@"Failed to decode PNG %@", pngPath]}];
            }
            return NO;
        }
        loaded[key] = [[BSCardImageHolder alloc] initWithCGImage:img];
        CGImageRelease(img);
    }

    self.activeDeckName = deckName;
    self.cardPixelSize = CGSizeMake((CGFloat)cw, (CGFloat)ch);
    self.cardAspect = (CGFloat)(cw / ch);
    self.images = loaded;
    return YES;
}

- (nullable CGImageRef)cgImageForCardKey:(NSString *)key {
    BSCardImageHolder *holder = self.images[key];
    return holder ? holder.imageRef : NULL;
}

- (nullable CGImageRef)cgImageForCard:(bs_card_t)card {
    if (!bs_card_face_up(card)) {
        return [self cgImageForCardKey:@"back"];
    }
    uint8_t rank = bs_card_rank(card);
    uint8_t suit = bs_card_suit(card);
    if (rank == 0) {
        BOOL black = (suit == 0 || suit == 3);
        return [self cgImageForCardKey:(black ? @"joker_black" : @"joker_red")];
    }

    static NSString *const kSuits[4] = {@"club", @"diamond", @"heart", @"spade"};
    NSString *suitStr = kSuits[suit & 0x03u];
    NSString *rankStr = nil;
    if (rank == 1 || rank == 14) {
        rankStr = @"1";
    } else if (rank >= 2 && rank <= 10) {
        rankStr = [NSString stringWithFormat:@"%u", (unsigned int)rank];
    } else if (rank == 11) {
        rankStr = @"jack";
    } else if (rank == 12) {
        rankStr = @"queen";
    } else if (rank == 13) {
        rankStr = @"king";
    } else {
        return [self cgImageForCardKey:@"back"];
    }

    NSString *key = [NSString stringWithFormat:@"%@_%@", suitStr, rankStr];
    return [self cgImageForCardKey:key];
}

@end
