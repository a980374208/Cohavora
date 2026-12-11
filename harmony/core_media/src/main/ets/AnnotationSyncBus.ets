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
  DecodedAnnotationV2Packet
} from './AnnotationPacketCodec';

export const TOPIC_ANNOTATION_V2: string = 'cohavora.annotation.v2';
const STROKE_REORDER_WINDOW: number = 1024;
const MAX_REORDERED_INK_EVENTS: number = 128;
const MAX_AUTHOR_STROKES: number = 128;

export type AnnotationSyncListener = (strokes: Array<AnnotationStroke>) => void;

interface InkEvent {
  revision: number;
  stroke: AnnotationStroke | null;
}

class ReceivedInk {
  clearThrough: number = 0;
  // Keep undo in the replay window so a delayed add can change which stroke it removes.
  private settledThrough: number = 0;
  private settled: Array<InkEvent> = [];
  private recent: Array<InkEvent> = [];

  clear(revision: number): boolean {
    if (revision <= this.clearThrough) {
      return false;
    }
    this.clearThrough = revision;
    this.settled = this.settled.filter((event: InkEvent): boolean => event.revision > revision);
    this.recent = this.recent.filter((event: InkEvent): boolean => event.revision > revision);
    return true;
  }

  insert(event: InkEvent): boolean {
    if (event.revision <= Math.max(this.clearThrough, this.settledThrough) ||
      this.recent.some((item: InkEvent): boolean => item.revision === event.revision)) {
      return false;
    }
    const newest: number = this.recent.length > 0
      ? Math.max(event.revision, this.recent[this.recent.length - 1].revision) : event.revision;
    const floor: number = newest - STROKE_REORDER_WINDOW;
    if (event.revision <= floor) {
      return false;
    }
    const next: number = this.recent.findIndex((item: InkEvent): boolean => item.revision > event.revision);
    this.recent.splice(next < 0 ? this.recent.length : next, 0, event);
    while (this.recent.length > MAX_REORDERED_INK_EVENTS ||
      (this.recent.length > 0 && this.recent[0].revision <= floor)) {
      const first: InkEvent = this.recent[0];
      this.recent.splice(0, 1);
      this.apply(this.settled, first);
      this.settledThrough = first.revision;
    }
    return true;
  }

  strokes(): Array<AnnotationStroke> {
    const visible: Array<InkEvent> = this.settled.slice();
    this.recent.forEach((event: InkEvent): void => this.apply(visible, event));
    const result: Array<AnnotationStroke> = [];
    visible.forEach((event: InkEvent): void => {
      if (event.stroke !== null) {
        result.push(event.stroke);
      }
    });
    return result;
  }

  private apply(visible: Array<InkEvent>, event: InkEvent): void {
    const stroke: AnnotationStroke | null = event.stroke;
    if (stroke === null) {
      visible.pop();
    } else if (!visible.some((item: InkEvent): boolean => item.stroke?.strokeId === stroke.strokeId)) {
      visible.push(event);
      if (visible.length > MAX_AUTHOR_STROKES) {
        visible.shift();
      }
    }
  }
}

export class AnnotationSyncBus {
  private strokes: Array<AnnotationStroke> = [];
  private listeners: Array<AnnotationSyncListener> = [];
  private revisionCounter: number = 0;
  private receivedInk: Map<string, ReceivedInk> = new Map<string, ReceivedInk>();
  private laserRevisions: Map<string, number> = new Map<string, number>();
  private activeShareOwner: string = '';
  private activeShareTrackSid: string = '';
  private latestLaserPoint: AnnotationPoint | null = null;
  private laserSender: string = '';
  private lastLaserPublishMs: number = 0;
  private readonly encoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private readonly decoder: util.TextDecoder = util.TextDecoder.create('utf-8');

  public setActiveShareScope(ownerIdentity: string, trackSid: string): void {
    if (this.activeShareOwner !== ownerIdentity || this.activeShareTrackSid !== trackSid) {
      this.activeShareOwner = ownerIdentity;
      this.activeShareTrackSid = trackSid;
      this.receivedInk.clear();
      this.laserRevisions.clear();
      this.strokes = [];
      this.latestLaserPoint = null;
      this.laserSender = '';
      this.lastLaserPublishMs = 0;
      this.notify();
    }
  }

  public getLaserPoint(trackSid: string): AnnotationPoint | null {
    return trackSid === this.activeShareTrackSid ? this.latestLaserPoint : null;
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
    if (roomHandle > 0 && stroke.targetStreamId !== this.activeShareTrackSid) {
      return;
    }
    stroke.shapeTool = shapeTool;
    stroke.text = text;
    this.applyLocal(AnnotationDrawAction.ADD_STROKE, stroke);
    if (roomHandle <= 0 || this.activeShareOwner.length === 0 || this.activeShareTrackSid.length === 0) {
      return;
    }
    const nextRev: number = this.revisionCounter + 1;
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'add',
      stroke,
      this.activeShareOwner,
      stroke.targetStreamId.length > 0 ? stroke.targetStreamId : this.activeShareTrackSid,
      nextRev,
      inVideo && stroke.authorId === this.activeShareOwner,
      shapeTool,
      text,
      null
    );
    if (wireJson.length === 0) {
      return;
    }
    this.revisionCounter = nextRev;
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
    point: AnnotationPoint | null,
    targetStreamId: string,
    inVideo: boolean = true
  ): void {
    if (roomHandle <= 0 || targetStreamId !== this.activeShareTrackSid ||
      this.activeShareOwner.length === 0 || this.activeShareTrackSid.length === 0) {
      return;
    }
    const nowMs: number = Date.now();
    if (point !== null && nowMs - this.lastLaserPublishMs < 50) {
      return;
    }
    this.lastLaserPublishMs = point === null ? 0 : nowMs;
    const nextRev: number = this.revisionCounter + 1;
    const dummyStroke: AnnotationStroke = {
      strokeId: '',
      authorId: authorId,
      tool: AnnotationTool.LASER,
      colorArgb: 0xFFEF4444,
      widthNormalized: 0.005,
      points: [],
      targetStreamId: targetStreamId
    };
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'laser',
      dummyStroke,
      this.activeShareOwner,
      targetStreamId.length > 0 ? targetStreamId : this.activeShareTrackSid,
      nextRev,
      inVideo && authorId === this.activeShareOwner,
      'laser',
      '',
      point
    );
    if (wireJson.length === 0) {
      return;
    }
    this.revisionCounter = nextRev;
    KernelNativeBridge.roomPublishDataPacket(
      roomHandle,
      TOPIC_ANNOTATION_V2,
      this.stringToBuffer(wireJson),
      point === null,
      []
    );
  }

  public undoByAuthor(roomHandle: number, authorId: string, targetStreamId: string): void {
    if ((roomHandle > 0 && targetStreamId !== this.activeShareTrackSid) ||
      !this.strokes.some((stroke: AnnotationStroke): boolean => stroke.authorId === authorId)) {
      return;
    }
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
    if (roomHandle <= 0 || this.activeShareOwner.length === 0 || this.activeShareTrackSid.length === 0) {
      return;
    }
    const nextRev: number = this.revisionCounter + 1;
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'undo',
      emptyStroke,
      this.activeShareOwner,
      targetStreamId.length > 0 ? targetStreamId : this.activeShareTrackSid,
      nextRev,
      authorId === this.activeShareOwner
    );
    if (wireJson.length === 0) {
      return;
    }
    this.revisionCounter = nextRev;
    KernelNativeBridge.roomPublishDataPacket(
      roomHandle,
      TOPIC_ANNOTATION_V2,
      this.stringToBuffer(wireJson),
      true,
      []
    );
  }

  public clearOwnStrokes(roomHandle: number, authorId: string, targetStreamId: string): void {
    if (roomHandle > 0 && targetStreamId !== this.activeShareTrackSid) {
      return;
    }
    const emptyStroke: AnnotationStroke = {
      strokeId: '',
      authorId: authorId,
      tool: AnnotationTool.PEN,
      colorArgb: 0,
      widthNormalized: 0.005,
      points: [],
      targetStreamId: targetStreamId
    };
    this.applyLocal(roomHandle > 0 ? AnnotationDrawAction.CLEAR_BY_AUTHOR : AnnotationDrawAction.CLEAR, emptyStroke);
    if (roomHandle <= 0 || this.activeShareOwner.length === 0 || this.activeShareTrackSid.length === 0) {
      return;
    }
    const nextRev: number = this.revisionCounter + 1;
    const wireJson: string = AnnotationPacketCodec.encodeV2(
      'clear',
      emptyStroke,
      this.activeShareOwner,
      targetStreamId.length > 0 ? targetStreamId : this.activeShareTrackSid,
      nextRev,
      authorId === this.activeShareOwner
    );
    if (wireJson.length === 0) {
      return;
    }
    this.revisionCounter = nextRev;
    KernelNativeBridge.roomPublishDataPacket(
      roomHandle,
      TOPIC_ANNOTATION_V2,
      this.stringToBuffer(wireJson),
      true,
      []
    );
  }

  public handleRemotePacket(
    senderIdentity: string,
    payload: ArrayBuffer,
    topic: string = TOPIC_ANNOTATION_V2
  ): void {
    const effOwner: string = this.activeShareOwner;
    const effTrack: string = this.activeShareTrackSid;
    if (effOwner.length === 0 || effTrack.length === 0 || topic !== TOPIC_ANNOTATION_V2 || senderIdentity.length === 0) {
      return;
    }
    const rawJson: string = this.decoder.decodeToString(new Uint8Array(payload));
    const v2: DecodedAnnotationV2Packet | null = AnnotationPacketCodec.decodeV2(rawJson, senderIdentity);
    if (v2 === null) {
      return;
    }
    const author: string = senderIdentity;
    if (!BusinessNativeBridge.annotationShouldProject(
      effOwner, effTrack, v2.shareOwner, v2.shareTrackSid, 0, v2.revision, v2.inVideo
    )) {
      return;
    }
    if (v2.action === 'laser') {
      const previous: number = this.laserRevisions.get(author) ?? 0;
      const clearThrough: number = this.receivedInk.get(author)?.clearThrough ?? 0;
      if (v2.revision <= Math.max(previous, clearThrough) ||
        (previous === 0 && this.laserRevisions.size >= 256)) {
        return;
      }
      this.laserRevisions.set(author, v2.revision);
      if (v2.laserPoint !== null || this.laserSender === author) {
        this.latestLaserPoint = v2.laserPoint;
        this.laserSender = v2.laserPoint !== null ? author : '';
        this.notify();
      }
    } else {
      this.receiveInk(author, v2);
    }
  }

  public reset(): void {
    this.strokes = [];
    this.revisionCounter = 0;
    this.receivedInk.clear();
    this.laserRevisions.clear();
    this.activeShareOwner = '';
    this.activeShareTrackSid = '';
    this.latestLaserPoint = null;
    this.laserSender = '';
    this.lastLaserPublishMs = 0;
    this.notify();
  }

  private receiveInk(author: string, packet: DecodedAnnotationV2Packet): void {
    let ink: ReceivedInk | undefined = this.receivedInk.get(author);
    if (ink === undefined) {
      if (this.receivedInk.size >= 256) {
        return;
      }
      ink = new ReceivedInk();
      this.receivedInk.set(author, ink);
    }
    if (packet.action === 'clear' || packet.action === 'clear_author') {
      if (!ink.clear(packet.revision)) {
        return;
      }
      if (this.laserSender === author && (this.laserRevisions.get(author) ?? 0) <= packet.revision) {
        this.latestLaserPoint = null;
        this.laserSender = '';
      }
    } else {
      const stroke: AnnotationStroke | null = packet.stroke;
      if (packet.action === 'add' && stroke === null) {
        return;
      }
      if (stroke !== null) {
        stroke.authorId = author;
      }
      if (!ink.insert({ revision: packet.revision, stroke: packet.action === 'undo' ? null : stroke })) {
        return;
      }
    }
    const visible: Array<AnnotationStroke> = ink.strokes();
    let index: number = 0;
    const next: Array<AnnotationStroke> = [];
    this.strokes.forEach((stroke: AnnotationStroke): void => {
      if (stroke.authorId !== author) {
        next.push(stroke);
      } else if (index < visible.length) {
        next.push(visible[index++]);
      }
    });
    while (index < visible.length) {
      next.push(visible[index++]);
    }
    this.strokes = next.slice(-1000);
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
      for (let i: number = 0; i < this.strokes.length; i++) {
        const existing: AnnotationStroke = this.strokes[i];
        if (existing.authorId === stroke.authorId && existing.strokeId === stroke.strokeId) {
          return;
        }
      }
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
