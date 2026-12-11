#import "BSGamePickerController.h"
#include "bs_catalog.h"

#include <math.h>

@interface BSPickerRow : NSObject
@property (nonatomic, assign) BOOL isHeader;
@property (nonatomic, copy) NSString *title;
@property (nonatomic, copy) NSString *gameID;
@property (nonatomic, assign) BOOL favorite;
@property (nonatomic, assign) NSInteger played;
@property (nonatomic, assign) NSInteger won;
@property (nonatomic, assign) NSInteger bestTimeSeconds;
@end

@implementation BSPickerRow
@end

@interface BSGamePickerController () <NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate>
@property (nonatomic, strong) BSStatsStore *statsStore;
@property (nonatomic, copy) NSString *currentGameID;
@property (nonatomic, assign, readwrite) BSPickerFilterTab selectedFilterTab;
@property (nonatomic, strong) NSSegmentedControl *tabControl;
@property (nonatomic, strong) NSSearchField *searchField;
@property (nonatomic, strong) NSTableView *tableView;
@property (nonatomic, strong) NSButton *favoriteButton;
@property (nonatomic, strong) NSButton *playButton;
@property (nonatomic, strong) NSMutableArray<BSPickerRow *> *rows;
@end

@implementation BSGamePickerController

- (instancetype)initWithStatsStore:(BSStatsStore *)statsStore
                       currentGame:(NSString *)currentGameID {
    NSRect frame = NSMakeRect(0, 0, 680, 540);
    NSPanel *panel = [[NSPanel alloc] initWithContentRect:frame
                                                styleMask:(NSWindowStyleMaskTitled |
                                                           NSWindowStyleMaskClosable |
                                                           NSWindowStyleMaskResizable)
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    panel.title = @"Select Solitaire Game";
    panel.releasedWhenClosed = NO;
    panel.minSize = NSMakeSize(560, 400);
    self = [super initWithWindow:panel];
    if (self) {
        _statsStore = statsStore;
        _currentGameID = [currentGameID copy] ?: @"klondike";
        _selectedFilterTab = BSPickerTabAll;
        _rows = [NSMutableArray array];
        [self buildUI];
        [self rebuildRowsWithFilter:@""];
    }
    return self;
}

- (void)buildUI {
    NSView *root = self.window.contentView;

    NSArray<NSString *> *labels = @[
        [NSString stringWithFormat:@"All (%zu)", bs_catalog_count()],
        @"Flagships",
        @"Favorites",
        @"Recent"
    ];
    self.tabControl = [NSSegmentedControl segmentedControlWithLabels:labels
                                                      trackingMode:NSSegmentSwitchTrackingSelectOne
                                                            target:self
                                                            action:@selector(tabChanged:)];
    self.tabControl.translatesAutoresizingMaskIntoConstraints = NO;
    self.tabControl.selectedSegment = 0;
    [self.tabControl setAccessibilityLabel:@"Game category filter"];
    [root addSubview:self.tabControl];

    self.searchField = [[NSSearchField alloc] initWithFrame:NSZeroRect];
    self.searchField.translatesAutoresizingMaskIntoConstraints = NO;
    self.searchField.placeholderString = @"Search all 91 games (e.g. Klondike, Spider, Yukon)...";
    self.searchField.delegate = self;
    [self.searchField setAccessibilityLabel:@"Search solitaire games"];
    [root addSubview:self.searchField];

    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSBezelBorder;

    self.tableView = [[NSTableView alloc] initWithFrame:NSZeroRect];
    self.tableView.dataSource = self;
    self.tableView.delegate = self;
    self.tableView.target = self;
    self.tableView.action = @selector(tableSingleClicked:);
    self.tableView.doubleAction = @selector(playSelected:);
    self.tableView.usesAlternatingRowBackgroundColors = YES;
    self.tableView.rowHeight = 24.0;
    [self.tableView setAccessibilityLabel:@"Solitaire games list"];

    NSTableColumn *colFav = [[NSTableColumn alloc] initWithIdentifier:@"fav"];
    colFav.title = @"★";
    colFav.width = 28.0;
    colFav.headerCell.alignment = NSTextAlignmentCenter;
    [self.tableView addTableColumn:colFav];

    NSTableColumn *colName = [[NSTableColumn alloc] initWithIdentifier:@"name"];
    colName.title = @"Game";
    colName.width = 200.0;
    [self.tableView addTableColumn:colName];

    NSTableColumn *colID = [[NSTableColumn alloc] initWithIdentifier:@"id"];
    colID.title = @"ID";
    colID.width = 130.0;
    [self.tableView addTableColumn:colID];

    NSTableColumn *colWonPlayed = [[NSTableColumn alloc] initWithIdentifier:@"won_played"];
    colWonPlayed.title = @"Won / Played";
    colWonPlayed.width = 95.0;
    colWonPlayed.headerCell.alignment = NSTextAlignmentRight;
    [self.tableView addTableColumn:colWonPlayed];

    NSTableColumn *colPct = [[NSTableColumn alloc] initWithIdentifier:@"win_pct"];
    colPct.title = @"Win %";
    colPct.width = 65.0;
    colPct.headerCell.alignment = NSTextAlignmentRight;
    [self.tableView addTableColumn:colPct];

    NSTableColumn *colBestTime = [[NSTableColumn alloc] initWithIdentifier:@"best_time"];
    colBestTime.title = @"Best Time";
    colBestTime.width = 85.0;
    colBestTime.headerCell.alignment = NSTextAlignmentRight;
    [self.tableView addTableColumn:colBestTime];

    scroll.documentView = self.tableView;
    [root addSubview:scroll];

    self.favoriteButton = [NSButton buttonWithTitle:@"Toggle Favorite"
                                             target:self
                                             action:@selector(toggleSelectedFavorite:)];
    self.favoriteButton.translatesAutoresizingMaskIntoConstraints = NO;
    [root addSubview:self.favoriteButton];

    self.playButton = [NSButton buttonWithTitle:@"Play Game" target:self action:@selector(playSelected:)];
    self.playButton.translatesAutoresizingMaskIntoConstraints = NO;
    self.playButton.keyEquivalent = @"\r";
    [root addSubview:self.playButton];

    NSButton *cancelBtn = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancelAction:)];
    cancelBtn.translatesAutoresizingMaskIntoConstraints = NO;
    cancelBtn.keyEquivalent = @"\033";
    [root addSubview:cancelBtn];

    [NSLayoutConstraint activateConstraints:@[
        [self.tabControl.topAnchor constraintEqualToAnchor:root.topAnchor constant:14.0],
        [self.tabControl.centerXAnchor constraintEqualToAnchor:root.centerXAnchor],

        [self.searchField.topAnchor constraintEqualToAnchor:self.tabControl.bottomAnchor constant:10.0],
        [self.searchField.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],
        [self.searchField.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],

        [scroll.topAnchor constraintEqualToAnchor:self.searchField.bottomAnchor constant:10.0],
        [scroll.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],
        [scroll.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],
        [scroll.bottomAnchor constraintEqualToAnchor:self.playButton.topAnchor constant:-12.0],

        [self.favoriteButton.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-14.0],
        [self.favoriteButton.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],

        [self.playButton.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-14.0],
        [self.playButton.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],
        [cancelBtn.centerYAnchor constraintEqualToAnchor:self.playButton.centerYAnchor],
        [cancelBtn.trailingAnchor constraintEqualToAnchor:self.playButton.leadingAnchor constant:-10.0],
    ]];
}

- (void)reloadWithStatsStore:(BSStatsStore *)statsStore
                 currentGame:(NSString *)currentGameID {
    self.statsStore = statsStore;
    self.currentGameID = [currentGameID copy] ?: @"klondike";
    [self rebuildRowsWithFilter:self.searchField.stringValue ?: @""];
}

- (void)selectFilterTab:(BSPickerFilterTab)tab {
    self.selectedFilterTab = tab;
    self.tabControl.selectedSegment = (NSInteger)tab;
    [self rebuildRowsWithFilter:self.searchField.stringValue ?: @""];
}

- (void)setSearchFilterText:(NSString *)text {
    self.searchField.stringValue = text ?: @"";
    [self rebuildRowsWithFilter:self.searchField.stringValue];
}

- (NSArray<NSString *> *)visibleRowGameIDs {
    NSMutableArray<NSString *> *ids = [NSMutableArray array];
    for (BSPickerRow *r in self.rows) {
        if (!r.isHeader && r.gameID.length > 0) {
            [ids addObject:r.gameID];
        }
    }
    return [ids copy];
}

- (void)tabChanged:(id)sender {
    (void)sender;
    NSInteger seg = self.tabControl.selectedSegment;
    if (seg >= BSPickerTabAll && seg <= BSPickerTabRecent) {
        [self selectFilterTab:(BSPickerFilterTab)seg];
    }
}

- (BSPickerRow *)makeRowForGameID:(NSString *)gid {
    char buf[128] = {0};
    bs_catalog_format_display_name(gid.UTF8String, buf, sizeof(buf));
    BSGameStatsEntry *st = [self.statsStore entryForGame:gid];

    BSPickerRow *r = [[BSPickerRow alloc] init];
    r.isHeader = NO;
    r.gameID = gid;
    r.title = [NSString stringWithUTF8String:buf];
    r.favorite = [self.statsStore isFavoriteGame:gid];
    r.played = st ? st.played : 0;
    r.won = st ? st.won : 0;
    r.bestTimeSeconds = st ? st.bestTimeSeconds : -1;
    return r;
}

- (BOOL)row:(BSPickerRow *)r matchesQuery:(NSString *)q {
    if (q.length == 0) return YES;
    return [[r.title lowercaseString] containsString:q] ||
           [[r.gameID lowercaseString] containsString:q];
}

- (void)rebuildRowsWithFilter:(NSString *)filterText {
    [self.rows removeAllObjects];
    NSString *q = [[filterText stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] lowercaseString];

    NSArray<NSString *> *flagships = @[@"klondike", @"freecell", @"spider"];

    if (self.selectedFilterTab == BSPickerTabFlagships) {
        for (NSString *gid in flagships) {
            BSPickerRow *r = [self makeRowForGameID:gid];
            if ([self row:r matchesQuery:q]) {
                [self.rows addObject:r];
            }
        }
    } else if (self.selectedFilterTab == BSPickerTabFavorites) {
        size_t n = bs_catalog_count();
        for (size_t i = 0; i < n; ++i) {
            const char *cgid = bs_catalog_game_id(i);
            if (!cgid) continue;
            NSString *gid = [NSString stringWithUTF8String:cgid];
            if (![self.statsStore isFavoriteGame:gid]) continue;
            BSPickerRow *r = [self makeRowForGameID:gid];
            if ([self row:r matchesQuery:q]) {
                [self.rows addObject:r];
            }
        }
    } else if (self.selectedFilterTab == BSPickerTabRecent) {
        for (NSString *gid in [self.statsStore recentGameIDs]) {
            if (!bs_catalog_contains(gid.UTF8String)) continue;
            BSPickerRow *r = [self makeRowForGameID:gid];
            if ([self row:r matchesQuery:q]) {
                [self.rows addObject:r];
            }
        }
    } else {
        NSMutableArray<BSPickerRow *> *flagRows = [NSMutableArray array];
        for (NSString *gid in flagships) {
            BSPickerRow *r = [self makeRowForGameID:gid];
            if ([self row:r matchesQuery:q]) {
                [flagRows addObject:r];
            }
        }
        if (flagRows.count > 0) {
            BSPickerRow *hdr = [[BSPickerRow alloc] init];
            hdr.isHeader = YES;
            hdr.title = @"FLAGSHIPS";
            [self.rows addObject:hdr];
            [self.rows addObjectsFromArray:flagRows];
        }

        NSMutableArray<BSPickerRow *> *allRows = [NSMutableArray array];
        size_t n = bs_catalog_count();
        for (size_t i = 0; i < n; ++i) {
            const char *cgid = bs_catalog_game_id(i);
            if (!cgid) continue;
            NSString *gid = [NSString stringWithUTF8String:cgid];
            BSPickerRow *r = [self makeRowForGameID:gid];
            if ([self row:r matchesQuery:q]) {
                [allRows addObject:r];
            }
        }
        if (allRows.count > 0) {
            BSPickerRow *hdr = [[BSPickerRow alloc] init];
            hdr.isHeader = YES;
            hdr.title = [NSString stringWithFormat:@"ALL GAMES (%lu)", (unsigned long)allRows.count];
            [self.rows addObject:hdr];
            [self.rows addObjectsFromArray:allRows];
        }
    }

    [self.tableView reloadData];

    NSInteger selectIdx = -1;
    for (NSInteger i = 0; i < (NSInteger)self.rows.count; ++i) {
        BSPickerRow *r = self.rows[(NSUInteger)i];
        if (!r.isHeader && [r.gameID isEqualToString:self.currentGameID]) {
            selectIdx = i;
            break;
        }
    }
    if (selectIdx < 0) {
        for (NSInteger i = 0; i < (NSInteger)self.rows.count; ++i) {
            if (!self.rows[(NSUInteger)i].isHeader) {
                selectIdx = i;
                break;
            }
        }
    }
    if (selectIdx >= 0) {
        [self.tableView selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)selectIdx] byExtendingSelection:NO];
        [self.tableView scrollRowToVisible:selectIdx];
    }
    [self updateButtonsForSelection];
}

- (void)updateButtonsForSelection {
    NSInteger idx = self.tableView.selectedRow;
    BOOL valid = (idx >= 0 && idx < (NSInteger)self.rows.count && !self.rows[(NSUInteger)idx].isHeader);
    self.playButton.enabled = valid;
    self.favoriteButton.enabled = valid;
    if (valid) {
        BSPickerRow *r = self.rows[(NSUInteger)idx];
        self.favoriteButton.title = r.favorite ? @"Remove Favorite ★" : @"Add Favorite ☆";
    } else {
        self.favoriteButton.title = @"Toggle Favorite";
    }
}

- (void)controlTextDidChange:(NSNotification *)obj {
    (void)obj;
    [self rebuildRowsWithFilter:self.searchField.stringValue ?: @""];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    (void)tableView;
    return (NSInteger)self.rows.count;
}

- (BOOL)tableView:(NSTableView *)tableView isGroupRow:(NSInteger)row {
    (void)tableView;
    return self.rows[(NSUInteger)row].isHeader;
}

- (BOOL)tableView:(NSTableView *)tableView shouldSelectRow:(NSInteger)row {
    (void)tableView;
    return !self.rows[(NSUInteger)row].isHeader;
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification {
    (void)notification;
    [self updateButtonsForSelection];
}

- (nullable id)tableView:(NSTableView *)tableView
objectValueForTableColumn:(nullable NSTableColumn *)tableColumn
                     row:(NSInteger)row {
    (void)tableView;
    BSPickerRow *r = self.rows[(NSUInteger)row];
    if (r.isHeader) {
        return tableColumn ? ([tableColumn.identifier isEqualToString:@"name"] ? r.title : @"") : r.title;
    }
    NSString *cid = tableColumn.identifier;
    if ([cid isEqualToString:@"fav"]) {
        return r.favorite ? @"★" : @"☆";
    }
    if ([cid isEqualToString:@"name"]) {
        return r.title;
    }
    if ([cid isEqualToString:@"id"]) {
        return r.gameID;
    }
    if ([cid isEqualToString:@"won_played"]) {
        return [NSString stringWithFormat:@"%ld / %ld", (long)r.won, (long)r.played];
    }
    if ([cid isEqualToString:@"win_pct"]) {
        if (r.played > 0) {
            long pct = (long)llround(100.0 * (double)r.won / (double)r.played);
            return [NSString stringWithFormat:@"%ld%%", pct];
        }
        return @"—";
    }
    if ([cid isEqualToString:@"best_time"]) {
        if (r.bestTimeSeconds < 0) return @"--:--";
        NSInteger mins = r.bestTimeSeconds / 60;
        NSInteger secs = r.bestTimeSeconds % 60;
        return [NSString stringWithFormat:@"%02ld:%02ld", (long)mins, (long)secs];
    }
    return @"";
}

- (void)toggleFavoriteForGameID:(NSString *)gameID {
    if (gameID.length == 0) return;
    if (self.onToggleFavorite) {
        self.onToggleFavorite(gameID);
    } else {
        [self.statsStore toggleFavoriteForGame:gameID];
        [self rebuildRowsWithFilter:self.searchField.stringValue ?: @""];
    }
}

- (void)tableSingleClicked:(id)sender {
    (void)sender;
    NSInteger col = self.tableView.clickedColumn;
    NSInteger row = self.tableView.clickedRow;
    if (col == 0 && row >= 0 && row < (NSInteger)self.rows.count) {
        BSPickerRow *r = self.rows[(NSUInteger)row];
        if (!r.isHeader && r.gameID.length > 0) {
            [self toggleFavoriteForGameID:r.gameID];
        }
    }
}

- (void)toggleSelectedFavorite:(id)sender {
    (void)sender;
    NSInteger idx = self.tableView.selectedRow;
    if (idx < 0 || idx >= (NSInteger)self.rows.count) return;
    BSPickerRow *r = self.rows[(NSUInteger)idx];
    if (r.isHeader || r.gameID.length == 0) return;
    [self toggleFavoriteForGameID:r.gameID];
}

- (void)playSelected:(id)sender {
    (void)sender;
    NSInteger idx = self.tableView.selectedRow;
    if (idx < 0 || idx >= (NSInteger)self.rows.count) return;
    BSPickerRow *r = self.rows[(NSUInteger)idx];
    if (r.isHeader || r.gameID.length == 0) return;

    NSString *selected = [r.gameID copy];
    [self.window close];
    if (self.onSelectGame) {
        self.onSelectGame(selected);
    }
}

- (void)cancelAction:(id)sender {
    (void)sender;
    [self.window close];
}

@end
