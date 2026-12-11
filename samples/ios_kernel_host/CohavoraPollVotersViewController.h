// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#import <UIKit/UIKit.h>

@class CohavoraRoomHost;

NS_ASSUME_NONNULL_BEGIN

/// Present for a named poll whose results the viewer can see. Use the host on the main queue.
@interface CohavoraPollVotersViewController : UITableViewController
- (instancetype)initWithHost:(CohavoraRoomHost *)host
                       pollId:(NSString *)pollId
                        title:(NSString *)title
                 optionTitles:(NSArray<NSString *> *)optionTitles;
/// Forward the poll's current visibility. Pass NO when the poll or room is removed.
- (void)setResultsVisible:(BOOL)visible;
- (instancetype)initWithStyle:(UITableViewStyle)style NS_UNAVAILABLE;
- (instancetype)initWithNibName:(nullable NSString *)nibNameOrNil
                          bundle:(nullable NSBundle *)nibBundleOrNil NS_UNAVAILABLE;
- (instancetype)initWithCoder:(NSCoder *)coder NS_UNAVAILABLE;
@end

NS_ASSUME_NONNULL_END
