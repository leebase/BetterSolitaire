#import "BSGamePickerController.h"
#include "bs_catalog.h"

@interface BSPickerRow : NSObject
@property (nonatomic, assign) BOOL isHeader;
@property (nonatomic, copy) NSString *title;
@property (nonatomic, copy) NSString *gameID;
@property (nonatomic, assign) NSInteger played;
@property (nonatomic, assign) NSInteger won;
@end

@implementation BSPickerRow
@end

@interface BSGamePickerController () <NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate>
@property (nonatomic, strong) NSDictionary<NSString *, NSDictionary *> *stats;
@property (nonatomic, copy) NSString *currentGameID;
@property (nonatomic, strong) NSSearchField *searchField;
@property (nonatomic, strong) NSTableView *tableView;
@property (nonatomic, strong) NSButton *playButton;
@property (nonatomic, strong) NSMutableArray<BSPickerRow *> *rows;
@end

@implementation BSGamePickerController

- (instancetype)initWithStats:(NSDictionary<NSString *, NSDictionary *> *)stats
                  currentGame:(NSString *)currentGameID {
    NSRect frame = NSMakeRect(0, 0, 560, 520);
    NSPanel *panel = [[NSPanel alloc] initWithContentRect:frame
                                                styleMask:(NSWindowStyleMaskTitled |
                                                           NSWindowStyleMaskClosable |
                                                           NSWindowStyleMaskResizable)
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    panel.title = @"Select Solitaire Game";
    panel.releasedWhenClosed = NO;
    panel.minSize = NSMakeSize(460, 380);
    self = [super initWithWindow:panel];
    if (self) {
        _stats = [stats copy] ?: @{};
        _currentGameID = [currentGameID copy] ?: @"klondike";
        _rows = [NSMutableArray array];
        [self buildUI];
        [self rebuildRowsWithFilter:@""];
    }
    return self;
}

- (void)buildUI {
    NSView *root = self.window.contentView;

    self.searchField = [[NSSearchField alloc] initWithFrame:NSZeroRect];
    self.searchField.translatesAutoresizingMaskIntoConstraints = NO;
    self.searchField.placeholderString = @"Search all 91 games (e.g. Klondike, Spider, Yukon)...";
    self.searchField.delegate = self;
    [root addSubview:self.searchField];

    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSBezelBorder;

    self.tableView = [[NSTableView alloc] initWithFrame:NSZeroRect];
    self.tableView.dataSource = self;
    self.tableView.delegate = self;
    self.tableView.doubleAction = @selector(playSelected:);
    self.tableView.target = self;
    self.tableView.usesAlternatingRowBackgroundColors = YES;
    self.tableView.rowHeight = 24.0;

    NSTableColumn *colName = [[NSTableColumn alloc] initWithIdentifier:@"name"];
    colName.title = @"Game";
    colName.width = 250.0;
    [self.tableView addTableColumn:colName];

    NSTableColumn *colID = [[NSTableColumn alloc] initWithIdentifier:@"id"];
    colID.title = @"ID";
    colID.width = 140.0;
    [self.tableView addTableColumn:colID];

    NSTableColumn *colStats = [[NSTableColumn alloc] initWithIdentifier:@"stats"];
    colStats.title = @"Played / Won";
    colStats.width = 120.0;
    [self.tableView addTableColumn:colStats];

    scroll.documentView = self.tableView;
    [root addSubview:scroll];

    self.playButton = [NSButton buttonWithTitle:@"Play Game" target:self action:@selector(playSelected:)];
    self.playButton.translatesAutoresizingMaskIntoConstraints = NO;
    self.playButton.keyEquivalent = @"\r";
    [root addSubview:self.playButton];

    NSButton *cancelBtn = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancelAction:)];
    cancelBtn.translatesAutoresizingMaskIntoConstraints = NO;
    cancelBtn.keyEquivalent = @"\033";
    [root addSubview:cancelBtn];

    [NSLayoutConstraint activateConstraints:@[
        [self.searchField.topAnchor constraintEqualToAnchor:root.topAnchor constant:14.0],
        [self.searchField.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],
        [self.searchField.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],

        [scroll.topAnchor constraintEqualToAnchor:self.searchField.bottomAnchor constant:10.0],
        [scroll.leadingAnchor constraintEqualToAnchor:root.leadingAnchor constant:14.0],
        [scroll.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],
        [scroll.bottomAnchor constraintEqualToAnchor:self.playButton.topAnchor constant:-12.0],

        [self.playButton.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-14.0],
        [self.playButton.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-14.0],
        [cancelBtn.centerYAnchor constraintEqualToAnchor:self.playButton.centerYAnchor],
        [cancelBtn.trailingAnchor constraintEqualToAnchor:self.playButton.leadingAnchor constant:-10.0],
    ]];
}

- (void)reloadWithStats:(NSDictionary<NSString *, NSDictionary *> *)stats
            currentGame:(NSString *)currentGameID {
    self.stats = [stats copy] ?: @{};
    self.currentGameID = [currentGameID copy] ?: @"klondike";
    [self rebuildRowsWithFilter:self.searchField.stringValue ?: @""];
}

- (BSPickerRow *)makeRowForGameID:(NSString *)gid {
    char buf[128] = {0};
    bs_catalog_format_display_name(gid.UTF8String, buf, sizeof(buf));
    NSDictionary *st = self.stats[gid];

    BSPickerRow *r = [[BSPickerRow alloc] init];
    r.isHeader = NO;
    r.gameID = gid;
    r.title = [NSString stringWithUTF8String:buf];
    r.played = [st[@"played"] integerValue];
    r.won = [st[@"won"] integerValue];
    return r;
}

- (void)rebuildRowsWithFilter:(NSString *)filterText {
    [self.rows removeAllObjects];
    NSString *q = [[filterText stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]] lowercaseString];

    NSArray<NSString *> *flagships = @[@"klondike", @"freecell", @"spider"];
    NSMutableArray<BSPickerRow *> *flagRows = [NSMutableArray array];
    for (NSString *gid in flagships) {
        BSPickerRow *r = [self makeRowForGameID:gid];
        if (q.length == 0 ||
            [[r.title lowercaseString] containsString:q] ||
            [[r.gameID lowercaseString] containsString:q]) {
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
        if (q.length == 0 ||
            [[r.title lowercaseString] containsString:q] ||
            [[r.gameID lowercaseString] containsString:q]) {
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

- (nullable id)tableView:(NSTableView *)tableView
objectValueForTableColumn:(nullable NSTableColumn *)tableColumn
                     row:(NSInteger)row {
    (void)tableView;
    BSPickerRow *r = self.rows[(NSUInteger)row];
    if (r.isHeader) {
        return tableColumn ? ([tableColumn.identifier isEqualToString:@"name"] ? r.title : @"") : r.title;
    }
    if ([tableColumn.identifier isEqualToString:@"name"]) {
        return r.title;
    }
    if ([tableColumn.identifier isEqualToString:@"id"]) {
        return r.gameID;
    }
    if (r.played > 0) {
        long pct = (long)llround(100.0 * (double)r.won / (double)r.played);
        return [NSString stringWithFormat:@"%ld / %ld (%ld%%)", (long)r.played, (long)r.won, pct];
    }
    return @"0 / 0";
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
