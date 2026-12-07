// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { util } from '@kit.ArkTS';
import { BusinessNativeBridge, KernelNativeBridge } from 'core_kernel';
import {
  AnnotationDrawAction,
  AnnotationPoint,
  AnnotationStroke,
  AnnotationTool
} from 'core_model';
import {
  AnnotationPacketCodec,
  DecodedAnnotationPacket,
  DecodedAnnotationV2Packet
} from './AnnotationPacketCodec';

export const TOPIC_ANNOTATION: string = 'cohavora.annotation';
export const TOPIC_ANNOTATION_V1: string = 'cohavora.annotation.v1';
export const TOPIC_ANNOTATION_V2: string = 'cohavora.annotation.v2';

export type AnnotationSyncListener = (strokes: Array<AnnotationStroke>) => void;

export class AnnotationSyncBus {
  private strokes: Array<AnnotationStroke> = [];
  private listeners: Array<AnnotationSyncListener> = [];
  private revisionCounter: number = 0;
  private lastProjectedRevision: number = 0;
  private activeShareOwner: string = '';
  private activeShareTrackSid: string = '';
  private latestLaserPoint: AnnotationPoint | null = null;
  private lastLaserPublishMs: number = 0;
  private readonly encoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private readonly decoder: util.TextDecoder = util.TextDecoder.create('utf-8');

  public setActiveShareScope(ownerIdentity: string, trackSid: string): void {
    if (this.activeShareOwner !== ownerIdentity || this.activeShareTrackSid !== trackSid) {
      this.activeShareOwner = ownerIdentity;
      this.activeShareTrackSid = trackSid;
      this.lastProjectedRevision = 0;
      this.latestLaserPoint = null;
    }
  }

  public getLaserPoint(): AnnotationPoint | null {
    return this.latestLaserPoint;
  }

  public addListener(listener: AnnotationSyncListener): void {
    if (this.listeners.indexOf(listener) < 0) {
      this.listeners.push(listener);
    }
  }

  public removeListener(listener: AnnotationSyncListener): void {
    const idx: number = this.listeners.indexOf(listener);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  public getStrokes(): Array<AnnotationStroke> {
    return this.strokes.slice();
  }

  public publishStroke(
    roomHandle: number,
    stroke: AnnotationStroke,
    shapeTool: string = 'pen',
    text: string = '',
    inVideo: boolean = true
  ): void {
    this.applyLocal(AnnotationDrawAction.ADD_STROKE, stroke);
    if (roomHandle <= 0) {
      return;
    }
    this.revisionCounter++;
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'add',
      stroke,
      this.activeShareOwner,
      stroke.targetStreamId.length > 0 ? stroke.targetStreamId : this.activeShareTrackSid,
      this.revisionCounter,
      inVideo,
      shapeTool,
      text,
      null
    );
    KernelNativeBridge.roomPublishDataPacket(
      roomHandle,
      TOPIC_ANNOTATION_V2,
      this.stringToBuffer(wireJson),
      true,
      []
    );
  }

  public publishLaser(
    roomHandle: number,
    authorId: string,
    point: AnnotationPoint,
    targetStreamId: string,
    inVideo: boolean = true
  ): void {
    const nowMs: number = Date.now();
    if (nowMs - this.lastLaserPublishMs < 50) {
      return;
    }
    this.lastLaserPublishMs = nowMs;
    this.latestLaserPoint = { x: point.x, y: point.y };
    this.notify();
    if (roomHandle <= 0) {
      return;
    }
    this.revisionCounter++;
    const dummyStroke: AnnotationStroke = {
      strokeId: '',
      authorId: authorId,
      tool: AnnotationTool.LASER,
      colorArgb: 0xFFEF4444,
      widthNormalized: 0.005,
      points: [point],
      targetStreamId: targetStreamId
    };
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'laser',
      dummyStroke,
      this.activeShareOwner,
      targetStreamId.length > 0 ? targetStreamId : this.activeShareTrackSid,
      this.revisionCounter,
      inVideo,
      'laser',
      '',
      point
    );
    KernelNativeBridge.roomPublishDataPacket(
      roomHandle,
      TOPIC_ANNOTATION_V2,
      this.stringToBuffer(wireJson),
      false,
      []
    );
  }

  public undoByAuthor(roomHandle: number, authorId: string, targetStreamId: string): void {
    const emptyStroke: AnnotationStroke = {
      strokeId: '',
      authorId: authorId,
      tool: AnnotationTool.PEN,
      colorArgb: 0,
      widthNormalized: 0.005,
      points: [],
      targetStreamId: targetStreamId
    };
    this.applyLocal(AnnotationDrawAction.UNDO, emptyStroke);
    if (roomHandle <= 0) {
      return;
    }
    this.revisionCounter++;
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'undo',
      emptyStroke,
      this.activeShareOwner,
      targetStreamId.length > 0 ? targetStreamId : this.activeShareTrackSid,
      this.revisionCounter,
      true
    );
    KernelNativeBridge.roomPublishDataPacket(
      roomHandle,
      TOPIC_ANNOTATION_V2,
      this.stringToBuffer(wireJson),
      true,
      []
    );
  }

  public clearAll(roomHandle: number, authorId: string, targetStreamId: string): void {
    const emptyStroke: AnnotationStroke = {
      strokeId: '',
      authorId: authorId,
      tool: AnnotationTool.PEN,
      colorArgb: 0,
      widthNormalized: 0.005,
      points: [],
      targetStreamId: targetStreamId
    };
    this.applyLocal(AnnotationDrawAction.CLEAR, emptyStroke);
    if (roomHandle <= 0) {
      return;
    }
    this.revisionCounter++;
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'clear',
      emptyStroke,
      this.activeShareOwner,
      targetStreamId.length > 0 ? targetStreamId : this.activeShareTrackSid,
      this.revisionCounter,
      true
    );
    KernelNativeBridge.roomPublishDataPacket(
      roomHandle,
      TOPIC_ANNOTATION_V2,
      this.stringToBuffer(wireJson),
      true,
      []
    );
  }

  public handleRemotePacket(
    payload: ArrayBuffer,
    topic: string = TOPIC_ANNOTATION_V2,
    selectedOwner: string = this.activeShareOwner,
    selectedTrack: string = this.activeShareTrackSid
  ): void {
    if (topic === TOPIC_ANNOTATION_V2 || topic === TOPIC_ANNOTATION_V1) {
      const rawJson: string = this.decoder.decodeToString(new Uint8Array(payload));
      const v2: DecodedAnnotationV2Packet | null = AnnotationPacketCodec.decodeV2(rawJson);
      if (v2 === null) {
        return;
      }
      const effOwner: string = selectedOwner.length > 0 ? selectedOwner : this.activeShareOwner;
      const effTrack: string = selectedTrack.length > 0 ? selectedTrack : this.activeShareTrackSid;
      const allow: boolean = BusinessNativeBridge.annotationShouldProject(
        effOwner,
        effTrack,
        v2.shareOwner,
        v2.shareTrackSid,
        this.lastProjectedRevision,
        v2.revision,
        v2.inVideo
      );
      if (!allow) {
        return;
      }
      if (v2.revision > this.lastProjectedRevision) {
        this.lastProjectedRevision = v2.revision;
      }
      if (v2.action === 'clear') {
        this.latestLaserPoint = null;
        this.applyLocal(AnnotationDrawAction.CLEAR, {
          strokeId: '',
          authorId: v2.stroke !== null ? v2.stroke.authorId : '',
          tool: AnnotationTool.PEN,
          colorArgb: 0,
          widthNormalized: 0.005,
          points: [],
          targetStreamId: effTrack
        });
      } else if (v2.action === 'clear_author' && v2.stroke !== null) {
        this.applyLocal(AnnotationDrawAction.CLEAR_BY_AUTHOR, v2.stroke);
      } else if (v2.action === 'undo' && v2.stroke !== null) {
        this.applyLocal(AnnotationDrawAction.UNDO, v2.stroke);
      } else if (v2.action === 'laser') {
        this.latestLaserPoint = v2.laserPoint;
        this.notify();
      } else if (v2.action === 'add' && v2.stroke !== null) {
        this.applyLocal(AnnotationDrawAction.ADD_STROKE, v2.stroke);
      }
      return;
    }

    const decoded: DecodedAnnotationPacket = AnnotationPacketCodec.decodeStroke(payload);
    this.applyLocal(decoded.action, decoded.stroke);
  }

  public reset(): void {
    this.strokes = [];
    this.revisionCounter = 0;
    this.lastProjectedRevision = 0;
    this.activeShareOwner = '';
    this.activeShareTrackSid = '';
    this.latestLaserPoint = null;
    this.notify();
  }

  private applyLocal(action: AnnotationDrawAction, stroke: AnnotationStroke): void {
    if (action === AnnotationDrawAction.CLEAR) {
      this.strokes = [];
    } else if (action === AnnotationDrawAction.CLEAR_BY_AUTHOR) {
      this.strokes = this.strokes.filter((s: AnnotationStroke) => s.authorId !== stroke.authorId);
    } else if (action === AnnotationDrawAction.UNDO) {
      for (let i: number = this.strokes.length - 1; i >= 0; i--) {
        if (this.strokes[i].authorId === stroke.authorId) {
          this.strokes.splice(i, 1);
          break;
        }
      }
    } else {
      this.strokes.push(stroke);
      if (this.strokes.length > 1000) {
        this.strokes.splice(0, this.strokes.length - 1000);
      }
    }
    this.notify();
  }

  private notify(): void {
    const snapshot: Array<AnnotationStroke> = this.strokes.slice();
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i](snapshot);
    }
  }

  private stringToBuffer(text: string): ArrayBuffer {
    const bytes: Uint8Array = this.encoder.encodeInto(text);
    const out: ArrayBuffer = new ArrayBuffer(bytes.byteLength);
    new Uint8Array(out).set(bytes);
    return out;
  }
}
