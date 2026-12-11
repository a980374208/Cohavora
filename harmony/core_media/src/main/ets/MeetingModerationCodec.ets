// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge } from 'core_kernel';
import { JsonFieldReader } from 'core_network';

export const TOPIC_MODERATION: string = 'cohavora.moderation';
export const TOPIC_CONTROL: string = 'cohavora.control';

const MAX_CONTROL_TARGETS: number = 200;

export enum ModerationCommandType {
  MUTE_ALL = 'mute_all',
  UNMUTE_ALL = 'unmute_all',
  MUTE_PARTICIPANT = 'mute_participant',
  REMOVE_PARTICIPANT = 'remove_participant',
  END_MEETING_FOR_ALL = 'end_meeting_for_all',
  RAISE_HAND = 'raise_hand',
  LOWER_HAND = 'lower_hand',
  SPOTLIGHT = 'spotlight'
}

export interface ModerationPacket {
  command: ModerationCommandType;
  senderIdentity: string;
  targetIdentity: string;
  valueBool: boolean;
  timestampMs: number;
}

export interface StreamOperateEvent {
  operatorUserId: string;
  hasCameraOnEntry: boolean;
  cameraOnEntry: boolean;
  hasMicrophoneOnEntry: boolean;
  microphoneOnEntry: boolean;
}

export class MeetingModerationCodec {
  public static encode(packet: ModerationPacket): string {
    return BusinessNativeBridge.moderationEncodeJson(
      MeetingModerationCodec.commandToInt(packet.command),
      packet.senderIdentity,
      packet.targetIdentity,
      packet.valueBool,
      packet.timestampMs
    );
  }

  public static decode(rawText: string): ModerationPacket | null {
    const normJson: string = BusinessNativeBridge.moderationDecodeJson(rawText, Date.now());
    if (normJson.length === 0) {
      return null;
    }
    const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(normJson);
    if (rec === null) {
      return null;
    }
    const cmd: ModerationCommandType | null = MeetingModerationCodec.intToCommand(
      JsonFieldReader.num(rec, 'command', -1)
    );
    if (cmd === null) {
      return null;
    }
    return {
      command: cmd,
      senderIdentity: JsonFieldReader.str(rec, 'senderIdentity'),
      targetIdentity: JsonFieldReader.str(rec, 'targetIdentity'),
      valueBool: JsonFieldReader.bool(rec, 'valueBool', true),
      timestampMs: JsonFieldReader.num(rec, 'timestampMs', Date.now())
    };
  }

  public static encodeStreamOperateCamera(
    operatorUserId: string,
    targetUserIds: Array<string>,
    cameraOnEntry: boolean
  ): ArrayBuffer {
    return MeetingModerationCodec.encodeStreamOperate(
      operatorUserId,
      targetUserIds,
      true,
      cameraOnEntry,
      false,
      false
    );
  }

  public static encodeStreamOperateMicrophone(
    operatorUserId: string,
    targetUserIds: Array<string>,
    microphoneOnEntry: boolean
  ): ArrayBuffer {
    return MeetingModerationCodec.encodeStreamOperate(
      operatorUserId,
      targetUserIds,
      false,
      false,
      true,
      microphoneOnEntry
    );
  }

  public static encodeStreamOperate(
    operatorUserId: string,
    targetUserIds: Array<string>,
    hasCamera: boolean,
    cameraOnEntry: boolean,
    hasMicrophone: boolean,
    microphoneOnEntry: boolean
  ): ArrayBuffer {
    if (!hasCamera && !hasMicrophone) {
      return new ArrayBuffer(0);
    }
    const targets: Array<string> = [];
    for (let i: number = 0; i < targetUserIds.length && targets.length < MAX_CONTROL_TARGETS; i++) {
      const uid: string = targetUserIds[i].trim();
      if (uid.length > 0) {
        targets.push(uid);
      }
    }
    if (targets.length === 0) {
      return new ArrayBuffer(0);
    }
    return BusinessNativeBridge.moderationEncodeStreamOperate(
      operatorUserId,
      targets,
      hasCamera,
      cameraOnEntry,
      hasMicrophone,
      microphoneOnEntry
    );
  }

  public static decodeStreamOperate(
    payload: ArrayBuffer | Uint8Array,
    localIdentity: string
  ): StreamOperateEvent | null {
    const cleanId: string = localIdentity.trim();
    if (cleanId.length === 0) {
      return null;
    }
    const json: string = BusinessNativeBridge.moderationDecodeStreamOperateLocal(payload, cleanId);
    if (json.length === 0) {
      return null;
    }
    const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(json);
    if (rec === null) {
      return null;
    }
    return {
      operatorUserId: JsonFieldReader.str(rec, 'operatorUserId'),
      hasCameraOnEntry: JsonFieldReader.bool(rec, 'hasCameraOnEntry', false),
      cameraOnEntry: JsonFieldReader.bool(rec, 'cameraOnEntry', false),
      hasMicrophoneOnEntry: JsonFieldReader.bool(rec, 'hasMicrophoneOnEntry', false),
      microphoneOnEntry: JsonFieldReader.bool(rec, 'microphoneOnEntry', false)
    };
  }

  public static encodeHandControl(raised: boolean): string {
    return BusinessNativeBridge.moderationEncodeHandJson(raised);
  }

  public static decodeHandControl(rawText: string): boolean | null {
    const res: number = BusinessNativeBridge.moderationDecodeHandJson(rawText);
    if (res === 1) {
      return true;
    }
    if (res === 0) {
      return false;
    }
    return null;
  }

  private static commandToInt(cmd: ModerationCommandType): number {
    switch (cmd) {
      case ModerationCommandType.MUTE_ALL:
        return 0;
      case ModerationCommandType.UNMUTE_ALL:
        return 1;
      case ModerationCommandType.MUTE_PARTICIPANT:
        return 2;
      case ModerationCommandType.REMOVE_PARTICIPANT:
        return 3;
      case ModerationCommandType.END_MEETING_FOR_ALL:
        return 4;
      case ModerationCommandType.RAISE_HAND:
        return 5;
      case ModerationCommandType.LOWER_HAND:
        return 6;
      case ModerationCommandType.SPOTLIGHT:
        return 7;
    }
  }

  private static intToCommand(code: number): ModerationCommandType | null {
    switch (code) {
      case 0:
        return ModerationCommandType.MUTE_ALL;
      case 1:
        return ModerationCommandType.UNMUTE_ALL;
      case 2:
        return ModerationCommandType.MUTE_PARTICIPANT;
      case 3:
        return ModerationCommandType.REMOVE_PARTICIPANT;
      case 4:
        return ModerationCommandType.END_MEETING_FOR_ALL;
      case 5:
        return ModerationCommandType.RAISE_HAND;
      case 6:
        return ModerationCommandType.LOWER_HAND;
      case 7:
        return ModerationCommandType.SPOTLIGHT;
      default:
        return null;
    }
  }
}
