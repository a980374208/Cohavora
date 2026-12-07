// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common, wantAgent, WantAgent } from '@kit.AbilityKit';
import { BusinessError, commonEventManager } from '@kit.BasicServicesKit';
import { notificationManager } from '@kit.NotificationKit';
import { AppStrings, CallType, IncomingCallBannerState } from 'core_model';
import { JsonFieldReader, SafeLogRedactor } from 'core_network';
import { EntryStrings } from './EntryStrings';

export const INCOMING_CALL_NOTIFICATION_ID: number = 9101;
export const WANT_EXTRA_CALL_ACTION: string = 'cohavora_call_action';
export const WANT_EXTRA_CALL_ID: string = 'cohavora_call_id';
export const ACTION_CALL_DECLINE: string = 'com.cohavora.harmony.ACTION_CALL_DECLINE';

const MAX_DISPLAY_TEXT_LEN: number = 80;

/**
 * Coordinates HarmonyOS incoming-call notification mutual exclusion:
 * - Only publishes high-priority SOCIAL_COMMUNICATION notification when `!appInForeground`
 *   and `incoming !== null` (and not suppressed by screen-share protection).
 * - Uses OperationType.SEND_COMMON_EVENT for the Decline button so background decline never
 *   pulls MainAbility to the foreground.
 * - Immediately cancels the notification whenever the app returns to foreground or the call ends.
 */
export class CallNotificationController {
  private readonly context: common.UIAbilityContext;
  private slotCreated: boolean = false;
  private activeNotificationCallId: string = '';
  private declineSubscriber: commonEventManager.CommonEventSubscriber | null = null;
  private onDeclineHandler: ((callId: string) => void) | null = null;

  constructor(context: common.UIAbilityContext) {
    this.context = context;
  }

  public registerDeclineReceiver(onDecline: (callId: string) => void): void {
    this.onDeclineHandler = onDecline;
    if (this.declineSubscriber !== null) {
      return;
    }
    try {
      const subInfo: commonEventManager.CommonEventSubscribeInfo = {
        events: [ACTION_CALL_DECLINE]
      };
      const subscriber: commonEventManager.CommonEventSubscriber =
        commonEventManager.createSubscriberSync(subInfo);
      this.declineSubscriber = subscriber;
      commonEventManager.subscribe(
        subscriber,
        (err: BusinessError, data: commonEventManager.CommonEventData) => {
          if (err !== undefined && err !== null && err.code !== 0) {
            return;
          }
          if (data.event !== ACTION_CALL_DECLINE) {
            return;
          }
          const dataRec: Record<string, Object> | null = JsonFieldReader.asRecord(data);
          const params: Record<string, Object> | null =
            dataRec !== null ? JsonFieldReader.obj(dataRec, 'parameters') : null;
          const callId: string = params !== null
            ? JsonFieldReader.str(params, 'callId', JsonFieldReader.str(params, WANT_EXTRA_CALL_ID)).trim()
            : '';
          if (callId.length === 0) {
            return;
          }
          this.cancel().catch(() => {});
          if (this.onDeclineHandler !== null) {
            this.onDeclineHandler(callId);
          }
        }
      );
    } catch (_err) {
      this.declineSubscriber = null;
    }
  }

  public unregisterDeclineReceiver(): void {
    this.onDeclineHandler = null;
    const sub: commonEventManager.CommonEventSubscriber | null = this.declineSubscriber;
    this.declineSubscriber = null;
    if (sub !== null) {
      try {
        commonEventManager.unsubscribe(sub);
      } catch (_err) {
      }
    }
  }

  private async ensureSocialSlot(): Promise<void> {
    if (this.slotCreated) {
      return;
    }
    try {
      await notificationManager.addSlot(notificationManager.SlotType.SOCIAL_COMMUNICATION);
      this.slotCreated = true;
    } catch (_err) {
    }
  }

  private async buildActionWantAgent(
    requestCode: number,
    callId: string,
    callAction: string
  ): Promise<WantAgent> {
    const params: Record<string, Object> = {};
    params[WANT_EXTRA_CALL_ID] = callId;
    params[WANT_EXTRA_CALL_ACTION] = callAction;

    const info: wantAgent.WantAgentInfo = {
      wants: [
        {
          bundleName: this.context.abilityInfo.bundleName,
          abilityName: this.context.abilityInfo.name,
          parameters: params
        }
      ],
      actionType: wantAgent.OperationType.START_ABILITY,
      requestCode: requestCode,
      actionFlags: [wantAgent.WantAgentFlags.UPDATE_PRESENT_FLAG]
    };
    return wantAgent.getWantAgent(info);
  }

  private async buildDeclineWantAgent(
    requestCode: number,
    callId: string
  ): Promise<WantAgent> {
    const params: Record<string, Object> = {};
    params['callId'] = callId;
    params[WANT_EXTRA_CALL_ID] = callId;
    params[WANT_EXTRA_CALL_ACTION] = 'decline';

    const info: wantAgent.WantAgentInfo = {
      wants: [
        {
          action: ACTION_CALL_DECLINE,
          bundleName: this.context.abilityInfo.bundleName,
          parameters: params
        }
      ],
      actionType: wantAgent.OperationType.SEND_COMMON_EVENT,
      requestCode: requestCode,
      actionFlags: [wantAgent.WantAgentFlags.UPDATE_PRESENT_FLAG]
    };
    return wantAgent.getWantAgent(info);
  }

  private static sanitizeDisplayText(raw: string): string {
    const redacted: string = SafeLogRedactor.redactText(raw)
      .split('\r')
      .join(' ')
      .split('\n')
      .join(' ')
      .trim();
    if (redacted.length > MAX_DISPLAY_TEXT_LEN) {
      return redacted.substring(0, MAX_DISPLAY_TEXT_LEN);
    }
    return redacted;
  }

  private static isBannerMeetingInvite(banner: IncomingCallBannerState): boolean {
    const rec: Record<string, Object> | null = JsonFieldReader.asRecord(banner);
    if (rec === null) {
      return false;
    }
    return (
      JsonFieldReader.bool(rec, 'isMeetingInvite', false) ||
      JsonFieldReader.str(rec, 'mode').trim().toLowerCase() === 'meeting_invite'
    );
  }

  private static resolveBannerMeetingTitle(banner: IncomingCallBannerState): string {
    const rec: Record<string, Object> | null = JsonFieldReader.asRecord(banner);
    if (rec === null) {
      return '';
    }
    return CallNotificationController.sanitizeDisplayText(JsonFieldReader.str(rec, 'meetingTitle'));
  }

  private static buildNotificationTitle(isMeetingInvite: boolean, isVideo: boolean): string {
    if (isMeetingInvite) {
      return AppStrings.currentLanguageCode() === 'en' ? 'Meeting Invitation' : '邀请你加入会议';
    }
    return EntryStrings.incomingCallTitle(isVideo);
  }

  private static buildNotificationBody(
    callerName: string,
    isMeetingInvite: boolean,
    isVideo: boolean,
    meetingTitle: string
  ): string {
    const isEn: boolean = AppStrings.currentLanguageCode() === 'en';
    const safeCaller: string = callerName.length > 0
      ? callerName
      : (isEn ? 'Incoming Call' : '新来电');
    if (isMeetingInvite) {
      if (meetingTitle.length > 0) {
        return isEn
          ? `${safeCaller} invited you to "${meetingTitle}"`
          : `${safeCaller} 邀请你加入「${meetingTitle}」`;
      }
      return isEn ? `${safeCaller} · Meeting Invitation` : `${safeCaller} 发起会议邀请`;
    }
    const baseBody: string = EntryStrings.notifyIncomingCallBody(safeCaller, isVideo);
    if (meetingTitle.length > 0) {
      return `${baseBody} · ${meetingTitle}`;
    }
    return baseBody;
  }

  public async syncNotification(
    incoming: IncomingCallBannerState | null,
    appInForeground: boolean,
    suppressedByShareProtection: boolean
  ): Promise<void> {
    const shouldShow: boolean =
      !appInForeground &&
      !suppressedByShareProtection &&
      incoming !== null &&
      incoming.visible &&
      incoming.callId.length > 0;

    if (!shouldShow) {
      await this.cancel();
      return;
    }

    const banner: IncomingCallBannerState = incoming as IncomingCallBannerState;
    if (this.activeNotificationCallId === banner.callId) {
      return;
    }

    await this.ensureSocialSlot();
    try {
      try {
        await notificationManager.requestEnableNotification(this.context);
      } catch (_permErr) {
      }
      const openAgent: WantAgent = await this.buildActionWantAgent(9100, banner.callId, 'open');
      const acceptAgent: WantAgent = await this.buildActionWantAgent(9102, banner.callId, 'accept');
      const declineAgent: WantAgent = await this.buildDeclineWantAgent(9103, banner.callId);

      const isVideo: boolean = banner.callType === CallType.VIDEO;
      const isMeetingInvite: boolean = CallNotificationController.isBannerMeetingInvite(banner);
      const meetingTitle: string = CallNotificationController.resolveBannerMeetingTitle(banner);
      const safeCaller: string = CallNotificationController.sanitizeDisplayText(
        banner.callerName.trim().length > 0 ? banner.callerName : banner.callerUserId
      );
      const req: notificationManager.NotificationRequest = {
        id: INCOMING_CALL_NOTIFICATION_ID,
        notificationSlotType: notificationManager.SlotType.SOCIAL_COMMUNICATION,
        content: {
          notificationContentType: notificationManager.ContentType.NOTIFICATION_CONTENT_BASIC_TEXT,
          normal: {
            title: CallNotificationController.buildNotificationTitle(isMeetingInvite, isVideo),
            text: CallNotificationController.buildNotificationBody(
              safeCaller,
              isMeetingInvite,
              isVideo,
              meetingTitle
            ),
            additionalText: EntryStrings.appName()
          }
        },
        wantAgent: openAgent,
        actionButtons: [
          {
            title: EntryStrings.notifyAccept(),
            wantAgent: acceptAgent
          },
          {
            title: EntryStrings.notifyDecline(),
            wantAgent: declineAgent
          }
        ],
        isOngoing: true,
        isAlertOnce: false,
        tapDismissed: true
      };
      await notificationManager.publish(req);
      this.activeNotificationCallId = banner.callId;
    } catch (_err) {
    }
  }

  public async cancel(): Promise<void> {
    if (this.activeNotificationCallId.length === 0) {
      try {
        await notificationManager.cancel(INCOMING_CALL_NOTIFICATION_ID);
      } catch (_err) {
      }
      return;
    }
    this.activeNotificationCallId = '';
    try {
      await notificationManager.cancel(INCOMING_CALL_NOTIFICATION_ID);
    } catch (_err) {
    }
  }
}
