// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { util } from '@kit.ArkTS';
import { voipCall } from '@kit.CallServiceKit';
import {
  AppStrings,
  AuthSession,
  CallInviteMessage,
  CallPhase,
  CallSession,
  CallType,
  IncomingCallBannerState,
  MeetingUiState,
  ParticipantUiState,
  UserSettings
} from 'core_model';
import { CohavoraLogger, KernelNativeBridge, NativeCallInviteSnapshot } from 'core_kernel';
import { CredentialStore, LoginPrefs } from 'core_storage';
import {
  CallInviteCoordinatorBridge,
  HttpApiResult,
  InviteKeySignal,
  JsonFieldReader,
  MeetingNetworkBoostController,
  OpenMeetingEndpoints,
  OpenMeetingHttpClient,
  OpenMeetingJsonParsers,
  UserEventStreamClient,
  UserStreamEvent,
  UserStreamEventKind
} from 'core_network';
import { MeetingRoomEngine } from 'core_media';
import { CallNotificationController } from '../CallNotificationController';
import { CallRingtonePlayer } from '../CallRingtonePlayer';
import { EntryStrings } from '../EntryStrings';
import { MeetingContinuousTask } from '../MeetingContinuousTask';
import {
  PUSH_WAKE_TYPE_CALL_CANCELLED,
  PUSH_WAKE_TYPE_CALL_ENDED,
  PUSH_WAKE_TYPE_CALL_INCOMING,
  PUSH_WAKE_TYPE_CALL_TIMEOUT,
  PushRegistrationStore,
  PushWakeSignal,
  isPushWakeSignalExpired
} from '../PushRegistrationStore';

const LOG_TAG: string = 'CallVoipCoord';

interface ActiveIncomingCall {
  invite: CallInviteMessage | null;
}

export interface CallJoinMediaDecision {
  micOn: boolean;
  camOn: boolean;
}

export interface CallStatePatch {
  inMeeting?: boolean;
  pipActive?: boolean;
  landscapeShareRequested?: boolean;
  incomingBanner?: IncomingCallBannerState | null;
  callSession?: CallSession | null;
  callRoomHandle?: number;
  callMicOn?: boolean;
  callSpeakerOn?: boolean;
  callCamOn?: boolean;
  statusBannerText?: string;
  activeTab?: string;
}

export interface CallVoipHost {
  getSession(): AuthSession | null;
  getAuthRevision(): number;
  getSettings(): UserSettings;
  isInMeeting(): boolean;
  getAppInForeground(): boolean;
  getIncomingBanner(): IncomingCallBannerState | null;
  getCallSession(): CallSession | null;
  getCallRoomHandle(): number;
  getCallMicOn(): boolean;
  getCallSpeakerOn(): boolean;
  getCallCamOn(): boolean;
  getMeetingId(): string;
  patchCallState(patch: CallStatePatch): void;
  leaveOrEndMeeting(endAllForRoom: boolean): Promise<void>;
  leaveActiveChannelVoiceIfNeeded(): Promise<void>;
  askForRoomKey(label: string): Promise<string>;
  syncMeetingAndCallPlatformState(): void;
  resumeSavedSession(): Promise<void>;
}

export class CallVoipCoordinator {
  public static resolveInitialMedia(call: CallSession, settings: UserSettings): CallJoinMediaDecision {
    if (call.isMeetingInvite === true) {
      return {
        micOn: settings.defaultMicOn,
        camOn: settings.defaultCameraOn
      };
    }
    return {
      micOn: true,
      camOn: call.callType === CallType.VIDEO
    };
  }

  private readonly httpClient: OpenMeetingHttpClient;
  private readonly eventStream: UserEventStreamClient;
  private readonly meetingEngine: MeetingRoomEngine;
  private readonly ringtonePlayer: CallRingtonePlayer;
  private readonly callNotification: CallNotificationController;
  private readonly continuousTask: MeetingContinuousTask;
  private readonly pushStore: PushRegistrationStore;
  private readonly networkBoost: MeetingNetworkBoostController;
  private readonly credentialStore: CredentialStore;
  private readonly host: CallVoipHost;

  private activeCallId: string = '';
  private lastReportedCallActiveId: string = '';
  private lastReportedCallAudioMicOn: boolean | null = null;
  private lastReportedCallAudioSpeakerOn: boolean | null = null;
  private systemVoipUiCallId: string = '';
  private endedDuringLookup: Set<string> | null = null;
  private incomingUiRevision: number = 0;
  private lastPushWakeSignature: string = '';
  private lastPushWakeAtMs: number = 0;
  private lastCallPipSig: string = '';
  private callCoordinator: CallInviteCoordinatorBridge | null = null;

  constructor(
    httpClient: OpenMeetingHttpClient,
    eventStream: UserEventStreamClient,
    meetingEngine: MeetingRoomEngine,
    ringtonePlayer: CallRingtonePlayer,
    callNotification: CallNotificationController,
    continuousTask: MeetingContinuousTask,
    pushStore: PushRegistrationStore,
    networkBoost: MeetingNetworkBoostController,
    credentialStore: CredentialStore,
    host: CallVoipHost
  ) {
    this.httpClient = httpClient;
    this.eventStream = eventStream;
    this.meetingEngine = meetingEngine;
    this.ringtonePlayer = ringtonePlayer;
    this.callNotification = callNotification;
    this.continuousTask = continuousTask;
    this.pushStore = pushStore;
    this.networkBoost = networkBoost;
    this.credentialStore = credentialStore;
    this.host = host;
  }

  public initForSession(userId: string): void {
    this.callCoordinator = new CallInviteCoordinatorBridge(userId);
  }

  public closeForLogout(): void {
    if (this.callCoordinator !== null) {
      this.callCoordinator.close();
      this.callCoordinator = null;
    }
  }

  public getActiveCallId(): string {
    return this.activeCallId;
  }

  public hasActiveOrSessionCall(): boolean {
    return this.activeCallId.length > 0 || this.host.getCallSession() !== null;
  }

  public clearBeforeJoiningMeeting(): void {
    this.activeCallId = '';
    if (this.host.getIncomingBanner() === null) {
      this.resetCallCoordinatorToIdle();
    }
    this.host.patchCallState({ callSession: null, callRoomHandle: 0 });
  }

  public async prepareLeaveForCall(): Promise<void> {
    const prevCallId: string = this.activeCallId.length > 0
      ? this.activeCallId
      : (this.host.getCallSession() !== null ? this.host.getCallSession()!.callId : '');
    await this.ringtonePlayer.stop();
    this.activeCallId = '';
    this.lastReportedCallActiveId = '';
    this.lastReportedCallAudioMicOn = null;
    this.lastReportedCallAudioSpeakerOn = null;
    this.lastCallPipSig = '';
    if (this.host.getIncomingBanner() === null) {
      this.resetCallCoordinatorToIdle();
    }
    if (prevCallId.length > 0) {
      PushRegistrationStore.reportCallState(
        prevCallId,
        voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'reportCallState.leave', err);
      });
    }
  }

  public handleEngineDisconnectForCall(): string {
    const endedCallId: string = this.activeCallId;
    this.activeCallId = '';
    if (endedCallId.length > 0) {
      this.lastReportedCallActiveId = '';
      this.lastReportedCallAudioMicOn = null;
      this.lastReportedCallAudioSpeakerOn = null;
      this.lastCallPipSig = '';
      if (this.host.getIncomingBanner() === null) {
        this.resetCallCoordinatorToIdle();
      }
      PushRegistrationStore.reportCallState(
        endedCallId,
        voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'reportCallState.disconnect', err);
      });
    }
    return endedCallId;
  }

  public handleEngineStateForDirectCall(
    mState: MeetingUiState,
    lastSyncedShareEnabled: boolean,
    lastSyncedShareParticipantId: string,
    onUpdateShareSync: (enabled: boolean, participantId: string) => void
  ): boolean {
    if (this.activeCallId.length === 0) {
      return false;
    }
    const nextHandle: number = this.meetingEngine.getRoomHandle();
    let updatedSession: CallSession | null = this.host.getCallSession();
    if (updatedSession !== null && mState.connected && updatedSession.phase === CallPhase.CONNECTING) {
      updatedSession = {
        callId: updatedSession.callId,
        roomName: updatedSession.roomName,
        livekitUrl: updatedSession.livekitUrl,
        livekitToken: updatedSession.livekitToken,
        e2eeRequired: updatedSession.e2eeRequired,
        peerUserId: updatedSession.peerUserId,
        peerNickname: updatedSession.peerNickname,
        peerFaceUrl: updatedSession.peerFaceUrl,
        callType: updatedSession.callType,
        phase: CallPhase.CONNECTED,
        isIncoming: updatedSession.isIncoming,
        startedAtMs: updatedSession.startedAtMs,
        connectedAtMs: Date.now(),
        endReason: ''
      };
      if (this.lastReportedCallActiveId !== updatedSession.callId) {
        this.lastReportedCallActiveId = updatedSession.callId;
        PushRegistrationStore.reportCallState(
          updatedSession.callId,
          voipCall.VoipCallState.VOIP_CALL_STATE_ACTIVE,
          updatedSession.callType === CallType.VIDEO
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'reportCallState.active', err);
        });
      }
    }
    if (this.activeCallId.length > 0 && this.lastReportedCallAudioMicOn !== mState.micEnabled) {
      this.lastReportedCallAudioMicOn = mState.micEnabled;
      PushRegistrationStore.reportCallAudio(
        this.activeCallId,
        mState.micEnabled
          ? voipCall.CallAudioEvent.AUDIO_EVENT_UNMUTED
          : voipCall.CallAudioEvent.AUDIO_EVENT_MUTED
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'reportCallAudio.mic', err);
      });
    }
    if (this.activeCallId.length > 0 && this.lastReportedCallAudioSpeakerOn !== mState.speakerEnabled) {
      this.lastReportedCallAudioSpeakerOn = mState.speakerEnabled;
      PushRegistrationStore.reportCallAudio(
        this.activeCallId,
        mState.speakerEnabled
          ? voipCall.CallAudioEvent.AUDIO_EVENT_SPEAKER_ON
          : voipCall.CallAudioEvent.AUDIO_EVENT_SPEAKER_OFF
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'reportCallAudio.speaker', err);
      });
    }
    const peerId: string = updatedSession !== null ? updatedSession.peerUserId.trim() : '';
    let peerCamEnabled: boolean = false;
    let peerTrackSid: string = '';
    if (peerId.length > 0) {
      for (let i: number = 0; i < mState.participants.length; i++) {
        const p: ParticipantUiState = mState.participants[i];
        if (!p.isLocal && p.identity === peerId) {
          peerCamEnabled = p.cameraEnabled;
          peerTrackSid = p.cameraTrackSid;
          break;
        }
      }
    }
    const callPipSig: string =
      `${peerId}|${peerCamEnabled ? 1 : 0}|${peerTrackSid}|${mState.frontCamera ? 1 : 0}|${mState.e2eeEnabled ? 1 : 0}`;
    const callPipChanged: boolean = callPipSig !== this.lastCallPipSig;
    const callChanged: boolean =
      this.host.isInMeeting() !== false ||
      this.host.getCallSession() !== updatedSession ||
      this.host.getCallRoomHandle() !== nextHandle ||
      this.host.getCallMicOn() !== mState.micEnabled ||
      this.host.getCallSpeakerOn() !== mState.speakerEnabled ||
      this.host.getCallCamOn() !== mState.cameraEnabled ||
      mState.screenShareEnabled !== lastSyncedShareEnabled ||
      mState.activeShareParticipantId !== lastSyncedShareParticipantId;
    if (!callChanged && !callPipChanged) {
      return true;
    }
    this.lastCallPipSig = callPipSig;
    if (callChanged) {
      onUpdateShareSync(mState.screenShareEnabled, mState.activeShareParticipantId);
      this.host.patchCallState({
        inMeeting: false,
        callSession: updatedSession,
        callRoomHandle: nextHandle,
        callMicOn: mState.micEnabled,
        callSpeakerOn: mState.speakerEnabled,
        callCamOn: mState.cameraEnabled
      });
    }
    this.host.syncMeetingAndCallPlatformState();
    return true;
  }

  public wireVoipUiEvents(): void {
    PushRegistrationStore.bindVoipCallUiEvents((info: voipCall.VoipCallUiEventInfo) => {
      if (info === undefined || info === null || info.voipCallUiEvent === undefined) {
        return;
      }
      const evt: voipCall.VoipCallUiEvent = info.voipCallUiEvent;
      const callId: string = typeof info.callId === 'string' ? info.callId : '';
      if (
        evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_VOICE_ANSWER ||
        evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_VIDEO_ANSWER
      ) {
        if (callId.length > 0) {
          this.acceptIncomingCall(callId).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'voipUi.accept', err);
          });
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_REJECT) {
        if (callId.length > 0) {
          this.declineIncomingCall(callId).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'voipUi.reject', err);
          });
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_HANGUP) {
        this.hangupCall().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'voipUi.hangup', err);
        });
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_MUTED) {
        if (this.meetingEngine.getState().micEnabled) {
          this.meetingEngine.toggleMicrophone(true).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'voipUi.mute', err);
          });
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_UNMUTED) {
        if (!this.meetingEngine.getState().micEnabled) {
          this.meetingEngine.toggleMicrophone(true).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'voipUi.unmute', err);
          });
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_SPEAKER_ON) {
        if (!this.meetingEngine.getState().speakerEnabled) {
          this.meetingEngine.toggleSpeaker();
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_SPEAKER_OFF) {
        if (this.meetingEngine.getState().speakerEnabled) {
          this.meetingEngine.toggleSpeaker();
        }
      }
    });
  }

  public bindCallDeclineReceiver(): void {
    this.callNotification.unregisterDeclineReceiver();
    this.callNotification.registerDeclineReceiver((callId: string) => {
      this.declineIncomingCall(callId).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'declineReceiver', err);
      });
    });
  }

  public unregisterDeclineReceiver(): void {
    this.callNotification.unregisterDeclineReceiver();
  }

  private isCallBusyLocal(): boolean {
    return this.host.isInMeeting() || this.activeCallId.length > 0;
  }

  public resetCallCoordinatorToIdle(): void {
    if (this.callCoordinator === null) {
      return;
    }
    try {
      const resetEvt: Record<string, Object> = {};
      resetEvt['type'] = 'call.reset';
      this.callCoordinator.reduceJson(JSON.stringify(resetEvt), Date.now());
    } catch (cErr) {
      CohavoraLogger.warn(LOG_TAG, 'resetCallCoordinator', cErr as Object);
    }
  }

  private completeCallHandoff(): void {
    if (this.callCoordinator === null) {
      return;
    }
    try {
      const handoffEvt: Record<string, Object> = {};
      handoffEvt['type'] = 'call.complete_handoff';
      const snap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
        JSON.stringify(handoffEvt),
        Date.now()
      );
      if (snap.phase !== '0') {
        this.resetCallCoordinatorToIdle();
      }
    } catch (cErr) {
      CohavoraLogger.warn(LOG_TAG, 'completeCallHandoff', cErr as Object);
      this.resetCallCoordinatorToIdle();
    }
  }

  private buildCallCoordinatorEventJson(
    typeStr: string,
    rawJson: string,
    fallbackCallId: string,
    localInMeeting: boolean
  ): string {
    const parsed: Record<string, Object> | null = rawJson.length > 0 ? JsonFieldReader.parseRecord(rawJson) : null;
    const evt: Record<string, Object> = {};
    if (parsed !== null) {
      const keys: Array<string> = Object.keys(parsed);
      for (let i: number = 0; i < keys.length; i++) {
        const k: string = keys[i];
        evt[k] = parsed[k];
      }
    }
    evt['type'] = typeStr;
    evt['localInMeeting'] = localInMeeting;
    const sessObj: Record<string, Object> | null = JsonFieldReader.obj(evt, 'session');
    const existingId: string = JsonFieldReader.str(
      evt,
      'callID',
      JsonFieldReader.str(
        evt,
        'callId',
        sessObj !== null
          ? JsonFieldReader.str(sessObj, 'callID', JsonFieldReader.str(sessObj, 'callId'))
          : ''
      )
    );
    if (existingId.length === 0 && fallbackCallId.length > 0) {
      evt['callID'] = fallbackCallId;
    }
    return JSON.stringify(evt);
  }

  private resolveCallEndNotice(
    kind: UserStreamEventKind,
    reasonRaw: string,
    wasOutgoing: boolean
  ): string {
    const norm: string = reasonRaw.trim().toLowerCase();
    if (kind === UserStreamEventKind.CALL_REJECTED) {
      return norm === 'busy' ? EntryStrings.callPeerBusy() : EntryStrings.callRejectedByPeer();
    }
    if (kind === UserStreamEventKind.CALL_CANCELLED) {
      return EntryStrings.callCancelled();
    }
    if (kind === UserStreamEventKind.CALL_TIMEOUT) {
      return wasOutgoing ? EntryStrings.callTimeoutNoAnswer() : EntryStrings.callIncomingTimeout();
    }
    return '';
  }

  public async startDirectCall(targetUserId: string, targetName: string, callType: CallType): Promise<boolean> {
    if (callType === CallType.UNKNOWN) {
      this.host.patchCallState({ statusBannerText: AppStrings.get('call_unsupported') });
      return false;
    }
    const session: AuthSession | null = this.host.getSession();
    const cleanTarget: string = targetUserId.trim();
    if (session === null || session.imToken.length === 0 || cleanTarget.length === 0) {
      return false;
    }
    if (this.host.isInMeeting()) {
      this.host.patchCallState({ statusBannerText: EntryStrings.callBlockedInMeeting() });
      return false;
    }
    if (
      this.activeCallId.length > 0 ||
      this.host.getCallSession() !== null ||
      this.host.getIncomingBanner() !== null
    ) {
      this.host.patchCallState({ statusBannerText: EntryStrings.callBlockedBusy() });
      return false;
    }

    await this.host.leaveActiveChannelVoiceIfNeeded();

    let callGen: number = 0;
    if (this.callCoordinator !== null) {
      try {
        const beginEvt: Record<string, Object> = {};
        beginEvt['type'] = 'call.begin_outgoing';
        beginEvt['callerUserID'] = session.userId;
        beginEvt['calleeUserID'] = cleanTarget;
        beginEvt['localInMeeting'] = false;
        const beginSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
          JSON.stringify(beginEvt),
          Date.now()
        );
        const beginTrans: Record<string, Object> | null = JsonFieldReader.parseRecord(beginSnap.stateJson);
        if (beginTrans !== null) {
          const accepted: boolean = JsonFieldReader.bool(beginTrans, 'accepted', true);
          if (!accepted) {
            const noticeCode: string = JsonFieldReader.str(beginTrans, 'noticeCode');
            this.host.patchCallState({
              statusBannerText: noticeCode === 'already_in_meeting'
                ? EntryStrings.callBlockedInMeeting()
                : EntryStrings.callBlockedBusy()
            });
            return false;
          }
          callGen = JsonFieldReader.num(beginTrans, 'callGeneration', 0);
        }
      } catch (cErr) {
        CohavoraLogger.warn(LOG_TAG, 'startDirectCall.beginOutgoing', cErr as Object);
      }
    }

    const callBody: Record<string, Object> = {};
    callBody['calleeUserID'] = cleanTarget;
    callBody['mode'] = 'direct';
    callBody['e2eeRequired'] = this.host.getSettings().e2eeEnabled;
    callBody['mediaType'] = callType === CallType.VIDEO ? 'video' : 'audio';

    const res = await this.httpClient.postJson<Record<string, Object>>(
      OpenMeetingEndpoints.CALL_START,
      callBody,
      (rec: Record<string, Object>) => rec
    );
    const sessObj: Record<string, Object> | null = res.data === null ? null : JsonFieldReader.obj(res.data, 'session');
    const parsedCall: CallInviteMessage | null = sessObj === null ? null : OpenMeetingJsonParsers.parseCallInviteMessage(sessObj);
    const unsupported: boolean = res.ok && (parsedCall === null || parsedCall.callType === CallType.UNKNOWN);
    if (!res.ok || res.data === null || sessObj === null || parsedCall === null || unsupported) {
      if (this.callCoordinator !== null) {
        try {
          const failEvt: Record<string, Object> = {};
          failEvt['type'] = 'call.outgoing_started';
          failEvt['ok'] = false;
          failEvt['callGeneration'] = callGen;
          failEvt['errorCode'] = res.errMsg.length > 0 ? res.errMsg : 'start_failed';
          const failSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
            JSON.stringify(failEvt),
            Date.now()
          );
          if (failSnap.phase !== '0') {
            this.resetCallCoordinatorToIdle();
          }
        } catch (cErr) {
          CohavoraLogger.warn(LOG_TAG, 'startDirectCall.failReduce', cErr as Object);
          this.resetCallCoordinatorToIdle();
        }
      }
      this.host.patchCallState({
        statusBannerText: unsupported ? AppStrings.get('call_unsupported') : (res.errMsg.trim().length > 0 ? res.errMsg : EntryStrings.callStartFailed())
      });
      return false;
    }

    const callId: string = parsedCall.callId;
    const roomName: string = JsonFieldReader.str(sessObj, 'meetingID', callId);
    const lkObj: Record<string, Object> | null =
      JsonFieldReader.obj(res.data, 'liveKit');
    let lkUrl: string = lkObj !== null ? JsonFieldReader.str(lkObj, 'url') : '';
    let lkTok: string = lkObj !== null ? JsonFieldReader.str(lkObj, 'token') : '';
    let e2eeReq: boolean =
      this.host.getSettings().e2eeEnabled || JsonFieldReader.bool(sessObj, 'e2eeRequired', false);

    let startTrans: Record<string, Object> | null = null;
    if (this.callCoordinator !== null) {
      try {
        const startedEvt: Record<string, Object> = {};
        startedEvt['type'] = 'call.outgoing_started';
        startedEvt['ok'] = true;
        startedEvt['callGeneration'] = callGen;
        startedEvt['callID'] = callId;
        startedEvt['meetingID'] = roomName;
        startedEvt['calleeUserID'] = cleanTarget;
        startedEvt['callerUserID'] = session.userId;
        startedEvt['mediaType'] = callType === CallType.VIDEO ? 'video' : 'audio';
        startedEvt['mode'] = JsonFieldReader.str(sessObj, 'mode', 'direct');
        startedEvt['e2eeRequired'] = e2eeReq;
        startedEvt['state'] = 'ringing';
        startedEvt['timeoutSec'] = JsonFieldReader.num(
          sessObj,
          'timeoutSec',
          JsonFieldReader.num(sessObj, 'timeoutSeconds', 45)
        );
        startedEvt['expiresAtMs'] = JsonFieldReader.num(sessObj, 'expiresAtMs', Date.now() + 45000);
        const startSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
          JSON.stringify(startedEvt),
          Date.now()
        );
        startTrans = JsonFieldReader.parseRecord(startSnap.stateJson);
      } catch (cErr) {
        CohavoraLogger.warn(LOG_TAG, 'startDirectCall.outgoingStarted', cErr as Object);
      }
    }

    if (startTrans !== null) {
      if (JsonFieldReader.bool(startTrans, 'emitEnded', false)) {
        const termReason: number = JsonFieldReader.num(startTrans, 'terminalReason', 0);
        const termSess: Record<string, Object> | null = JsonFieldReader.obj(startTrans, 'session');
        const termState: string = termSess !== null ? JsonFieldReader.str(termSess, 'state') : '';
        const termKind: UserStreamEventKind = termReason === 2
          ? UserStreamEventKind.CALL_CANCELLED
          : (termReason === 3 ? UserStreamEventKind.CALL_TIMEOUT : UserStreamEventKind.CALL_REJECTED);
        const earlyNotice: string = this.resolveCallEndNotice(termKind, termState, true);
        if (earlyNotice.length > 0) {
          this.host.patchCallState({ statusBannerText: earlyNotice });
        }
        return false;
      }

      const sendCancelId: string = JsonFieldReader.str(startTrans, 'sendCancelCallId').trim();
      if (sendCancelId.length > 0) {
        const cancelBody: Record<string, Object> = {};
        cancelBody['callID'] = sendCancelId;
        cancelBody['reason'] = 'hangup';
        this.httpClient.postJson<boolean>(
          OpenMeetingEndpoints.CALL_CANCEL,
          cancelBody,
          (_r: Record<string, Object>) => true
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'startDirectCall.sendCancel', err);
        });
        this.resetCallCoordinatorToIdle();
        return false;
      }

      if (JsonFieldReader.bool(startTrans, 'emitAcceptedHandoff', false)) {
        const earlyLk: Record<string, Object> | null = JsonFieldReader.obj(startTrans, 'livekit');
        if (earlyLk !== null) {
          if (lkUrl.length === 0) {
            lkUrl = JsonFieldReader.str(earlyLk, 'url');
          }
          if (lkTok.length === 0) {
            lkTok = JsonFieldReader.str(earlyLk, 'token');
          }
          if (JsonFieldReader.bool(earlyLk, 'e2eeRequired', false)) {
            e2eeReq = true;
          }
        }
        const connectingCall: CallSession = {
          callId: callId,
          roomName: roomName,
          livekitUrl: lkUrl,
          livekitToken: lkTok,
          e2eeRequired: e2eeReq,
          e2eeEnabled: e2eeReq,
          peerUserId: cleanTarget,
          peerNickname: targetName,
          peerFaceUrl: '',
          callType: callType,
          phase: CallPhase.CONNECTING,
          isIncoming: false,
          startedAtMs: Date.now(),
          connectedAtMs: 0,
          endReason: ''
        };
        this.completeCallHandoff();
        this.host.patchCallState({ callSession: connectingCall });
        if (lkUrl.length > 0 && lkTok.length > 0) {
          this.connectCall(connectingCall, session).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'startDirectCall.connectEarly', err);
          });
        }
        this.host.syncMeetingAndCallPlatformState();
        return true;
      }
    }

    const activeCall: CallSession = {
      callId: callId,
      roomName: roomName,
      livekitUrl: lkUrl,
      livekitToken: lkTok,
      e2eeRequired: e2eeReq,
      e2eeEnabled: e2eeReq,
      peerUserId: cleanTarget,
      peerNickname: targetName,
      peerFaceUrl: '',
      callType: callType,
      phase: CallPhase.OUTGOING_RINGING,
      isIncoming: false,
      startedAtMs: Date.now(),
      connectedAtMs: 0,
      endReason: ''
    };
    this.host.patchCallState({ callSession: activeCall });
    this.host.syncMeetingAndCallPlatformState();
    return true;
  }

  private static encodeInviteBase64(bytes: Uint8Array): string {
    return new util.Base64Helper().encodeToStringSync(bytes);
  }

  private static decodeInviteBase64(text: string): Uint8Array | null {
    if (text.length !== 44) {
      return null;
    }
    try {
      const helper: util.Base64Helper = new util.Base64Helper();
      const decoded: Uint8Array = helper.decodeSync(text);
      if (decoded.length !== 32 || helper.encodeToStringSync(decoded) !== text) {
        return null;
      }
      return decoded;
    } catch (_err) {
      return null;
    }
  }

  private async confirmIncomingInviteKey(
    banner: IncomingCallBannerState,
    session: AuthSession,
    authRev: number,
    passphrase: string
  ): Promise<boolean> {
    const keyOfferStr: string = banner.keyOffer ?? '';
    const keyRoomSid: string = banner.keyRoomSid ?? '';
    const meetingId: string = banner.meetingId ?? '';
    const offer: Uint8Array | null = CallVoipCoordinator.decodeInviteBase64(keyOfferStr);
    if (offer === null || keyRoomSid.length === 0 || meetingId.length === 0) {
      return false;
    }
    const keyBytes: Uint8Array = new util.TextEncoder('utf-8').encodeInto(passphrase);
    let exchange: number = 0;
    try {
      exchange = KernelNativeBridge.createInviteKey(0, keyBytes);
    } finally {
      keyBytes.fill(0);
    }
    if (exchange <= 0) {
      return false;
    }
    try {
      const calleeId: string = (banner.calleeUserId !== undefined && banner.calleeUserId.length > 0)
        ? banner.calleeUserId
        : session.userId;
      const fields: Array<string> = [
        banner.callId,
        meetingId,
        keyRoomSid,
        banner.callerUserId,
        calleeId
      ];
      const localMsg: Uint8Array | null = KernelNativeBridge.inviteKeyMessage(exchange);
      const proof: Uint8Array | null = KernelNativeBridge.inviteKeyRespond(exchange, fields, offer, null);
      if (localMsg === null || proof === null) {
        return false;
      }
      const proveRes: HttpApiResult<InviteKeySignal> = await this.httpClient.advanceInviteKey(
        banner.callId,
        'prove',
        CallVoipCoordinator.encodeInviteBase64(localMsg),
        CallVoipCoordinator.encodeInviteBase64(proof)
      );
      if (!proveRes.ok) {
        return false;
      }
      const deadlineMs: number = (banner.expiresAtMs !== undefined && banner.expiresAtMs > 0)
        ? banner.expiresAtMs
        : (Date.now() + 60000);
      while (
        authRev === this.host.getAuthRevision() &&
        Date.now() < deadlineMs &&
        this.host.getIncomingBanner()?.callId === banner.callId
      ) {
        const statusRes: HttpApiResult<InviteKeySignal> = await this.httpClient.advanceInviteKey(
          banner.callId,
          'status'
        );
        if (!statusRes.ok || statusRes.data === null) {
          return false;
        }
        const state: InviteKeySignal = statusRes.data;
        if (state.step === 'confirmed') {
          const confirmation: Uint8Array | null = CallVoipCoordinator.decodeInviteBase64(state.proof);
          if (confirmation === null) {
            return false;
          }
          return (
            authRev === this.host.getAuthRevision() &&
            this.host.getIncomingBanner()?.callId === banner.callId &&
            KernelNativeBridge.inviteKeyVerify(exchange, fields, confirmation)
          );
        }
        if (state.step === 'proved') {
          await new Promise<void>((resolve: () => void) => setTimeout(resolve, 400));
          continue;
        }
        return false;
      }
      return false;
    } finally {
      KernelNativeBridge.destroyInviteKey(exchange);
    }
  }

  public async acceptIncomingCall(callId: string): Promise<void> {
    const banner: IncomingCallBannerState | null = this.host.getIncomingBanner();
    const session: AuthSession | null = this.host.getSession();
    if (session === null) {
      return;
    }
    const acceptAuthRev: number = this.host.getAuthRevision();
    const ownsInvite = (): boolean => {
      const latest = this.host.getIncomingBanner();
      return this.host.getAuthRevision() === acceptAuthRev && this.host.getSession() === session &&
        (latest !== null ? latest.callId === callId : banner === null);
    };
    if (!ownsInvite()) return;
    this.endedDuringLookup = null;
    const needsE2eeInviteConfirmation: boolean =
      banner !== null &&
      banner.callId === callId &&
      (banner.e2eeRequired === true || banner.e2eeEnabled === true) &&
      (banner.isMeetingInvite === true || (banner.keyOffer ?? '').length > 0);
    let confirmedPassphrase: string = '';
    if (needsE2eeInviteConfirmation && banner !== null) {
      const promptLabel: string =
        (banner.meetingTitle !== undefined && banner.meetingTitle.length > 0)
          ? banner.meetingTitle
          : banner.callerName;
      confirmedPassphrase = await this.host.askForRoomKey(promptLabel);
      if (!ownsInvite()) {
        return;
      }
      if (confirmedPassphrase.length === 0) {
        this.host.patchCallState({
          statusBannerText: AppStrings.get('error_encrypted_join')
        });
        return;
      }
    }

    this.incomingUiRevision++;
    await Promise.all([this.ringtonePlayer.stop(), this.callNotification.cancel()]);
    if (!ownsInvite()) return;
    await this.host.leaveActiveChannelVoiceIfNeeded();
    if (!ownsInvite()) return;

    let callGen: number = 0;
    if (this.callCoordinator !== null) {
      try {
        const beginObj: Record<string, Object> = {};
        beginObj['type'] = 'call.begin_accept_incoming';
        beginObj['callID'] = callId;
        const beginSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
          JSON.stringify(beginObj),
          Date.now()
        );
        const beginTrans: Record<string, Object> | null = JsonFieldReader.parseRecord(beginSnap.stateJson);
        if (beginTrans !== null) {
          callGen = JsonFieldReader.num(beginTrans, 'callGeneration', 0);
        }
      } catch (cErr) {
        CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall.begin', cErr as Object);
      }
    }

    if (needsE2eeInviteConfirmation && banner !== null) {
      const keyOk: boolean = await this.confirmIncomingInviteKey(
        banner,
        session,
        acceptAuthRev,
        confirmedPassphrase
      );
      if (!ownsInvite()) return;
      if (!keyOk) {
        if (this.callCoordinator !== null && callGen > 0) {
          try {
            const failObj: Record<string, Object> = {};
            failObj['type'] = 'call.incoming_accepted';
            failObj['ok'] = false;
            failObj['callGeneration'] = callGen;
            failObj['callID'] = callId;
            failObj['errorCode'] = 'invite_key_confirmation_failed';
            const failSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
              JSON.stringify(failObj),
              Date.now()
            );
            if (failSnap.phase !== '0') {
              this.resetCallCoordinatorToIdle();
            }
          } catch (cErr) {
            CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall.keyFailReduce', cErr as Object);
            this.resetCallCoordinatorToIdle();
          }
        } else if (this.host.getCallSession() === null) {
          this.resetCallCoordinatorToIdle();
        }
        if (this.systemVoipUiCallId === callId) {
          this.systemVoipUiCallId = '';
        }
        PushRegistrationStore.reportCallState(
          callId,
          voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall.keyFailReportDisconnected', err);
        });
        const rejectBody: Record<string, Object> = {};
        rejectBody['callID'] = callId;
        rejectBody['reason'] = 'rejected';
        this.httpClient.postJson<boolean>(
          OpenMeetingEndpoints.CALL_REJECT,
          rejectBody,
          (_r: Record<string, Object>) => true
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall.keyFailReject', err);
        });
        this.host.patchCallState({
          incomingBanner: null,
          statusBannerText: AppStrings.get('invite_key_confirmation_failed')
        });
        this.host.syncMeetingAndCallPlatformState();
        return;
      }
    }

    const body: Record<string, Object> = {};
    body['callID'] = callId;
    const res = await this.httpClient.postJson<Record<string, Object>>(
      OpenMeetingEndpoints.CALL_ACCEPT,
      body,
      (rec: Record<string, Object>) => rec
    );
    if (!ownsInvite()) return;
    const sessObj: Record<string, Object> | null = res.data === null ? null : JsonFieldReader.obj(res.data, 'session');
    const parsedCall: CallInviteMessage | null = sessObj === null ? null : OpenMeetingJsonParsers.parseCallInviteMessage(sessObj);
    const unsupported: boolean = res.ok && (parsedCall === null || parsedCall.callType === CallType.UNKNOWN);
    if (!res.ok || res.data === null || sessObj === null || parsedCall === null || unsupported) {
      if (this.callCoordinator !== null && callGen > 0) {
        try {
          const failObj: Record<string, Object> = {};
          failObj['type'] = 'call.incoming_accepted';
          failObj['ok'] = false;
          failObj['callGeneration'] = callGen;
          failObj['callID'] = callId;
          failObj['errorCode'] = res.errMsg.length > 0 ? res.errMsg : 'accept_failed';
          const failSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
            JSON.stringify(failObj),
            Date.now()
          );
          if (failSnap.phase !== '0') {
            this.resetCallCoordinatorToIdle();
          }
        } catch (cErr) {
          CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall.failReduce', cErr as Object);
          this.resetCallCoordinatorToIdle();
        }
      } else if (this.host.getCallSession() === null) {
        this.resetCallCoordinatorToIdle();
      }
      if (this.systemVoipUiCallId === callId) {
        this.systemVoipUiCallId = '';
      }
      PushRegistrationStore.reportCallState(
        callId,
        voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall.reportDisconnected', err);
      });
      this.host.patchCallState({
        incomingBanner: null,
        statusBannerText: unsupported ? AppStrings.get('call_unsupported') : (res.errMsg.trim().length > 0 ? res.errMsg : EntryStrings.callAcceptFailed())
      });
      this.host.syncMeetingAndCallPlatformState();
      return;
    }
    const creds = OpenMeetingJsonParsers.parseLiveKitCredentials(
      res.data,
      JsonFieldReader.str(sessObj, 'meetingID')
    );

    if (this.callCoordinator !== null && callGen > 0) {
      try {
        const accObj: Record<string, Object> = {};
        accObj['type'] = 'call.incoming_accepted';
        accObj['ok'] = true;
        accObj['callGeneration'] = callGen;
        accObj['callID'] = callId;
        accObj['meetingID'] = creds.meetingId;
        accObj['e2eeRequired'] = creds.e2eeRequired;
        const lkRec: Record<string, Object> = {};
        lkRec['url'] = creds.livekitUrl;
        lkRec['token'] = creds.livekitToken;
        lkRec['meetingID'] = creds.meetingId;
        lkRec['e2eeRequired'] = creds.e2eeRequired;
        accObj['liveKit'] = lkRec;
        const accSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
          JSON.stringify(accObj),
          Date.now()
        );
        const accTrans: Record<string, Object> | null = JsonFieldReader.parseRecord(accSnap.stateJson);
        const ignoredStale: boolean =
          accTrans !== null && JsonFieldReader.bool(accTrans, 'ignoredStale', false);
        if (ignoredStale && this.host.getIncomingBanner() === null) {
          this.resetCallCoordinatorToIdle();
          this.host.syncMeetingAndCallPlatformState();
          return;
        }
      } catch (cErr) {
        CohavoraLogger.warn(LOG_TAG, 'acceptIncomingCall.acceptedReduce', cErr as Object);
      }
    }
    this.completeCallHandoff();

    const callType: CallType = parsedCall.callType;
    const peerId: string = banner !== null ? banner.callerUserId : JsonFieldReader.str(sessObj, 'callerUserID');
    const peerName: string = banner !== null ? banner.callerName : JsonFieldReader.str(sessObj, 'callerNickname', peerId);
    const invMode: string = JsonFieldReader.str(sessObj, 'mode').trim().toLowerCase();
    const isMeetingInv: boolean = (banner !== null && banner.isMeetingInvite === true) || invMode === 'meeting_invite';
    const invTitle: string = banner !== null && banner.meetingTitle !== undefined && banner.meetingTitle.length > 0
      ? banner.meetingTitle
      : JsonFieldReader.str(sessObj, 'meetingTitle', JsonFieldReader.str(sessObj, 'title'));

    const connectingSession: CallSession = {
      callId: callId,
      roomName: creds.meetingId,
      livekitUrl: creds.livekitUrl,
      livekitToken: creds.livekitToken,
      e2eeRequired: creds.e2eeRequired,
      e2eeEnabled: creds.e2eeRequired,
      isMeetingInvite: isMeetingInv,
      meetingTitle: invTitle,
      peerUserId: peerId,
      peerNickname: peerName,
      peerFaceUrl: banner !== null ? banner.callerFaceUrl : '',
      callType: callType,
      phase: CallPhase.CONNECTING,
      isIncoming: true,
      startedAtMs: Date.now(),
      connectedAtMs: 0,
      endReason: ''
    };

    this.host.patchCallState({
      incomingBanner: null,
      callSession: connectingSession
    });
    await this.connectCall(connectingSession, session, confirmedPassphrase);
  }

  private async connectCall(
    call: CallSession,
    session: AuthSession,
    confirmedPassphrase: string = ''
  ): Promise<void> {
    const key: string = call.e2eeRequired
      ? (confirmedPassphrase.length > 0 ? confirmedPassphrase : await this.host.askForRoomKey(call.peerNickname))
      : '';
    if (this.host.getCallSession()?.callId !== call.callId || this.host.getSession() !== session) {
      return;
    }
    if (this.host.isInMeeting()) {
      await this.host.leaveOrEndMeeting(false);
    }
    this.activeCallId = call.callId;
    const initialMedia: CallJoinMediaDecision =
      CallVoipCoordinator.resolveInitialMedia(call, this.host.getSettings());
    let joined: boolean = false;
    try {
      joined = await this.meetingEngine.joinMeeting({
        meetingId: call.roomName,
        meetingNumber: call.roomName,
        title: call.peerNickname,
        livekitUrl: call.livekitUrl,
        livekitToken: call.livekitToken,
        localIdentity: session.userId,
        localName: session.nickname || session.userId,
        hostIdentity: call.isIncoming ? call.peerUserId : session.userId,
        initialMicOn: initialMedia.micOn,
        initialCameraOn: initialMedia.camOn,
        e2eeEnabled: call.e2eeRequired,
        e2eePassphrase: key
      });
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'connectCall.joinMeeting', err as Object);
      if (this.host.getCallSession()?.callId === call.callId) {
        this.activeCallId = '';
        await this.hangupCall();
        this.host.patchCallState({
          statusBannerText: AppStrings.get(call.e2eeRequired ? 'error_encrypted_join' : 'error_media_join')
        });
      }
      return;
    }
    if (!joined || this.host.getCallSession()?.callId !== call.callId || this.host.getSession() !== session) {
      if (this.activeCallId === call.callId) {
        this.activeCallId = '';
      }
      return;
    }
    await this.continuousTask.ensureStarted(
      call.peerNickname.length > 0 ? call.peerNickname : call.peerUserId,
      call.callType === CallType.VIDEO ? 'Video Call' : 'Audio Call',
      initialMedia.camOn,
      !initialMedia.micOn
    );
    if (this.host.getCallSession()?.callId !== call.callId || this.host.getSession() !== session) {
      await this.continuousTask.stop();
      return;
    }
    this.networkBoost.activate(initialMedia.camOn, (_pathChanged: boolean) => {
      const s: AuthSession | null = this.host.getSession();
      if (s !== null && s.imToken.length > 0) {
        this.eventStream.reconnectNow();
      }
    });
    this.host.syncMeetingAndCallPlatformState();
  }

  public async declineIncomingCall(callId: string): Promise<void> {
    const incoming = this.host.getIncomingBanner();
    if (incoming !== null && incoming.callId !== callId) return;
    this.endedDuringLookup = null;
    if (this.systemVoipUiCallId === callId) {
      this.systemVoipUiCallId = '';
    }
    PushRegistrationStore.reportCallState(
      callId,
      voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'declineIncomingCall.reportState', err);
    });
    if (this.callCoordinator !== null) {
      try {
        const decEvt: Record<string, Object> = {};
        decEvt['type'] = 'call.reject_incoming';
        decEvt['callID'] = callId;
        const decSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
          JSON.stringify(decEvt),
          Date.now()
        );
        if (decSnap.phase !== '0') {
          this.resetCallCoordinatorToIdle();
        }
      } catch (cErr) {
        CohavoraLogger.warn(LOG_TAG, 'declineIncomingCall.reduce', cErr as Object);
        this.resetCallCoordinatorToIdle();
      }
    }
    this.host.patchCallState({ incomingBanner: null });
    this.host.syncMeetingAndCallPlatformState();
    const body: Record<string, Object> = {};
    body['callID'] = callId;
    body['reason'] = 'declined';
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CALL_REJECT,
      body,
      (_r: Record<string, Object>) => true
    );
  }

  public async hangupCall(): Promise<void> {
    const active: CallSession | null = this.host.getCallSession();
    await this.ringtonePlayer.stop();
    await this.callNotification.cancel();
    const hadActiveCall: boolean = this.activeCallId.length > 0;
    this.activeCallId = '';
    this.lastReportedCallActiveId = '';
    this.lastReportedCallAudioMicOn = null;
    this.lastReportedCallAudioSpeakerOn = null;
    if (hadActiveCall) {
      this.networkBoost.deactivate();
      await this.meetingEngine.leaveMeeting('call_ended');
    }
    if (active !== null && active.callId.length > 0) {
      if (this.systemVoipUiCallId === active.callId) {
        this.systemVoipUiCallId = '';
      }
      PushRegistrationStore.reportCallState(
        active.callId,
        voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'hangupCall.reportState', err);
      });
      if (this.callCoordinator !== null) {
        try {
          const endEvt: Record<string, Object> = {};
          endEvt['type'] = active.phase === CallPhase.OUTGOING_RINGING
            ? 'call.cancel_outgoing'
            : 'call.reset';
          endEvt['callID'] = active.callId;
          const endSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(
            JSON.stringify(endEvt),
            Date.now()
          );
          if (endSnap.phase !== '0') {
            this.resetCallCoordinatorToIdle();
          }
        } catch (cErr) {
          CohavoraLogger.warn(LOG_TAG, 'hangupCall.reduce', cErr as Object);
          this.resetCallCoordinatorToIdle();
        }
      }
      const endpoint: string = active.phase === CallPhase.OUTGOING_RINGING
        ? OpenMeetingEndpoints.CALL_CANCEL
        : OpenMeetingEndpoints.CALL_REJECT;
      const body: Record<string, Object> = {};
      body['callID'] = active.callId;
      body['reason'] = 'hangup';
      this.httpClient.postJson<boolean>(endpoint, body, (_r: Record<string, Object>) => true).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'hangupCall.notifyServer', err);
      });
    } else if (this.host.getIncomingBanner() === null) {
      this.resetCallCoordinatorToIdle();
    }
    this.host.patchCallState({
      callSession: null,
      callRoomHandle: 0
    });
    if (!this.host.isInMeeting()) {
      await this.continuousTask.stop();
    }
    this.host.syncMeetingAndCallPlatformState();
  }

  public toggleCallMic(): void {
    this.meetingEngine.toggleMicrophone(true).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'toggleCallMic', err);
    });
  }

  public toggleCallSpeaker(): void {
    this.meetingEngine.toggleSpeaker();
  }

  public toggleCallCamera(): void {
    this.meetingEngine.toggleCamera(true).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'toggleCallCamera', err);
    });
  }

  public async handlePushWakeSignal(signal: PushWakeSignal): Promise<void> {
    if (isPushWakeSignalExpired(signal)) {
      return;
    }
    const nowMs: number = Date.now();
    const sigKey: string = `${signal.type}|${signal.callId}|${signal.expiresAtMs}`;
    if (sigKey === this.lastPushWakeSignature && nowMs - this.lastPushWakeAtMs < 2500) {
      return;
    }
    this.lastPushWakeSignature = sigKey;
    this.lastPushWakeAtMs = nowMs;

    if (
      signal.type === PUSH_WAKE_TYPE_CALL_CANCELLED ||
      signal.type === PUSH_WAKE_TYPE_CALL_TIMEOUT ||
      signal.type === PUSH_WAKE_TYPE_CALL_ENDED
    ) {
      const targetCallId: string = signal.callId.trim();
      const curBanner: IncomingCallBannerState | null = this.host.getIncomingBanner();
      const curSession: CallSession | null = this.host.getCallSession();
      const clearBanner: boolean =
        curBanner !== null && (targetCallId.length === 0 || curBanner.callId === targetCallId);
      const clearCallSess: boolean =
        curSession !== null &&
        curSession.phase !== CallPhase.CONNECTED &&
        (targetCallId.length === 0 || curSession.callId === targetCallId);
      const endId: string = targetCallId.length > 0
        ? targetCallId
        : (curBanner !== null ? curBanner.callId : (curSession !== null ? curSession.callId : ''));

      if (endId.length > 0) this.endedDuringLookup?.add(endId);
      if (!clearBanner && !clearCallSess && (curBanner !== null || curSession !== null)) return;
      if (endId.length > 0) {
        if (this.systemVoipUiCallId === endId) {
          this.systemVoipUiCallId = '';
        }
        PushRegistrationStore.reportCallState(
          endId,
          voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'pushWake.reportDisconnected', err);
        });
        PushRegistrationStore.clearReportedIncomingCall(endId);
        if (this.callCoordinator !== null) {
          try {
            const wakeEvtType: string = signal.type === PUSH_WAKE_TYPE_CALL_TIMEOUT
              ? 'call.timeout'
              : 'call.cancelled';
            const endEvtJson: string = this.buildCallCoordinatorEventJson(
              wakeEvtType,
              '',
              endId,
              this.isCallBusyLocal()
            );
            const wakeSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(endEvtJson, Date.now());
            if (wakeSnap.phase !== '0') {
              this.resetCallCoordinatorToIdle();
            }
          } catch (cErr) {
            CohavoraLogger.warn(LOG_TAG, 'pushWake.reduce', cErr as Object);
            this.resetCallCoordinatorToIdle();
          }
        }
      }
      if (clearCallSess) {
        const hadActiveCall: boolean = this.activeCallId.length > 0;
        this.activeCallId = '';
        this.lastReportedCallActiveId = '';
        this.lastReportedCallAudioMicOn = null;
        this.lastReportedCallAudioSpeakerOn = null;
        if (hadActiveCall) {
          this.networkBoost.deactivate();
          this.meetingEngine.leaveMeeting('remote_ended').catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'pushWake.leaveMeeting', err);
          });
        }
      }
      if (clearBanner || clearCallSess) {
        const nextIncoming: IncomingCallBannerState | null = clearBanner ? null : this.host.getIncomingBanner();
        const nextCallSession: CallSession | null = clearCallSess ? null : this.host.getCallSession();
        this.host.patchCallState({
          incomingBanner: nextIncoming,
          callSession: nextCallSession
        });
        if (nextIncoming === null && nextCallSession === null) {
          this.resetCallCoordinatorToIdle();
        }
        this.host.syncMeetingAndCallPlatformState();
      }
      return;
    }

    if (signal.type === PUSH_WAKE_TYPE_CALL_INCOMING) {
      if (this.host.getSession() === null) {
        try {
          const prefs: LoginPrefs = this.credentialStore.getLoginPrefs();
          const bioProtected: boolean = this.credentialStore.isBiometricProtected();
          const hasSaved: boolean = !bioProtected && await this.credentialStore.hasSavedSessionAvailable();
          if (prefs.rememberAccount && prefs.autoLogin && hasSaved) {
            await this.host.resumeSavedSession();
          }
        } catch (resErr) {
          CohavoraLogger.warn(LOG_TAG, 'pushWake.resumeSession', resErr as Object);
        }
      }
      this.httpClient.evictIdleConnections();
      const s: AuthSession | null = this.host.getSession();
      if (s !== null && s.imToken.length > 0) {
        this.eventStream.reconnectNow(true);
        await this.checkActiveIncomingCall();
      }
    }
  }

  public handleCallStreamEvent(evt: UserStreamEvent, session: AuthSession): boolean {
    if (evt.kind === UserStreamEventKind.CALL_HANDLED_ELSEWHERE) {
      const handledSessId: string = evt.handledSessionId ?? '';
      const currentSessId: string = session.sessionId ?? '';
      if (handledSessId.length > 0 && currentSessId.length > 0 && handledSessId === currentSessId) {
        return true;
      }
      const curBanner: IncomingCallBannerState | null = this.host.getIncomingBanner();
      const handledCallId: string = evt.handledCallId ?? '';
      if (handledCallId.length > 0) this.endedDuringLookup?.add(handledCallId);
      if (curBanner !== null && (handledCallId.length === 0 || curBanner.callId === handledCallId)) {
        const endCallId: string = handledCallId.length > 0 ? handledCallId : curBanner.callId;
        let coordPhase: string = '0';
        if (this.callCoordinator !== null) {
          try {
            const termJson: string = this.buildCallCoordinatorEventJson(
              'call.cancelled',
              evt.rawPayloadJson.length > 0 ? evt.rawPayloadJson : '{}',
              endCallId,
              this.isCallBusyLocal()
            );
            const termSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(termJson, Date.now());
            coordPhase = termSnap.phase;
          } catch (cErr) {
            CohavoraLogger.warn(LOG_TAG, 'streamEvent.handledElsewhere', cErr as Object);
            this.resetCallCoordinatorToIdle();
          }
        }
        this.ringtonePlayer.stop().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'handledElsewhere.stopRing', err);
        });
        this.callNotification.cancel().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'handledElsewhere.cancelNotif', err);
        });
        if (this.systemVoipUiCallId === endCallId) {
          this.systemVoipUiCallId = '';
        }
        if (endCallId.length > 0) {
          PushRegistrationStore.reportCallState(
            endCallId,
            voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
          ).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'handledElsewhere.reportState', err);
          });
        }
        this.host.patchCallState({ incomingBanner: null });
        if (this.host.getCallSession() === null && coordPhase !== '0') {
          this.resetCallCoordinatorToIdle();
        }
        this.host.syncMeetingAndCallPlatformState();
      }
      return true;
    }

    if (evt.kind === UserStreamEventKind.CALL_INCOMING && evt.callInvite !== null) {
      this.presentIncomingCallInvite(evt.callInvite, evt.rawPayloadJson);
      return true;
    }

    if (evt.kind === UserStreamEventKind.CALL_ACCEPTED && evt.callInvite !== null) {
      if (evt.callInvite.callType === CallType.UNKNOWN) {
        const current: CallSession | null = this.host.getCallSession();
        const acceptedId: string = evt.callInvite.callId;
        const matchesOutgoing: boolean =
          current !== null &&
          !current.isIncoming &&
          current.phase === CallPhase.OUTGOING_RINGING &&
          (acceptedId.length === 0 || current.callId === acceptedId);
        if (matchesOutgoing && current !== null) {
          this.ringtonePlayer.stop().catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'callAcceptedUnsupported.stopRing', err);
          });
          this.callNotification.cancel().catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'callAcceptedUnsupported.cancelNotif', err);
          });
          if (this.systemVoipUiCallId === current.callId) {
            this.systemVoipUiCallId = '';
          }
          if (current.callId.length > 0) {
            PushRegistrationStore.reportCallState(
              current.callId,
              voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
            ).catch((err: Object) => {
              CohavoraLogger.warn(LOG_TAG, 'callAcceptedUnsupported.reportState', err);
            });
          }
          this.activeCallId = '';
          this.lastReportedCallActiveId = '';
          this.lastReportedCallAudioMicOn = null;
          this.lastReportedCallAudioSpeakerOn = null;
          this.resetCallCoordinatorToIdle();
          this.host.patchCallState({
            callSession: null,
            callRoomHandle: 0,
            statusBannerText: AppStrings.get('call_unsupported')
          });
          if (!this.host.isInMeeting()) {
            this.continuousTask.stop().catch((err: Object) => {
              CohavoraLogger.warn(LOG_TAG, 'callAcceptedUnsupported.stopTask', err);
            });
          }
          this.host.syncMeetingAndCallPlatformState();
        } else {
          this.host.patchCallState({ statusBannerText: AppStrings.get('call_unsupported') });
        }
        return true;
      }
      if (this.callCoordinator !== null) {
        try {
          const accJson: string = this.buildCallCoordinatorEventJson(
            'call.accepted',
            evt.rawPayloadJson,
            evt.callInvite.callId,
            this.isCallBusyLocal()
          );
          this.callCoordinator.reduceJson(accJson, Date.now());
        } catch (cErr) {
          CohavoraLogger.warn(LOG_TAG, 'streamEvent.callAccepted', cErr as Object);
        }
      }
      const current: CallSession | null = this.host.getCallSession();
      if (current?.phase === CallPhase.OUTGOING_RINGING && current.callId === evt.callInvite.callId) {
        const connecting: CallSession = {
          callId: current.callId,
          roomName: evt.callInvite.roomName.length > 0 ? evt.callInvite.roomName : current.roomName,
          livekitUrl: evt.callInvite.livekitUrl.length > 0 ? evt.callInvite.livekitUrl : current.livekitUrl,
          livekitToken: evt.callInvite.livekitToken.length > 0 ? evt.callInvite.livekitToken : current.livekitToken,
          e2eeRequired: current.e2eeRequired || evt.callInvite.e2eeRequired,
          peerUserId: current.peerUserId,
          peerNickname: current.peerNickname,
          peerFaceUrl: current.peerFaceUrl,
          callType: current.callType,
          phase: CallPhase.CONNECTING,
          isIncoming: false,
          startedAtMs: current.startedAtMs,
          connectedAtMs: 0,
          endReason: ''
        };
        this.completeCallHandoff();
        this.host.patchCallState({ callSession: connecting });
        if (connecting.livekitUrl.length > 0 && connecting.livekitToken.length > 0) {
          this.connectCall(connecting, session).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'streamEvent.connectCall', err);
          });
        }
        this.host.syncMeetingAndCallPlatformState();
      }
      return true;
    }

    if (
      evt.kind === UserStreamEventKind.CALL_CANCELLED ||
      evt.kind === UserStreamEventKind.CALL_REJECTED ||
      evt.kind === UserStreamEventKind.CALL_TIMEOUT
    ) {
      const eventTypeStr: string = evt.kind === UserStreamEventKind.CALL_CANCELLED
        ? 'call.cancelled'
        : (evt.kind === UserStreamEventKind.CALL_TIMEOUT ? 'call.timeout' : 'call.rejected');
      const invId: string = evt.callInvite !== null ? evt.callInvite.callId : '';
      const curBanner: IncomingCallBannerState | null = this.host.getIncomingBanner();
      const curSession: CallSession | null = this.host.getCallSession();
      const clearIncoming: boolean =
        curBanner !== null &&
        (invId.length === 0 || curBanner.callId === invId);
      const clearSession: boolean =
        curSession !== null &&
        (invId.length === 0 || curSession.callId === invId);
      const endCallId: string = invId.length > 0
        ? invId
        : (curSession !== null
            ? curSession.callId
            : (curBanner !== null ? curBanner.callId : ''));
      const wasOutgoing: boolean =
        clearSession && curSession !== null && !curSession.isIncoming;
      if (endCallId.length > 0) this.endedDuringLookup?.add(endCallId);
      if (!clearIncoming && !clearSession && (curBanner !== null || curSession !== null)) return true;

      let coordPhase: string = '0';
      if (this.callCoordinator !== null) {
        try {
          const termJson: string = this.buildCallCoordinatorEventJson(
            eventTypeStr,
            evt.rawPayloadJson,
            endCallId,
            this.isCallBusyLocal()
          );
          const termSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(termJson, Date.now());
          coordPhase = termSnap.phase;
        } catch (cErr) {
          CohavoraLogger.warn(LOG_TAG, 'streamEvent.callEnded', cErr as Object);
          this.resetCallCoordinatorToIdle();
        }
      }

      if (clearIncoming || clearSession) {
        if (endCallId.length > 0) {
          if (this.systemVoipUiCallId === endCallId) {
            this.systemVoipUiCallId = '';
          }
          PushRegistrationStore.reportCallState(
            endCallId,
            voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
          ).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'callEnded.reportState', err);
          });
        }
        if (clearSession) {
          const hadActiveCall: boolean = this.activeCallId.length > 0;
          this.activeCallId = '';
          this.lastReportedCallActiveId = '';
          this.lastReportedCallAudioMicOn = null;
          this.lastReportedCallAudioSpeakerOn = null;
          if (hadActiveCall) {
            this.networkBoost.deactivate();
            this.meetingEngine.leaveMeeting('remote_ended').catch((err: Object) => {
              CohavoraLogger.warn(LOG_TAG, 'callEnded.leaveMeeting', err);
            });
          }
          if (!this.host.isInMeeting()) {
            this.continuousTask.stop().catch((err: Object) => {
              CohavoraLogger.warn(LOG_TAG, 'callEnded.stopTask', err);
            });
          }
        }
        let reasonStr: string = evt.reason.trim();
        if (reasonStr.length === 0 && evt.callInvite !== null) {
          reasonStr = evt.callInvite.endReason.trim();
        }
        if (reasonStr.length === 0 && evt.rawPayloadJson.length > 0) {
          const rawRec: Record<string, Object> | null = JsonFieldReader.parseRecord(evt.rawPayloadJson);
          if (rawRec !== null) {
            const rawSess: Record<string, Object> | null = JsonFieldReader.obj(rawRec, 'session');
            reasonStr = JsonFieldReader.str(
              rawRec,
              'reason',
              JsonFieldReader.str(
                rawRec,
                'state',
                rawSess !== null ? JsonFieldReader.str(rawSess, 'state') : ''
              )
            );
          }
        }
        const notice: string = this.resolveCallEndNotice(evt.kind, reasonStr, wasOutgoing);
        const nextIncoming: IncomingCallBannerState | null = clearIncoming ? null : curBanner;
        const nextCallSession: CallSession | null = clearSession ? null : curSession;
        this.host.patchCallState({
          incomingBanner: nextIncoming,
          callSession: nextCallSession,
          callRoomHandle: clearSession ? 0 : this.host.getCallRoomHandle(),
          statusBannerText: notice.length > 0 ? notice : undefined
        });
        if (nextIncoming === null && nextCallSession === null && coordPhase !== '0') {
          this.resetCallCoordinatorToIdle();
        }
        this.host.syncMeetingAndCallPlatformState();
      }
      return true;
    }

    return false;
  }

  public presentIncomingCallInvite(inv: CallInviteMessage, rawJson: string = ''): void {
    if (inv.callType === CallType.UNKNOWN) {
      this.host.patchCallState({ statusBannerText: AppStrings.get('call_unsupported') });
      return;
    }
    const curCallSession: CallSession | null = this.host.getCallSession();
    if (curCallSession !== null && curCallSession.callId === inv.callId) {
      return;
    }

    let rawIsMeetingInvite: boolean = inv.isMeetingInvite === true;
    let rawMeetingTitle: string = inv.meetingTitle !== undefined ? inv.meetingTitle : '';
    let rawE2eeReq: boolean = inv.e2eeRequired;
    let rawMeetingId: string = inv.roomName;
    let rawCalleeUserId: string = inv.calleeUserId;
    let rawKeyOffer: string = inv.keyOffer ?? '';
    let rawKeyRoomSid: string = inv.keyRoomSid ?? '';
    let rawExpiresAtMs: number = inv.expiresAtMs ?? 0;
    const localBusy: boolean = this.isCallBusyLocal();

    let coordJson: string = '';
    const parsedRaw: Record<string, Object> | null = rawJson.length > 0 ? JsonFieldReader.parseRecord(rawJson) : null;
    if (parsedRaw !== null) {
      const sessObj: Record<string, Object> = JsonFieldReader.obj(parsedRaw, 'session') ?? parsedRaw;
      const mode: string = JsonFieldReader.str(sessObj, 'mode', JsonFieldReader.str(parsedRaw, 'mode')).trim().toLowerCase();
      if (mode === 'meeting_invite' || JsonFieldReader.bool(sessObj, 'isMeetingInvite', false)) {
        rawIsMeetingInvite = true;
      }
      if (rawMeetingTitle.length === 0) {
        rawMeetingTitle = JsonFieldReader.str(
          sessObj,
          'meetingTitle',
          JsonFieldReader.str(parsedRaw, 'meetingTitle', JsonFieldReader.str(sessObj, 'title'))
        );
      }
      if (rawMeetingId.length === 0) {
        rawMeetingId = JsonFieldReader.str(
          sessObj,
          'meetingID',
          JsonFieldReader.str(sessObj, 'roomName', JsonFieldReader.str(parsedRaw, 'meetingID'))
        );
      }
      if (rawCalleeUserId.length === 0) {
        rawCalleeUserId = JsonFieldReader.str(sessObj, 'calleeUserID', JsonFieldReader.str(parsedRaw, 'calleeUserID'));
      }
      if (rawKeyOffer.length === 0) {
        rawKeyOffer = JsonFieldReader.str(sessObj, 'keyOffer', JsonFieldReader.str(parsedRaw, 'keyOffer'));
      }
      if (rawKeyRoomSid.length === 0) {
        rawKeyRoomSid = JsonFieldReader.str(
          sessObj,
          'keyRoomSID',
          JsonFieldReader.str(
            sessObj,
            'keyRoomSid',
            JsonFieldReader.str(parsedRaw, 'keyRoomSID', JsonFieldReader.str(parsedRaw, 'keyRoomSid'))
          )
        );
      }
      if (rawExpiresAtMs <= 0) {
        rawExpiresAtMs = JsonFieldReader.num(sessObj, 'expiresAtMs', JsonFieldReader.num(parsedRaw, 'expiresAtMs', 0));
      }
      if (!rawE2eeReq && JsonFieldReader.bool(sessObj, 'e2eeRequired', false)) {
        rawE2eeReq = true;
      }
      parsedRaw['type'] = 'call.incoming';
      parsedRaw['localInMeeting'] = localBusy;
      coordJson = JSON.stringify(parsedRaw);
    } else if (inv.callId.length > 0) {
      const fallbackEvt: Record<string, Object> = {};
      fallbackEvt['type'] = 'call.incoming';
      fallbackEvt['callID'] = inv.callId;
      fallbackEvt['callerUserID'] = inv.callerUserId;
      fallbackEvt['callerNickname'] = inv.callerNickname;
      fallbackEvt['mediaType'] = inv.callType === CallType.AUDIO ? 'audio' : 'video';
      fallbackEvt['mode'] = rawIsMeetingInvite ? 'meeting_invite' : 'direct';
      fallbackEvt['meetingTitle'] = rawMeetingTitle;
      fallbackEvt['e2eeRequired'] = rawE2eeReq;
      fallbackEvt['localInMeeting'] = localBusy;
      coordJson = JSON.stringify(fallbackEvt);
    }

    if (this.callCoordinator !== null && coordJson.length > 0) {
      try {
        const coordSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(coordJson, Date.now());
        const transStr: string = coordSnap.stateJson;
        const trans: Record<string, Object> | null = JsonFieldReader.parseRecord(transStr);
        if (trans !== null) {
          const rejectCallId: string = JsonFieldReader.str(trans, 'sendRejectCallId').trim();
          if (rejectCallId.length > 0) {
            const rejectReason: string = JsonFieldReader.str(trans, 'sendRejectReason', 'busy');
            const rejBody: Record<string, Object> = {};
            rejBody['callID'] = rejectCallId;
            rejBody['reason'] = rejectReason;
            this.httpClient.postJson<boolean>(
              OpenMeetingEndpoints.CALL_REJECT,
              rejBody,
              (_r: Record<string, Object>) => true
            ).catch((err: Object) => {
              CohavoraLogger.warn(LOG_TAG, 'presentIncoming.autoReject', err);
            });
            return;
          }
        }
      } catch (cErr) {
        CohavoraLogger.warn(LOG_TAG, 'presentIncoming.reduce', cErr as Object);
      }
    }

    const prev: IncomingCallBannerState | null = this.host.getIncomingBanner();
    const isSamePrev: boolean = prev !== null && prev.callId === inv.callId;
    const incomingHasRealCallerId: boolean = inv.callerUserId.trim().length > 0 && inv.callerUserId !== 'caller';
    const incomingHasRealName: boolean = inv.callerNickname.trim().length > 0 && inv.callerNickname !== 'Incoming Call';

    const resolvedCallerId: string = incomingHasRealCallerId
      ? inv.callerUserId.trim()
      : (isSamePrev && prev !== null && prev.callerUserId.length > 0 ? prev.callerUserId : inv.callerUserId);
    const resolvedCallerName: string = incomingHasRealName
      ? inv.callerNickname.trim()
      : (isSamePrev && prev !== null && prev.callerName.length > 0 && prev.callerName !== 'Incoming Call'
          ? prev.callerName
          : (resolvedCallerId.length > 0 ? resolvedCallerId : 'Incoming Call'));
    const resolvedFaceUrl: string = inv.callerFaceUrl.length > 0
      ? inv.callerFaceUrl
      : (isSamePrev && prev !== null ? prev.callerFaceUrl : '');
    const resolvedMeetingInvite: boolean =
      rawIsMeetingInvite || (isSamePrev && prev !== null && prev.isMeetingInvite === true);
    const resolvedMeetingTitle: string = rawMeetingTitle.length > 0
      ? rawMeetingTitle
      : (isSamePrev && prev !== null && prev.meetingTitle !== undefined ? prev.meetingTitle : '');
    const resolvedE2ee: boolean =
      rawE2eeReq || (isSamePrev && prev !== null && (prev.e2eeEnabled === true || prev.e2eeRequired === true));
    const resolvedMeetingId: string = rawMeetingId.length > 0
      ? rawMeetingId
      : (isSamePrev && prev !== null && prev.meetingId !== undefined ? prev.meetingId : '');
    const resolvedCalleeUserId: string = rawCalleeUserId.length > 0
      ? rawCalleeUserId
      : (isSamePrev && prev !== null && prev.calleeUserId !== undefined ? prev.calleeUserId : '');
    const resolvedKeyOffer: string = rawKeyOffer.length > 0
      ? rawKeyOffer
      : (isSamePrev && prev !== null && prev.keyOffer !== undefined ? prev.keyOffer : '');
    const resolvedKeyRoomSid: string = rawKeyRoomSid.length > 0
      ? rawKeyRoomSid
      : (isSamePrev && prev !== null && prev.keyRoomSid !== undefined ? prev.keyRoomSid : '');
    const resolvedExpiresAtMs: number = rawExpiresAtMs > 0
      ? rawExpiresAtMs
      : (isSamePrev && prev !== null && prev.expiresAtMs !== undefined ? prev.expiresAtMs : 0);

    if (
      isSamePrev &&
      prev !== null &&
      prev.callerUserId === resolvedCallerId &&
      prev.callerName === resolvedCallerName &&
      prev.callerFaceUrl === resolvedFaceUrl &&
      prev.callType === inv.callType &&
      prev.isMeetingInvite === resolvedMeetingInvite &&
      (prev.meetingTitle ?? '') === resolvedMeetingTitle &&
      (prev.e2eeRequired ?? false) === resolvedE2ee &&
      (prev.meetingId ?? '') === resolvedMeetingId &&
      (prev.calleeUserId ?? '') === resolvedCalleeUserId &&
      (prev.keyOffer ?? '') === resolvedKeyOffer &&
      (prev.keyRoomSid ?? '') === resolvedKeyRoomSid &&
      (prev.expiresAtMs ?? 0) === resolvedExpiresAtMs
    ) {
      return;
    }

    const banner: IncomingCallBannerState = {
      visible: true,
      callId: inv.callId,
      callerUserId: resolvedCallerId,
      callerName: resolvedCallerName,
      callerFaceUrl: resolvedFaceUrl,
      callType: inv.callType,
      receivedAtMs: isSamePrev && prev !== null ? prev.receivedAtMs : Date.now(),
      isMeetingInvite: resolvedMeetingInvite,
      meetingTitle: resolvedMeetingTitle,
      e2eeEnabled: resolvedE2ee,
      e2eeRequired: resolvedE2ee,
      meetingId: resolvedMeetingId,
      calleeUserId: resolvedCalleeUserId,
      keyOffer: resolvedKeyOffer,
      keyRoomSid: resolvedKeyRoomSid,
      expiresAtMs: resolvedExpiresAtMs
    };
    this.endedDuringLookup = null;
    this.host.patchCallState({ incomingBanner: banner });
    this.host.syncMeetingAndCallPlatformState();
  }

  public async checkActiveIncomingCall(): Promise<void> {
    const session: AuthSession | null = this.host.getSession();
    if (session === null || session.imToken.length === 0) {
      return;
    }
    const rev: number = this.host.getAuthRevision();
    const banner = this.host.getIncomingBanner();
    const active = this.host.getCallSession();
    const ended = new Set<string>();
    this.endedDuringLookup = ended;
    const body: Record<string, Object> = {};
    let res: HttpApiResult<ActiveIncomingCall>;
    try {
      res = await this.httpClient.postJson<ActiveIncomingCall>(
        OpenMeetingEndpoints.CALL_ACTIVE,
        body,
        (rec: Record<string, Object>): ActiveIncomingCall | null => {
          // /call/active omits session when idle. A null parser result means malformed HTTP data.
          if (Object.keys(rec).length === 0 || rec['session'] === null) return { invite: null };
          const invite = OpenMeetingJsonParsers.parseActiveCallSession(rec);
          return invite === null ? null : { invite: invite };
        }
      );
      if (this.endedDuringLookup !== ended) return;
    } finally {
      if (this.endedDuringLookup === ended) this.endedDuringLookup = null;
    }
    if (rev !== this.host.getAuthRevision() || !res.ok || res.data === null) return;
    const latest = this.host.getIncomingBanner();
    const sessionNow = this.host.getCallSession();
    const retiredBanner = banner !== null && ended.has(banner.callId) && latest === null &&
      active === null && sessionNow === null;
    if (!retiredBanner && (banner !== latest || active !== sessionNow)) return;
    if (res.data.invite === null) {
      const cur: IncomingCallBannerState | null = this.host.getIncomingBanner();
      const curCallSess: CallSession | null = this.host.getCallSession();
      if (
        cur !== null &&
        cur.callerUserId !== 'debug_caller' &&
        !cur.callId.startsWith('debug') &&
        (curCallSess === null || curCallSess.callId !== cur.callId)
      ) {
        if (this.systemVoipUiCallId === cur.callId) {
          this.systemVoipUiCallId = '';
        }
        PushRegistrationStore.reportCallState(
          cur.callId,
          voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'checkActiveCall.reportState', err);
        });
        PushRegistrationStore.clearReportedIncomingCall(cur.callId);
        if (curCallSess === null) {
          this.resetCallCoordinatorToIdle();
        }
        this.host.patchCallState({ incomingBanner: null });
        this.host.syncMeetingAndCallPlatformState();
      }
      return;
    }
    if (!ended.has(res.data.invite.callId)) this.presentIncomingCallInvite(res.data.invite);
  }

  public async syncIncomingCallUiAsync(
    incoming: IncomingCallBannerState | null,
    outgoingRinging: boolean,
    suppressedByShare: boolean
  ): Promise<void> {
    if (incoming !== this.host.getIncomingBanner()) return;
    const revision = ++this.incomingUiRevision;
    const current = (): boolean => revision === this.incomingUiRevision && incoming === this.host.getIncomingBanner();
    if (suppressedByShare) {
      await Promise.all([this.ringtonePlayer.stop(), this.callNotification.cancel()]);
      return;
    }

    if (incoming !== null && incoming.visible && incoming.callId.length > 0) {
      const targetCallId: string = incoming.callId;
      if (!this.host.getAppInForeground()) {
        const reportedBySystem: boolean = await PushRegistrationStore.reportSystemIncomingCall(
          targetCallId,
          incoming.callerName,
          incoming.callType === CallType.VIDEO
        );
        const latest: IncomingCallBannerState | null = this.host.getIncomingBanner();
        if (!current() || latest === null || !latest.visible || latest.callId !== targetCallId) {
          if (reportedBySystem && latest?.callId !== targetCallId && this.host.getCallSession()?.callId !== targetCallId) {
            await PushRegistrationStore.reportCallState(targetCallId, voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED);
          }
          return;
        }
        if (reportedBySystem) {
          this.systemVoipUiCallId = targetCallId;
          await Promise.all([this.ringtonePlayer.stop(), this.callNotification.cancel()]);
          return;
        }
        this.systemVoipUiCallId = '';
        await this.callNotification.syncNotification(latest, this.host.getAppInForeground(), suppressedByShare);
        if (current()) await this.ringtonePlayer.start();
        return;
      }

      await this.callNotification.cancel();
      if (!current()) return;
      if (this.systemVoipUiCallId === targetCallId) {
        await this.ringtonePlayer.stop();
      } else {
        await this.ringtonePlayer.start();
      }
      return;
    }

    this.systemVoipUiCallId = '';
    PushRegistrationStore.clearReportedIncomingCall('');
    await Promise.all([outgoingRinging ? this.ringtonePlayer.start() : this.ringtonePlayer.stop(),
      this.callNotification.cancel()]);
  }
}
