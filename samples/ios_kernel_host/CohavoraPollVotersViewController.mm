// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#import "CohavoraPollVotersViewController.h"
#import "CohavoraRoomHost.h"
#import <dispatch/dispatch.h>

@interface CohavoraPollVotersViewController ()
- (void)finishPage:(uintptr_t)request
            status:(cohavora_status)status
            pollId:(NSString * _Nullable)pollId
           payload:(NSData * _Nullable)payload
            detail:(NSString * _Nullable)detail;
- (void)updateFooter;
@end

// The main-queue registry keeps no view alive if room retirement suppresses its callback.
static NSMapTable<NSNumber *, CohavoraPollVotersViewController *> *PendingVoterPages() {
    static NSMapTable<NSNumber *, CohavoraPollVotersViewController *> *pages =
        [NSMapTable strongToWeakObjectsMapTable];
    return pages;
}

static void OnVoterPage(cohavora_status status, const char *pollId, const char *json,
                        const char *detail, void *context) {
    const auto request = reinterpret_cast<uintptr_t>(context);
    NSString *resultPollId = pollId ? [NSString stringWithUTF8String:pollId] : nil;
    NSData *payload = json ? [[NSString stringWithUTF8String:json] dataUsingEncoding:NSUTF8StringEncoding] : nil;
    NSString *safeDetail = detail ? [NSString stringWithUTF8String:detail] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        [[PendingVoterPages() objectForKey:@(request)] finishPage:request
                                                           status:status
                                                           pollId:resultPollId
                                                          payload:payload
                                                           detail:safeDetail];
    });
}

@implementation CohavoraPollVotersViewController {
    __weak CohavoraRoomHost *_host;
    cohavora_room *_room;
    NSString *_pollId;
    NSArray<NSString *> *_optionTitles;
    NSArray<NSArray<NSString *> *> *_voters;
    UIButton *_moreButton;
    uintptr_t _request;
    uint32_t _offset;
    BOOL _hasMore;
    BOOL _failed;
    BOOL _resultsVisible;
}

- (instancetype)initWithHost:(CohavoraRoomHost *)host
                       pollId:(NSString *)pollId
                        title:(NSString *)title
                 optionTitles:(NSArray<NSString *> *)optionTitles {
    self = [super initWithStyle:UITableViewStyleInsetGrouped];
    if (self) {
        _host = host;
        _room = host.room;
        _pollId = [pollId copy];
        _optionTitles = [optionTitles copy];
        _hasMore = YES;
        _resultsVisible = YES;
        self.title = title;
    }
    return self;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    [self.tableView registerClass:UITableViewCell.class forCellReuseIdentifier:@"Voter"];
    _moreButton = [UIButton buttonWithType:UIButtonTypeSystem];
    _moreButton.frame = CGRectMake(0, 0, CGRectGetWidth(self.tableView.bounds), 48);
    [_moreButton addTarget:self action:@selector(loadVoterPage) forControlEvents:UIControlEventTouchUpInside];
    [self loadVoterPage];
}

- (void)viewWillDisappear:(BOOL)animated {
    [super viewWillDisappear:animated];
    if (_request) {
        [PendingVoterPages() removeObjectForKey:@(_request)];
        _request = 0;
        [self updateFooter];
    }
}

- (void)setResultsVisible:(BOOL)visible {
    if (_resultsVisible == visible) return;
    _resultsVisible = visible;
    if (!visible) {
        if (_request) [PendingVoterPages() removeObjectForKey:@(_request)];
        _request = 0;
        _voters = nil;
        _offset = 0;
        _failed = NO;
        _hasMore = YES;
        if (self.isViewLoaded) [self.tableView reloadData];
    }
    if (self.isViewLoaded) [self updateFooter];
}

- (void)loadVoterPage {
    if (!_resultsVisible || _request || (!_hasMore && !_failed)) return;
    CohavoraRoomHost *host = _host;
    if (!host.room || host.room != _room) {
        [self setResultsVisible:NO];
        return;
    }
    static uintptr_t nextRequest = 0;
    const auto request = ++nextRequest;
    _request = request;
    _failed = NO;
    [PendingVoterPages() setObject:self forKey:@(request)];
    [self updateFooter];
    const auto status = [host requestPollDetailAsyncForPollId:_pollId
                                                     offset:_offset
                                                 completion:&OnVoterPage
                                                   userData:reinterpret_cast<void *>(request)];
    if (status != COHAVORA_STATUS_OK) {
        [self finishPage:request status:status pollId:nil payload:nil detail:nil];
        return;
    }

    // Room retirement can suppress completion before the native RPC timeout reaches the view.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        [[PendingVoterPages() objectForKey:@(request)] finishPage:request
                                                           status:COHAVORA_STATUS_INVALID_STATE
                                                           pollId:nil
                                                          payload:nil
                                                           detail:nil];
    });
}

- (void)finishPage:(uintptr_t)request
            status:(cohavora_status)status
            pollId:(NSString *)pollId
           payload:(NSData *)payload
            detail:(NSString *)detail {
    if (request != _request) return;
    [PendingVoterPages() removeObjectForKey:@(request)];
    _request = 0;
    if (!_host.room || _host.room != _room) {
        [self setResultsVisible:NO];
        return;
    }
    id json = payload && status == COHAVORA_STATUS_OK && [pollId isEqualToString:_pollId]
        ? [NSJSONSerialization JSONObjectWithData:payload options:0 error:nullptr] : nil;
    NSDictionary *page = [json isKindOfClass:NSDictionary.class] ? json : nil;
    id options = page[@"detail_option_voters"];
    id next = page[@"detail_next_offset"];
    BOOL hasMore = [page[@"detail_has_more"] boolValue];
    const double offset = [next isKindOfClass:NSNumber.class] ? [next doubleValue] : -1;
    _failed = ![page[@"ok"] boolValue] || ![_pollId isEqual:page[@"detail_poll_id"]] ||
        ![options isKindOfClass:NSArray.class] || [options count] == 0 ||
        !(offset >= _offset && offset <= UINT32_MAX) || offset != static_cast<uint32_t>(offset) ||
        (hasMore && offset == _offset);
    if (_failed) {
        if ([detail isEqualToString:@"detail_unavailable"]) {
            _voters = nil;
            _offset = 0;
            [self.tableView reloadData];
        }
    } else {
        NSMutableArray<NSArray<NSString *> *> *merged = [NSMutableArray array];
        for (id names in options) {
            const NSUInteger index = merged.count;
            NSMutableOrderedSet<NSString *> *unique = index < _voters.count
                ? [NSMutableOrderedSet orderedSetWithArray:_voters[index]] : [NSMutableOrderedSet orderedSet];
            if ([names isKindOfClass:NSArray.class]) {
                for (id name in names) {
                    if ([name isKindOfClass:NSString.class] && [name length] > 0) [unique addObject:name];
                }
            }
            [merged addObject:unique.array];
        }
        _voters = merged;
        _offset = static_cast<uint32_t>(offset);
        _hasMore = hasMore;
        [self.tableView reloadData];
    }
    [self updateFooter];
}

- (void)updateFooter {
    NSString *label = _request ? NSLocalizedString(@"Loading voters…", nil)
        : _failed ? NSLocalizedString(@"Could not load voters. Retry", nil)
                  : NSLocalizedString(@"Load more voters", nil);
    [_moreButton setTitle:label forState:UIControlStateNormal];
    _moreButton.enabled = !_request;
    self.tableView.tableFooterView = (_resultsVisible && (_hasMore || _failed || _request)) ? _moreButton : nil;
}

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tableView {
    return _voters.count;
}

- (NSInteger)tableView:(UITableView *)tableView numberOfRowsInSection:(NSInteger)section {
    return _voters[section].count;
}

- (NSString *)tableView:(UITableView *)tableView titleForHeaderInSection:(NSInteger)section {
    return section < (NSInteger)_optionTitles.count ? _optionTitles[section]
        : [NSString localizedStringWithFormat:NSLocalizedString(@"Option %ld", nil), (long)section + 1];
}

- (UITableViewCell *)tableView:(UITableView *)tableView cellForRowAtIndexPath:(NSIndexPath *)indexPath {
    UITableViewCell *cell = [tableView dequeueReusableCellWithIdentifier:@"Voter" forIndexPath:indexPath];
    cell.textLabel.text = _voters[indexPath.section][indexPath.row];
    cell.textLabel.numberOfLines = 0;
    cell.selectionStyle = UITableViewCellSelectionStyleNone;
    return cell;
}
@end
