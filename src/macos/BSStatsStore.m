#import "BSStatsStore.h"
#include "bs_catalog.h"

#include <math.h>

static NSString *const kBSStatsPrefLastGame = @"BSLastGameID";
static NSString *const kBSStatsPrefActiveDeck = @"BSActiveDeck";
static NSString *const kBSStatsPrefFeltTheme = @"BSFeltTheme";
static NSString *const kBSStatsPrefRecentGames = @"BSRecentGames";
static NSString *const kBSStatsPrefGameStats = @"BSGameStats";
static NSString *const kBSStatsPrefFavorites = @"BSFavoriteGames";
static NSString *const kBSStatsPrefSoundEnabled = @"BSSoundEffectsEnabled";

@implementation BSGameStatsEntry

- (instancetype)initWithGameID:(NSString *)gameID {
    self = [super init];
    if (self) {
        _gameID = [gameID copy];
        _bestTimeSeconds = -1;
    }
    return self;
}

- (id)copyWithZone:(NSZone *)zone {
    BSGameStatsEntry *copy = [[[self class] allocWithZone:zone] initWithGameID:self.gameID];
    copy.played = self.played;
    copy.won = self.won;
    copy.currentStreak = self.currentStreak;
    copy.bestStreak = self.bestStreak;
    copy.bestTimeSeconds = self.bestTimeSeconds;
    copy.hasBestScore = self.hasBestScore;
    copy.bestScore = self.bestScore;
    return copy;
}

- (double)winPercentage {
    if (self.played <= 0) return 0.0;
    return 100.0 * (double)self.won / (double)self.played;
}

+ (NSString *)formatSeconds:(NSInteger)seconds {
    if (seconds < 0) return @"--:--";
    NSInteger hrs = seconds / 3600;
    NSInteger mins = (seconds % 3600) / 60;
    NSInteger secs = seconds % 60;
    if (hrs > 0) {
        return [NSString stringWithFormat:@"%ld:%02ld:%02ld", (long)hrs, (long)mins, (long)secs];
    }
    return [NSString stringWithFormat:@"%02ld:%02ld", (long)mins, (long)secs];
}

- (NSString *)formattedBestTime {
    return [[self class] formatSeconds:self.bestTimeSeconds];
}

- (NSDictionary<NSString *, id> *)toDictionary {
    NSMutableDictionary<NSString *, id> *d = [NSMutableDictionary dictionary];
    d[@"played"] = @(self.played);
    d[@"won"] = @(self.won);
    d[@"currentStreak"] = @(self.currentStreak);
    d[@"bestStreak"] = @(self.bestStreak);
    if (self.bestTimeSeconds >= 0) {
        d[@"bestTimeSeconds"] = @(self.bestTimeSeconds);
    }
    if (self.hasBestScore) {
        d[@"hasBestScore"] = @YES;
        d[@"bestScore"] = @(self.bestScore);
    }
    return [d copy];
}

@end

@interface BSStatsStore ()

@property (nonatomic, strong, nullable) NSUserDefaults *defaults;
@property (nonatomic, assign, readwrite) BOOL headlessMode;
@property (nonatomic, assign, readwrite) uint64_t scoredDealId;
@property (nonatomic, copy, readwrite, nullable) NSString *activeGameID;
@property (nonatomic, assign, readwrite) BOOL dealStarted;
@property (nonatomic, assign, readwrite) BOOL dealWon;
@property (nonatomic, assign, readwrite) BOOL isNewBestTimeForDeal;
@property (nonatomic, assign, readwrite) NSInteger frozenElapsedSeconds;
@property (nonatomic, assign, readwrite) NSUInteger defaultsWriteCount;

@property (nonatomic, assign) BOOL streakBrokenForDeal;
@property (nonatomic, assign) BOOL hasActiveClockAnchor;
@property (nonatomic, assign) NSTimeInterval dealStartClock;

@property (nonatomic, strong) NSMutableDictionary<NSString *, BSGameStatsEntry *> *entries;
@property (nonatomic, strong) NSMutableSet<NSString *> *favorites;
@property (nonatomic, strong) NSMutableArray<NSString *> *recents;

@end

@implementation BSStatsStore

- (instancetype)initWithHeadlessMode:(BOOL)headlessMode {
    NSUserDefaults *ud = headlessMode ? nil : [NSUserDefaults standardUserDefaults];
    return [self initWithUserDefaults:ud headlessMode:headlessMode];
}

- (instancetype)initWithUserDefaults:(nullable NSUserDefaults *)userDefaults headlessMode:(BOOL)headlessMode {
    self = [super init];
    if (self) {
        _headlessMode = headlessMode;
        _defaults = headlessMode ? nil : userDefaults;
        _scoredDealId = 0;
        _soundEffectsEnabled = YES;
        _entries = [NSMutableDictionary dictionary];
        _favorites = [NSMutableSet set];
        _recents = [NSMutableArray array];
        _clockProvider = ^NSTimeInterval {
            return [[NSProcessInfo processInfo] systemUptime];
        };
        [self loadFromDefaults];
    }
    return self;
}

- (void)loadFromDefaults {
    if (self.headlessMode || !self.defaults) {
        return;
    }

    NSDictionary *rawStats = [self.defaults dictionaryForKey:kBSStatsPrefGameStats];
    if ([rawStats isKindOfClass:[NSDictionary class]]) {
        for (id key in rawStats) {
            if (![key isKindOfClass:[NSString class]]) continue;
            NSDictionary *raw = rawStats[key];
            if (![raw isKindOfClass:[NSDictionary class]]) continue;
            NSString *gid = (NSString *)key;
            BSGameStatsEntry *entry = [[BSGameStatsEntry alloc] initWithGameID:gid];
            NSInteger played = MAX(0, [raw[@"played"] integerValue]);
            NSInteger won = MAX(0, [raw[@"won"] integerValue]);
            if (played < won) {
                played = won;
            }
            entry.played = played;
            entry.won = won;
            entry.currentStreak = MAX(0, [raw[@"currentStreak"] integerValue]);
            entry.bestStreak = MAX(entry.currentStreak, [raw[@"bestStreak"] integerValue]);
            if ([raw[@"bestTimeSeconds"] isKindOfClass:[NSNumber class]]) {
                entry.bestTimeSeconds = MAX(0, [raw[@"bestTimeSeconds"] integerValue]);
            }
            if ([raw[@"hasBestScore"] boolValue] && [raw[@"bestScore"] isKindOfClass:[NSNumber class]]) {
                entry.hasBestScore = YES;
                entry.bestScore = [raw[@"bestScore"] integerValue];
            }
            if (entry.played > 0 || entry.won > 0) {
                self.entries[gid] = entry;
            }
        }
    }

    NSArray *rawFavs = [self.defaults arrayForKey:kBSStatsPrefFavorites];
    if ([rawFavs isKindOfClass:[NSArray class]]) {
        for (id item in rawFavs) {
            if ([item isKindOfClass:[NSString class]] && [(NSString *)item length] > 0) {
                [self.favorites addObject:(NSString *)item];
            }
        }
    }

    NSArray *rawRecents = [self.defaults arrayForKey:kBSStatsPrefRecentGames];
    if ([rawRecents isKindOfClass:[NSArray class]]) {
        for (id item in rawRecents) {
            if ([item isKindOfClass:[NSString class]] && [(NSString *)item length] > 0) {
                [self.recents addObject:(NSString *)item];
            }
        }
    }

    if ([self.defaults objectForKey:kBSStatsPrefSoundEnabled] != nil) {
        _soundEffectsEnabled = [self.defaults boolForKey:kBSStatsPrefSoundEnabled];
    }
}

- (void)saveStatsToDefaults {
    if (self.headlessMode || !self.defaults) {
        return;
    }
    NSMutableDictionary<NSString *, NSDictionary *> *out = [NSMutableDictionary dictionaryWithCapacity:self.entries.count];
    for (NSString *gid in self.entries) {
        out[gid] = [self.entries[gid] toDictionary];
    }
    [self.defaults setObject:out forKey:kBSStatsPrefGameStats];
    self.defaultsWriteCount += 1;
}

- (void)setSoundEffectsEnabled:(BOOL)soundEffectsEnabled {
    _soundEffectsEnabled = soundEffectsEnabled;
    if (!self.headlessMode && self.defaults) {
        [self.defaults setBool:soundEffectsEnabled forKey:kBSStatsPrefSoundEnabled];
        self.defaultsWriteCount += 1;
    }
}

- (BSGameStatsEntry *)mutableEntryForGame:(NSString *)gameID {
    BSGameStatsEntry *entry = self.entries[gameID];
    if (!entry) {
        entry = [[BSGameStatsEntry alloc] initWithGameID:gameID];
        self.entries[gameID] = entry;
    }
    return entry;
}

- (void)breakStreakIfAbandoningUnwonDeal {
    if (self.activeGameID.length > 0 &&
        self.dealStarted &&
        !self.dealWon &&
        !self.streakBrokenForDeal) {
        BSGameStatsEntry *entry = self.entries[self.activeGameID];
        if (entry && entry.currentStreak != 0) {
            entry.currentStreak = 0;
            [self saveStatsToDefaults];
        }
        self.streakBrokenForDeal = YES;
    }
}

- (void)beginDealForGame:(NSString *)gameID {
    [self breakStreakIfAbandoningUnwonDeal];
    self.scoredDealId += 1;
    self.activeGameID = [gameID copy];
    self.dealStarted = NO;
    self.dealWon = NO;
    self.streakBrokenForDeal = NO;
    self.isNewBestTimeForDeal = NO;
    self.frozenElapsedSeconds = 0;
    self.hasActiveClockAnchor = NO;
    self.dealStartClock = self.clockProvider();
}

- (void)recordAcceptedMove {
    if (self.activeGameID.length == 0 || self.dealStarted) {
        return;
    }
    self.dealStarted = YES;
    if (!self.hasActiveClockAnchor) {
        self.dealStartClock = self.clockProvider();
        self.hasActiveClockAnchor = YES;
    }
    BSGameStatsEntry *entry = [self mutableEntryForGame:self.activeGameID];
    entry.played += 1;
    [self saveStatsToDefaults];
}

+ (BOOL)parseIntegerScore:(nullable NSString *)scoreText outValue:(NSInteger *)outVal {
    if (!scoreText || scoreText.length == 0) {
        return NO;
    }
    NSString *trimmed = [scoreText stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (trimmed.length == 0) {
        return NO;
    }
    NSScanner *scanner = [NSScanner scannerWithString:trimmed];
    NSInteger val = 0;
    if ([scanner scanInteger:&val] && scanner.isAtEnd) {
        if (outVal) *outVal = val;
        return YES;
    }
    return NO;
}

- (NSInteger)currentElapsedSeconds {
    if (self.dealWon) {
        return self.frozenElapsedSeconds;
    }
    if (!self.dealStarted || !self.hasActiveClockAnchor) {
        return 0;
    }
    double dt = self.clockProvider() - self.dealStartClock;
    if (!isfinite(dt) || dt <= 0.0) {
        return 0;
    }
    return (NSInteger)floor(dt + 1e-9);
}

- (NSString *)formattedCurrentElapsedTime {
    return [BSGameStatsEntry formatSeconds:[self currentElapsedSeconds]];
}

- (void)recordWinWithScoreText:(nullable NSString *)scoreText scoreHidden:(BOOL)scoreHidden {
    if (self.activeGameID.length == 0 || self.dealWon) {
        return;
    }
    if (!self.dealStarted) {
        [self recordAcceptedMove];
    }

    NSInteger elapsed = [self currentElapsedSeconds];
    self.frozenElapsedSeconds = elapsed;
    self.dealWon = YES;

    BSGameStatsEntry *entry = [self mutableEntryForGame:self.activeGameID];
    entry.won += 1;
    if (entry.played < entry.won) {
        entry.played = entry.won;
    }
    entry.currentStreak += 1;
    if (entry.currentStreak > entry.bestStreak) {
        entry.bestStreak = entry.currentStreak;
    }

    BOOL isNewBest = (entry.bestTimeSeconds < 0 || elapsed < entry.bestTimeSeconds);
    if (isNewBest) {
        entry.bestTimeSeconds = elapsed;
    }
    self.isNewBestTimeForDeal = isNewBest;

    NSInteger parsedScore = 0;
    if (!scoreHidden && [[self class] parseIntegerScore:scoreText outValue:&parsedScore]) {
        if (!entry.hasBestScore || parsedScore > entry.bestScore) {
            entry.hasBestScore = YES;
            entry.bestScore = parsedScore;
        }
    }

    [self saveStatsToDefaults];
}

- (void)abandonActiveDealIfNeeded {
    [self breakStreakIfAbandoningUnwonDeal];
}

- (void)resetStatsForGame:(NSString *)gameID currentlyWon:(BOOL)currentlyWon {
    if (gameID.length == 0) return;
    [self.entries removeObjectForKey:gameID];
    if ([self.activeGameID isEqualToString:gameID]) {
        self.scoredDealId += 1;
        self.dealStarted = NO;
        self.dealWon = currentlyWon;
        self.streakBrokenForDeal = NO;
        self.isNewBestTimeForDeal = NO;
        self.frozenElapsedSeconds = 0;
        self.hasActiveClockAnchor = NO;
    }
    [self saveStatsToDefaults];
}

- (void)resetAllStatsWithCurrentlyWon:(BOOL)currentlyWon {
    [self.entries removeAllObjects];
    self.scoredDealId += 1;
    self.dealStarted = NO;
    self.dealWon = currentlyWon;
    self.streakBrokenForDeal = NO;
    self.isNewBestTimeForDeal = NO;
    self.frozenElapsedSeconds = 0;
    self.hasActiveClockAnchor = NO;
    [self saveStatsToDefaults];
}

- (nullable BSGameStatsEntry *)entryForGame:(NSString *)gameID {
    return [self.entries[gameID] copy];
}

- (NSArray<BSGameStatsEntry *> *)allPlayedEntriesSorted {
    NSMutableArray<BSGameStatsEntry *> *list = [NSMutableArray array];
    for (NSString *gid in self.entries) {
        BSGameStatsEntry *e = self.entries[gid];
        if (e.played > 0 || e.won > 0) {
            [list addObject:[e copy]];
        }
    }
    [list sortUsingComparator:^NSComparisonResult(BSGameStatsEntry *a, BSGameStatsEntry *b) {
        if (a.played != b.played) {
            return (a.played > b.played) ? NSOrderedAscending : NSOrderedDescending;
        }
        char bufA[128] = {0}, bufB[128] = {0};
        bs_catalog_format_display_name(a.gameID.UTF8String, bufA, sizeof(bufA));
        bs_catalog_format_display_name(b.gameID.UTF8String, bufB, sizeof(bufB));
        return [[NSString stringWithUTF8String:bufA] localizedCaseInsensitiveCompare:[NSString stringWithUTF8String:bufB]];
    }];
    return [list copy];
}

- (NSDictionary<NSString *, NSDictionary *> *)statsDictionarySnapshot {
    NSMutableDictionary<NSString *, NSDictionary *> *snap = [NSMutableDictionary dictionaryWithCapacity:self.entries.count];
    for (NSString *gid in self.entries) {
        snap[gid] = [self.entries[gid] toDictionary];
    }
    return [snap copy];
}

- (BOOL)isFavoriteGame:(NSString *)gameID {
    return gameID.length > 0 && [self.favorites containsObject:gameID];
}

- (BOOL)toggleFavoriteForGame:(NSString *)gameID {
    BOOL next = ![self isFavoriteGame:gameID];
    [self setFavorite:next forGame:gameID];
    return next;
}

- (void)setFavorite:(BOOL)favorite forGame:(NSString *)gameID {
    if (gameID.length == 0) return;
    if (favorite) {
        [self.favorites addObject:gameID];
    } else {
        [self.favorites removeObject:gameID];
    }
    if (!self.headlessMode && self.defaults) {
        NSArray<NSString *> *sorted = [[self.favorites allObjects] sortedArrayUsingSelector:@selector(compare:)];
        [self.defaults setObject:sorted forKey:kBSStatsPrefFavorites];
        self.defaultsWriteCount += 1;
    }
}

- (NSSet<NSString *> *)favoriteGameIDs {
    return [self.favorites copy];
}

- (void)recordRecentGame:(NSString *)gameID {
    if (gameID.length == 0) return;
    [self.recents removeObject:gameID];
    [self.recents insertObject:gameID atIndex:0];
    while (self.recents.count > 12) {
        [self.recents removeLastObject];
    }
    if (!self.headlessMode && self.defaults) {
        [self.defaults setObject:[self.recents copy] forKey:kBSStatsPrefRecentGames];
        self.defaultsWriteCount += 1;
    }
}

- (NSArray<NSString *> *)recentGameIDs {
    return [self.recents copy];
}

- (nullable NSString *)savedLastGameID {
    if (self.headlessMode || !self.defaults) return nil;
    return [self.defaults stringForKey:kBSStatsPrefLastGame];
}

- (void)setSavedLastGameID:(NSString *)gameID {
    if (self.headlessMode || !self.defaults || gameID.length == 0) return;
    [self.defaults setObject:gameID forKey:kBSStatsPrefLastGame];
    self.defaultsWriteCount += 1;
}

- (nullable NSString *)savedActiveDeckName {
    if (self.headlessMode || !self.defaults) return nil;
    return [self.defaults stringForKey:kBSStatsPrefActiveDeck];
}

- (void)setSavedActiveDeckName:(NSString *)deckName {
    if (self.headlessMode || !self.defaults || deckName.length == 0) return;
    [self.defaults setObject:deckName forKey:kBSStatsPrefActiveDeck];
    self.defaultsWriteCount += 1;
}

- (NSInteger)savedFeltTheme {
    if (self.headlessMode || !self.defaults) return 0;
    return [self.defaults integerForKey:kBSStatsPrefFeltTheme];
}

- (void)setSavedFeltTheme:(NSInteger)feltTheme {
    if (self.headlessMode || !self.defaults) return;
    [self.defaults setInteger:feltTheme forKey:kBSStatsPrefFeltTheme];
    self.defaultsWriteCount += 1;
}

@end
