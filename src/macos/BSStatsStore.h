#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface BSGameStatsEntry : NSObject <NSCopying>

@property (nonatomic, copy, readonly) NSString *gameID;
@property (nonatomic, assign) NSInteger played;
@property (nonatomic, assign) NSInteger won;
@property (nonatomic, assign) NSInteger currentStreak;
@property (nonatomic, assign) NSInteger bestStreak;
@property (nonatomic, assign) NSInteger bestTimeSeconds; /* -1 when unset */
@property (nonatomic, assign) BOOL hasBestScore;
@property (nonatomic, assign) NSInteger bestScore;

- (instancetype)initWithGameID:(NSString *)gameID;
- (double)winPercentage;
- (NSString *)formattedBestTime;
- (NSDictionary<NSString *, id> *)toDictionary;

@end

@interface BSStatsStore : NSObject

@property (nonatomic, assign, readonly) BOOL headlessMode;
@property (nonatomic, assign, readonly) uint64_t scoredDealId;
@property (nonatomic, copy, readonly, nullable) NSString *activeGameID;
@property (nonatomic, assign, readonly) BOOL dealStarted;
@property (nonatomic, assign, readonly) BOOL dealWon;
@property (nonatomic, assign, readonly) BOOL isNewBestTimeForDeal;
@property (nonatomic, assign, readonly) NSInteger frozenElapsedSeconds;
@property (nonatomic, assign, readonly) NSUInteger defaultsWriteCount;

@property (nonatomic, copy) NSTimeInterval (^clockProvider)(void);
@property (nonatomic, assign) BOOL soundEffectsEnabled;

- (instancetype)initWithHeadlessMode:(BOOL)headlessMode;
- (instancetype)initWithUserDefaults:(nullable NSUserDefaults *)userDefaults headlessMode:(BOOL)headlessMode;

/* Deal lifecycle */
- (void)beginDealForGame:(NSString *)gameID;
- (void)recordAcceptedMove;
- (void)recordWinWithScoreText:(nullable NSString *)scoreText scoreHidden:(BOOL)scoreHidden;
- (void)abandonActiveDealIfNeeded;
- (NSInteger)currentElapsedSeconds;
- (NSString *)formattedCurrentElapsedTime;

/* Reset */
- (void)resetStatsForGame:(NSString *)gameID currentlyWon:(BOOL)currentlyWon;
- (void)resetAllStatsWithCurrentlyWon:(BOOL)currentlyWon;

/* Queries */
- (nullable BSGameStatsEntry *)entryForGame:(NSString *)gameID;
- (NSArray<BSGameStatsEntry *> *)allPlayedEntriesSorted;
- (NSDictionary<NSString *, NSDictionary *> *)statsDictionarySnapshot;

/* Favorites & Recents */
- (BOOL)isFavoriteGame:(NSString *)gameID;
- (BOOL)toggleFavoriteForGame:(NSString *)gameID;
- (void)setFavorite:(BOOL)favorite forGame:(NSString *)gameID;
- (NSSet<NSString *> *)favoriteGameIDs;

- (void)recordRecentGame:(NSString *)gameID;
- (NSArray<NSString *> *)recentGameIDs;

/* Extra preferences */
- (nullable NSString *)savedLastGameID;
- (void)setSavedLastGameID:(NSString *)gameID;
- (nullable NSString *)savedActiveDeckName;
- (void)setSavedActiveDeckName:(NSString *)deckName;
- (NSInteger)savedFeltTheme;
- (void)setSavedFeltTheme:(NSInteger)feltTheme;

@end

NS_ASSUME_NONNULL_END
