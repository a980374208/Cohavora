// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * Removes the specified ended meeting from the meeting schedule list (exact match by meeting ID or formatted meeting number).
 */
fun removeEndedMeetingFromList(
    meetings: List<MeetingScheduleItem>,
    endedMeetingId: String
): List<MeetingScheduleItem> {
    val normEnded = normalizeMeetingId(endedMeetingId)
    if (normEnded.isEmpty()) return meetings
    return meetings.filterNot { item ->
        normalizeMeetingId(item.id) == normEnded || normalizeMeetingId(item.meetingCode) == normEnded
    }
}
