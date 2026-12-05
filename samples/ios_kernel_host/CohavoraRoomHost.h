// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#import <Foundation/Foundation.h>
#include "cohavora_kernel_c.h"

// Use one host queue for calls and teardown. The room handle is borrowed until close.
@interface CohavoraRoomHost : NSObject
@property(nonatomic, readonly) cohavora_room *room;
- (nullable instancetype)init;
- (cohavora_status)connectTo:(NSString *)url token:(NSString *)token
                  completion:(cohavora_completion_fn)completion context:(void *)context;
- (void)close;
@end
