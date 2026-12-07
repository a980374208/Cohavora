// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON } from '@kit.ArkTS';
import {
  BusinessNativeBridge,
  NativeAnnotationDrawEvent,
  NativeAnnotationPoint
} from 'core_kernel';
import {
  AnnotationDrawAction,
  AnnotationPoint,
  AnnotationStroke,
  AnnotationTool
} from 'core_model';
import { JsonFieldReader } from 'core_network';

export interface DecodedAnnotationPacket {
  action: AnnotationDrawAction;
  stroke: AnnotationStroke;
}

export interface DecodedAnnotationV2Packet {
  action: string;
  shareOwner: string;
  shareTrackSid: string;
  revision: number;
  inVideo: boolean;
  stroke: AnnotationStroke | null;
  shapeTool: string;
  text: string;
  laserPoint: AnnotationPoint | null;
}

export class AnnotationPacketCodec {
  private static readonly DEFAULT_COLOR_ARGB: number = 0xFFEF4444;
  private static readonly DEFAULT_WIDTH_NORM: number = 0.005;
  private static readonly WIRE_WIDTH_SCALE: number = 400.0;

  public static encodeV2(
    action: string,
    stroke: AnnotationStroke | null,
    shareOwner: string,
    shareTrackSid: string,
    revision: number,
    inVideo: boolean,
    shapeTool: string = 'pen',
    text: string = '',
    laserPoint: AnnotationPoint | null = null
  ): string {
    const req: Record<string, Object> = {};
    req['action'] = AnnotationPacketCodec.actionToInt(action);
    req['shareOwner'] = shareOwner;
    req['shareTrackSid'] = shareTrackSid;
    req['revision'] = revision;
    req['inVideo'] = inVideo;
    req['scoped'] = revision > 0 && shareOwner.length > 0 && shareTrackSid.length > 0;
    req['authorId'] = stroke !== null ? stroke.authorId : '';

    const hasStroke: boolean = action === 'add' && stroke !== null;
    req['hasStroke'] = hasStroke;
    if (hasStroke && stroke !== null) {
      req['strokeId'] = stroke.strokeId;
      req['tool'] = AnnotationPacketCodec.shapeToolToInt(shapeTool);
      req['colorArgb'] = stroke.colorArgb >>> 0;
      const clampedDp: number = Math.min(
        32.0,
        Math.max(1.0, stroke.widthNormalized * AnnotationPacketCodec.WIRE_WIDTH_SCALE)
      );
      req['width'] = clampedDp;
      const ptsArr: Array<Array<number>> = [];
      for (let i: number = 0; i < stroke.points.length; i++) {
        ptsArr.push([stroke.points[i].x, stroke.points[i].y]);
      }
      req['points'] = ptsArr;
      if (stroke.points.length > 0) {
        req['hasStart'] = true;
        req['start'] = [stroke.points[0].x, stroke.points[0].y];
        const last: AnnotationPoint = stroke.points[stroke.points.length - 1];
        req['hasEnd'] = true;
        req['end'] = [last.x, last.y];
      } else {
        req['hasStart'] = false;
        req['hasEnd'] = false;
      }
      if (text.length > 0) {
        req['text'] = text;
      }
    }

    if (laserPoint !== null) {
      req['hasLaser'] = true;
      req['laser'] = [laserPoint.x, laserPoint.y];
    } else {
      req['hasLaser'] = false;
    }

    return BusinessNativeBridge.annotationPacketEncodeJson(JSON.stringify(req));
  }

  public static decodeV2(
    rawJson: string,
    senderIdentity: string = '',
    scoped: boolean = false
  ): DecodedAnnotationV2Packet | null {
    const cleanSender: string = senderIdentity.length > 0 ? senderIdentity : '__ohos_remote__';
    const normJson: string = BusinessNativeBridge.annotationPacketDecodeJson(
      cleanSender,
      rawJson,
      scoped && senderIdentity.length > 0
    );
    if (normJson.length === 0) {
      return null;
    }
    const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(normJson);
    if (rec === null) {
      return null;
    }

    const action: string = AnnotationPacketCodec.intToAction(JsonFieldReader.num(rec, 'action', 0));
    const shareOwner: string = JsonFieldReader.str(rec, 'shareOwner');
    const shareTrackSid: string = JsonFieldReader.str(rec, 'shareTrackSid');
    const revision: number = JsonFieldReader.num(rec, 'revision', 0);
    const inVideo: boolean = JsonFieldReader.bool(rec, 'inVideo', false);
    const rootAuthor: string = JsonFieldReader.str(rec, 'authorId');

    let laserPoint: AnnotationPoint | null = null;
    if (JsonFieldReader.bool(rec, 'hasLaser', false)) {
      const rawLaser: Array<Object> = JsonFieldReader.arr(rec, 'laser');
      if (rawLaser.length >= 2) {
        const lx: number = Number(rawLaser[0]);
        const ly: number = Number(rawLaser[1]);
        if (Number.isFinite(lx) && Number.isFinite(ly)) {
          laserPoint = { x: lx, y: ly };
        }
      }
    }

    let stroke: AnnotationStroke | null = null;
    let shapeTool: string = 'pen';
    let text: string = '';
    const hasStroke: boolean = JsonFieldReader.bool(rec, 'hasStroke', false);
    const strokeObj: Record<string, Object> | null = hasStroke ? JsonFieldReader.obj(rec, 'stroke') : null;
    if (strokeObj !== null) {
      shapeTool = AnnotationPacketCodec.intToShapeTool(JsonFieldReader.num(strokeObj, 'tool', 0));
      text = JsonFieldReader.str(strokeObj, 'text');
      const pts: Array<AnnotationPoint> = [];
      const rawPts: Array<Object> = JsonFieldReader.arr(strokeObj, 'points');
      for (let i: number = 0; i < rawPts.length; i++) {
        const entry = rawPts[i];
        if (Array.isArray(entry) && (entry as Array<Object>).length >= 2) {
          const px: number = Number((entry as Array<Object>)[0]);
          const py: number = Number((entry as Array<Object>)[1]);
          if (Number.isFinite(px) && Number.isFinite(py)) {
            pts.push({ x: px, y: py });
          }
        }
      }
      if (pts.length === 0) {
        const startArr: Array<Object> = JsonFieldReader.arr(strokeObj, 'start');
        const endArr: Array<Object> = JsonFieldReader.arr(strokeObj, 'end');
        if (startArr.length >= 2) {
          pts.push({ x: Number(startArr[0]), y: Number(startArr[1]) });
        }
        if (endArr.length >= 2) {
          pts.push({ x: Number(endArr[0]), y: Number(endArr[1]) });
        }
      }
      const wireWidth: number = JsonFieldReader.num(strokeObj, 'width', 3.5);
      const widthNorm: number = Math.max(
        0.001,
        Math.min(0.16, wireWidth / AnnotationPacketCodec.WIRE_WIDTH_SCALE)
      );
      stroke = {
        strokeId: JsonFieldReader.str(strokeObj, 'id'),
        authorId: rootAuthor,
        tool: AnnotationPacketCodec.mapShapeToolToCore(shapeTool),
        colorArgb: JsonFieldReader.num(strokeObj, 'colorArgb', AnnotationPacketCodec.DEFAULT_COLOR_ARGB),
        widthNormalized: widthNorm,
        points: pts,
        targetStreamId: shareTrackSid
      };
    } else if (rootAuthor.length > 0) {
      stroke = {
        strokeId: '',
        authorId: rootAuthor,
        tool: AnnotationTool.PEN,
        colorArgb: AnnotationPacketCodec.DEFAULT_COLOR_ARGB,
        widthNormalized: AnnotationPacketCodec.DEFAULT_WIDTH_NORM,
        points: [],
        targetStreamId: shareTrackSid
      };
    }

    return {
      action: action,
      shareOwner: shareOwner,
      shareTrackSid: shareTrackSid,
      revision: revision,
      inVideo: inVideo,
      stroke: stroke,
      shapeTool: shapeTool,
      text: text,
      laserPoint: laserPoint
    };
  }

  private static actionToInt(action: string): number {
    const clean: string = action.trim().toLowerCase();
    if (clean === 'undo') {
      return 1;
    }
    if (clean === 'clear') {
      return 2;
    }
    if (clean === 'clear_author') {
      return 3;
    }
    if (clean === 'laser') {
      return 4;
    }
    return 0;
  }

  private static intToAction(actionInt: number): string {
    if (actionInt === 1) {
      return 'undo';
    }
    if (actionInt === 2) {
      return 'clear';
    }
    if (actionInt === 3) {
      return 'clear_author';
    }
    if (actionInt === 4) {
      return 'laser';
    }
    return 'add';
  }

  private static shapeToolToInt(toolName: string): number {
    const clean: string = toolName.trim().toLowerCase();
    if (clean === 'highlighter' || clean === 'highlight') {
      return 1;
    }
    if (clean === 'line') {
      return 2;
    }
    if (clean === 'rectangle' || clean === 'rect') {
      return 3;
    }
    if (clean === 'ellipse' || clean === 'circle') {
      return 4;
    }
    if (clean === 'arrow') {
      return 5;
    }
    if (clean === 'text') {
      return 6;
    }
    if (clean === 'eraser') {
      return 7;
    }
    if (clean === 'laser') {
      return 8;
    }
    if (clean === 'pan') {
      return 9;
    }
    return 0;
  }

  private static intToShapeTool(toolInt: number): string {
    if (toolInt === 1) {
      return 'highlighter';
    }
    if (toolInt === 2) {
      return 'line';
    }
    if (toolInt === 3) {
      return 'rectangle';
    }
    if (toolInt === 4) {
      return 'ellipse';
    }
    if (toolInt === 5) {
      return 'arrow';
    }
    if (toolInt === 6) {
      return 'text';
    }
    if (toolInt === 7) {
      return 'eraser';
    }
    if (toolInt === 8) {
      return 'laser';
    }
    if (toolInt === 9) {
      return 'pan';
    }
    return 'pen';
  }

  private static mapShapeToolToCore(toolName: string): AnnotationTool {
    if (toolName === 'arrow') {
      return AnnotationTool.ARROW;
    }
    if (toolName === 'highlight' || toolName === 'highlighter') {
      return AnnotationTool.HIGHLIGHT;
    }
    if (toolName === 'laser') {
      return AnnotationTool.LASER;
    }
    if (toolName === 'eraser') {
      return AnnotationTool.ERASER;
    }
    return AnnotationTool.PEN;
  }

  public static encodeStroke(action: AnnotationDrawAction, stroke: AnnotationStroke): ArrayBuffer {
    const wirePoints: Array<NativeAnnotationPoint> = [];
    for (let i: number = 0; i < stroke.points.length; i++) {
      wirePoints.push({ x: stroke.points[i].x, y: stroke.points[i].y });
    }
    const event: NativeAnnotationDrawEvent = {
      strokeId: stroke.strokeId,
      authorId: stroke.authorId,
      action: action,
      colorArgb: stroke.colorArgb,
      widthNormalized: stroke.widthNormalized,
      points: wirePoints,
      targetStreamId: stroke.targetStreamId
    };
    return BusinessNativeBridge.annotationEncodeDrawEvent(event);
  }

  public static decodeStroke(payload: ArrayBuffer): DecodedAnnotationPacket {
    const raw: NativeAnnotationDrawEvent = BusinessNativeBridge.annotationDecodeDrawEvent(payload);
    const pts: Array<AnnotationPoint> = [];
    for (let i: number = 0; i < raw.points.length; i++) {
      pts.push({ x: raw.points[i].x, y: raw.points[i].y });
    }
    const stroke: AnnotationStroke = {
      strokeId: raw.strokeId,
      authorId: raw.authorId,
      tool: AnnotationTool.PEN,
      colorArgb: raw.colorArgb,
      widthNormalized: raw.widthNormalized,
      points: pts,
      targetStreamId: raw.targetStreamId
    };
    return {
      action: raw.action as AnnotationDrawAction,
      stroke: stroke
    };
  }
}
