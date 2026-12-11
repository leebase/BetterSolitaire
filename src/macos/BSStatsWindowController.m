#import "BSStatsWindowController.h"
#include "bs_catalog.h"

#include <math.h>

@interface BSStatsWindowController () <NSTableViewDataSource, NSTableViewDelegate>

@property (nonatomic, strong) BSStatsStore *statsStore;
@property (nonatomic, copy) NSString *currentGameID;
@property (nonatomic, strong) NSArray<BSGameStatsEntry *> *entries;

@property (nonatomic, strong) NSTextField *headerTitleLabel;
@property (nonatomic, strong) NSTextField *headerSummaryLabel;
@property (nonatomic, strong) NSTableView *tableView;
@property (nonatomic, strong) NSButton *resetCurrentButton;
@property (nonatomic, strong) NSButton *resetAllButton;

@end

@implementation BSStatsWindowController

- (instancetype)initWithStatsStore:(BSStatsStore *)statsStore
                       currentGame:(NSString *)currentGameID {
    NSRect frame = NSMakeRect(0, 0, 640, 480);
    NSPanel *panel = [[NSPanel alloc] initWithContentRect:frame
                                                styleMask:(NSWindowStyleMaskTitled |
                                                           NSWindowStyleMaskClosable |
                                                           NSWindowStyleMaskResizable)
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    panel.title = @"Statistics";
    panel.releasedWhenClosed = NO;
    panel.minSize = NSMakeSize(520, 360);
    self = [super initWithWindow:panel];
    if (self) {
        _statsStore = statsStore;
        _currentGameID = [currentGameID copy] ?: @"klondike";
        _entries = @[];
        [self buildUI];
        [self reloadWithStatsStore:statsStore currentGame:self.currentGameID];
    }
    return self;
}

- (void)buildUI {
    NSView *root = self.window.contentView;

    NSBox *summaryBox = [[NSBox alloc] initWithFrame:NSZeroRect];
    summaryBox.translatesAutoresizingMaskIntoConstraints = NO;
    summaryBox.boxType = NSBoxCustom;
    summaryBox.cornerRadius = 8.0;
    summaryBox.fillColor = [NSColor colorWithWhite:0.5 alpha:0.08];
    summaryBox.borderColor = [NSColor colorWithWhite:0.5 alpha:0.20];
    summaryBox.borderWidth = 1.0;
    summaryBox.titlePosition = NSNoTitle;
    [root addSubview:summaryBox];

    self.headerTitleLabel = [NSTextField labelWithString:@"Klondike"];
    self.headerTitleLabel.translatesAutoresizingMaskIntoConstraints = NO;
    self.headerTitleLabel.font = [NSFont systemFontOfSize:16.0 weight:NSFontWeightSemibold];

    self.headerSummaryLabel = [NSTextField labelWithString:@""];
    self.headerSummaryLabel.translatesAutoresizingMaskIntoConstraints = NO;
    self.headerSummaryLabel.font = [NSFont monospacedDigitSystemFontOfSize:12.5 weight:NSFontWeightRegular];
    self.headerSummaryLabel.textColor = [NSColor secondaryLabelColor];
    self.headerSummaryLabel.lineBreakMode = NSLineBreakByWordWrapping;

    [summaryBox addSubview:self.headerTitleLabel];
    [summaryBox addSubview:self.headerSummaryLabel];

    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSBezelBorder;

    self.tableView = [[NSTableView alloc] initWithFrame:NSZeroRect];
    self.tableView.dataSource = self;
    self.tableView.delegate = self;
    self.tableView.usesAlternatingRowBackgroundColors = YES;
    self.tableView.rowHeight = 22.0;

    NSArray<NSArray *> *cols = @[
        @[@"name", @"Game", @200.0],
        @[@"played", @"Played", @70.0],
        @[@"won", @"Won", @70.0],
        @[@"pct", @"Win %", @75.0],
        @[@"streak", @"Best Streak", @90.0],
        @[@"time", @"Best Time", @95.0],
    ];
    for (NSArray *spec in cols) {
        NSTableColumn *col = [[NSTableColumn alloc] initWithIdentifier:spec[0]];
        col.title = spec[1];
        col.width = [spec[2] doubleValue];
        if (![spec[0] isEqualToString:@"name"]) {
            col.headerCell.alignment = NSTextAlignmentRight;
        }
        [self.tableView addTableColumn:col];
    }

    scroll.documentView = self.tableView;
    [root addSubview:scroll];

    self.resetCurrentButton = [NSButton buttonWithTitle:@"Reset Current Game"
                                                 target:self
                                                 action:@selector(resetCurrentAction:)];
    self.resetCurrentButton.translatesAutoresizingMaskIntoConstraints = NO;

    self.resetAllButton = [NSButton buttonWithTitle:@"Reset All"
                                             target:self
                                             action:@selector(resetAllAction:)];
    self.resetAllButton.translatesAutoresizingMaskIntoConstraints = NO;

    NSButton *closeBtn = [NSButton buttonWithTitle:@"Close" target:self action:@selector(closeAction:)];
    closeBtn.translatesAutoresizingMaskIntoConstraints = NO;
    closeBtn.keyEquivalent = @"\033";

    [root addSubview:self.resetCurrentButton];
    [root addSubview:self.resetAllButton];
    [root addSubview:closeBtn];

    [NSLayoutConstraint activateConstraints:@[
        [summaryBox.topAnchor constraintEqualToAnchor:root.topAnchor constant:14.0],
        [summaryBox.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],
        [summaryBox.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],

        [self.headerTitleLabel.topAnchor constraintEqualToAnchor:summaryBox.topAnchor constant:10.0],
        [self.headerTitleLabel.leadingAnchor constraintEqualToAnchor:summaryBox.leadingAnchor constant:12.0],
        [self.headerTitleLabel.trailingAnchor constraintEqualToAnchor:summaryBox.trailingAnchor constant:-12.0],

        [self.headerSummaryLabel.topAnchor constraintEqualToAnchor:self.headerTitleLabel.bottomAnchor constant:4.0],
        [self.headerSummaryLabel.leadingAnchor constraintEqualToAnchor:summaryBox.leadingAnchor constant:12.0],
        [self.headerSummaryLabel.trailingAnchor constraintEqualToAnchor:summaryBox.trailingAnchor constant:-12.0],
        [self.headerSummaryLabel.bottomAnchor constraintEqualToAnchor:summaryBox.bottomAnchor constant:-10.0],

        [scroll.topAnchor constraintEqualToAnchor:summaryBox.bottomAnchor constant:12.0],
        [scroll.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],
        [scroll.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],
        [scroll.bottomAnchor constraintEqualToAnchor:closeBtn.topAnchor constant:-12.0],

        [self.resetCurrentButton.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-14.0],
        [self.resetCurrentButton.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],
        [self.resetAllButton.centerYAnchor constraintEqualToAnchor:self.resetCurrentButton.centerYAnchor],
        [self.resetAllButton.leadingAnchor constraintEqualToAnchor:self.resetCurrentButton.trailingAnchor constant:10.0],

        [closeBtn.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-14.0],
        [closeBtn.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],
    ]];
}

- (void)reloadWithStatsStore:(BSStatsStore *)statsStore
                 currentGame:(NSString *)currentGameID {
    self.statsStore = statsStore;
    self.currentGameID = [currentGameID copy] ?: @"klondike";
    self.entries = [statsStore allPlayedEntriesSorted];

    char dispBuf[128] = {0};
    bs_catalog_format_display_name(self.currentGameID.UTF8String, dispBuf, sizeof(dispBuf));
    NSString *dispName = [NSString stringWithUTF8String:dispBuf];
    self.headerTitleLabel.stringValue = [NSString stringWithFormat:@"Current Game: %@", dispName];

    BSGameStatsEntry *cur = [statsStore entryForGame:self.currentGameID];
    if (cur && cur.played > 0) {
        NSString *scoreStr = cur.hasBestScore ? [NSString stringWithFormat:@"  |  Best Score: %ld", (long)cur.bestScore] : @"";
        self.headerSummaryLabel.stringValue = [NSString stringWithFormat:
            @"Played: %ld  |  Won: %ld (%.0f%%)  |  Streak: %ld (Best: %ld)  |  Best Time: %@%@",
            (long)cur.played,
            (long)cur.won,
            cur.winPercentage,
            (long)cur.currentStreak,
            (long)cur.bestStreak,
            [cur formattedBestTime],
            scoreStr];
    } else {
        self.headerSummaryLabel.stringValue = @"Played: 0  |  Won: 0 (0%)  |  Streak: 0 (Best: 0)  |  Best Time: --:--";
    }

    self.resetCurrentButton.enabled = (cur != nil && cur.played > 0);
    self.resetAllButton.enabled = (self.entries.count > 0);
    [self.tableView reloadData];
}

- (void)resetCurrentAction:(id)sender {
    (void)sender;
    char dispBuf[128] = {0};
    bs_catalog_format_display_name(self.currentGameID.UTF8String, dispBuf, sizeof(dispBuf));

    if (!self.statsStore.headlessMode) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = [NSString stringWithFormat:@"Reset %s Statistics?", dispBuf];
        alert.informativeText = @"This will clear played, won, streak, and best time records for the current game.";
        alert.alertStyle = NSAlertStyleWarning;
        [alert addButtonWithTitle:@"Reset"];
        [alert addButtonWithTitle:@"Cancel"];
        if ([alert runModal] != NSAlertFirstButtonReturn) {
            return;
        }
    }

    if (self.onResetCurrentGame) {
        self.onResetCurrentGame(self.currentGameID);
    }
}

- (void)resetAllAction:(id)sender {
    (void)sender;
    if (!self.statsStore.headlessMode) {
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"Reset All Statistics?";
        alert.informativeText = @"This will permanently clear statistics across all 91 games.";
        alert.alertStyle = NSAlertStyleWarning;
        [alert addButtonWithTitle:@"Reset All"];
        [alert addButtonWithTitle:@"Cancel"];
        if ([alert runModal] != NSAlertFirstButtonReturn) {
            return;
        }
    }

    if (self.onResetAllStats) {
        self.onResetAllStats();
    }
}

- (void)closeAction:(id)sender {
    (void)sender;
    [self.window close];
}

#pragma mark - NSTableViewDataSource / Delegate

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    (void)tableView;
    return (NSInteger)self.entries.count;
}

- (nullable id)tableView:(NSTableView *)tableView
objectValueForTableColumn:(nullable NSTableColumn *)tableColumn
                     row:(NSInteger)row {
    (void)tableView;
    if (row < 0 || row >= (NSInteger)self.entries.count) return @"";
    BSGameStatsEntry *e = self.entries[(NSUInteger)row];
    NSString *cid = tableColumn.identifier;
    if ([cid isEqualToString:@"name"]) {
        char buf[128] = {0};
        bs_catalog_format_display_name(e.gameID.UTF8String, buf, sizeof(buf));
        return [NSString stringWithUTF8String:buf];
    }
    if ([cid isEqualToString:@"played"]) {
        return [NSString stringWithFormat:@"%ld", (long)e.played];
    }
    if ([cid isEqualToString:@"won"]) {
        return [NSString stringWithFormat:@"%ld", (long)e.won];
    }
    if ([cid isEqualToString:@"pct"]) {
        return [NSString stringWithFormat:@"%ld%%", (long)llround(e.winPercentage)];
    }
    if ([cid isEqualToString:@"streak"]) {
        return [NSString stringWithFormat:@"%ld", (long)e.bestStreak];
    }
    if ([cid isEqualToString:@"time"]) {
        return [e formattedBestTime];
    }
    return @"";
}

@end
