// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { NativeWhiteboardProjection } from 'core_kernel';
import { JsonFieldReader } from 'core_network';
import {
  WhiteboardPage,
  WhiteboardPoint,
  WhiteboardScene,
  WhiteboardStroke,
  WhiteboardTool,
  createEmptyWhiteboardScene
} from 'core_model';

export const DEFAULT_WHITEBOARD_PAGE_WIDTH: number = 1920;
export const DEFAULT_WHITEBOARD_PAGE_HEIGHT: number = 1080;

export class WhiteboardSnapshotParser {
  private static clampUnit(v: number): number {
    if (!Number.isFinite(v)) {
      return 0;
    }
    return Math.min(1.0, Math.max(0.0, v));
  }

  private static mapNativeObjectKind(kind: number): WhiteboardTool {
    switch (kind) {
      case 1:
        return WhiteboardTool.HIGHLIGHTER;
      case 2:
        return WhiteboardTool.LINE;
      case 3:
        return WhiteboardTool.RECTANGLE;
      case 4:
        return WhiteboardTool.ELLIPSE;
      case 5:
        return WhiteboardTool.ARROW;
      case 6:
        return WhiteboardTool.TEXT;
      default:
        return WhiteboardTool.PEN;
    }
  }

  public static parse(snapshotJson: string, fallbackBoardId: string = 'default'): WhiteboardScene {
    const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(snapshotJson);
    if (rec === null) {
      return createEmptyWhiteboardScene(fallbackBoardId);
    }

    const boardId: string = JsonFieldReader.str(
      rec,
      'id',
      JsonFieldReader.str(rec, 'boardId', fallbackBoardId)
    );
    const activePageId: string = JsonFieldReader.str(
      rec,
      'active',
      JsonFieldReader.str(rec, 'activePageId', 'page-1')
    );
    const revision: number = JsonFieldReader.num(rec, 'revision', 0);
    const rawPages: Array<Object> = JsonFieldReader.arr(rec, 'pages');
    const pages: Array<WhiteboardPage> = [];

    if (rawPages.length === 0) {
      const topStrokes: Array<WhiteboardStroke> = WhiteboardSnapshotParser.parseStrokes(
        JsonFieldReader.arr(rec, 'strokes')
      );
      pages.push({
        pageId: activePageId,
        index: 0,
        title: 'Page 1',
        width: DEFAULT_WHITEBOARD_PAGE_WIDTH,
        height: DEFAULT_WHITEBOARD_PAGE_HEIGHT,
        strokes: topStrokes
      });
    } else {
      for (let i: number = 0; i < rawPages.length; i++) {
        const pRec: Record<string, Object> | null = JsonFieldReader.asRecord(rawPages[i]);
        if (pRec === null) {
          continue;
        }
        const pageId: string = JsonFieldReader.str(
          pRec,
          'id',
          JsonFieldReader.str(pRec, 'pageId', `page-${i + 1}`)
        );
        const pageWidth: number = Math.max(1, JsonFieldReader.num(pRec, 'width', DEFAULT_WHITEBOARD_PAGE_WIDTH));
        const pageHeight: number = Math.max(1, JsonFieldReader.num(pRec, 'height', DEFAULT_WHITEBOARD_PAGE_HEIGHT));
        const hasObjects: boolean = Array.isArray(pRec['objects']);
        const strokes: Array<WhiteboardStroke> = hasObjects
          ? WhiteboardSnapshotParser.parseObjects(
              JsonFieldReader.arr(pRec, 'objects'),
              pageWidth,
              pageHeight
            )
          : WhiteboardSnapshotParser.parseStrokes(JsonFieldReader.arr(pRec, 'strokes'));
        pages.push({
          pageId: pageId,
          index: JsonFieldReader.num(pRec, 'index', i),
          title: JsonFieldReader.str(pRec, 'title', `Page ${i + 1}`),
          width: pageWidth,
          height: pageHeight,
          strokes: strokes
        });
      }
    }

    return {
      boardId: boardId,
      activePageId: activePageId,
      pages: pages.length > 0 ? pages : createEmptyWhiteboardScene(boardId).pages,
      revision: revision
    };
  }

  public static parseWithProjection(
    proj: NativeWhiteboardProjection,
    fallbackBoardId: string = 'default'
  ): WhiteboardScene {
    const base: WhiteboardScene = proj.snapshotJson.length > 0
      ? WhiteboardSnapshotParser.parse(proj.snapshotJson, fallbackBoardId)
      : createEmptyWhiteboardScene(fallbackBoardId);
    return {
      boardId: proj.documentId.length > 0 ? proj.documentId : base.boardId,
      activePageId: proj.activePageId.length > 0 ? proj.activePageId : base.activePageId,
      pages: base.pages,
      revision: proj.sequence,
      connectedToKernel: true,
      state: proj.state,
      canEdit: proj.canEdit,
      canAdmin: proj.canAdmin,
      locked: proj.locked,
      writersOpen: proj.writersOpen,
      authorityIdentity: proj.authorityIdentity
    };
  }

  private static parseObjects(
    rawObjects: Array<Object>,
    pageWidth: number,
    pageHeight: number
  ): Array<WhiteboardStroke> {
    const strokes: Array<WhiteboardStroke> = [];
    for (let i: number = 0; i < rawObjects.length; i++) {
      const oRec: Record<string, Object> | null = JsonFieldReader.asRecord(rawObjects[i]);
      if (oRec === null) {
        continue;
      }
      const rawPoints: Array<Object> = JsonFieldReader.arr(oRec, 'points');
      const pts: Array<WhiteboardPoint> = [];
      for (let j: number = 0; j < rawPoints.length; j++) {
        const ptVal: Object = rawPoints[j];
        if (Array.isArray(ptVal) && ptVal.length >= 2) {
          const pair: Array<Object> = ptVal as Array<Object>;
          const px: number = Number(pair[0]);
          const py: number = Number(pair[1]);
          if (Number.isFinite(px) && Number.isFinite(py)) {
            pts.push({
              x: WhiteboardSnapshotParser.clampUnit(px / pageWidth),
              y: WhiteboardSnapshotParser.clampUnit(py / pageHeight),
              pressure: 1.0
            });
          }
        } else {
          const ptRec: Record<string, Object> | null = JsonFieldReader.asRecord(ptVal);
          if (ptRec !== null) {
            pts.push({
              x: WhiteboardSnapshotParser.clampUnit(JsonFieldReader.num(ptRec, 'x', 0) / pageWidth),
              y: WhiteboardSnapshotParser.clampUnit(JsonFieldReader.num(ptRec, 'y', 0) / pageHeight),
              pressure: JsonFieldReader.num(ptRec, 'pressure', 1.0)
            });
          }
        }
      }
      const rawColor: number = JsonFieldReader.num(oRec, 'color', 0x0D7A67);
      const colorArgb: number = ((rawColor & 0x00FFFFFF) | 0xFF000000) >>> 0;
      const strokeWidth: number = JsonFieldReader.num(oRec, 'width', 3.0);
      const widthNormalized: number = Math.max(0.001, Math.min(0.16, strokeWidth / 400.0));
      const tool: WhiteboardTool = WhiteboardSnapshotParser.mapNativeObjectKind(
        JsonFieldReader.num(oRec, 'kind', 0)
      );
      strokes.push({
        id: JsonFieldReader.str(oRec, 'id'),
        authorId: JsonFieldReader.str(oRec, 'author'),
        tool: tool,
        colorArgb: colorArgb,
        widthNormalized: widthNormalized,
        points: pts,
        createdAtMs: JsonFieldReader.num(oRec, 'createdAtMs', 0),
        text: JsonFieldReader.str(oRec, 'text', '')
      });
    }
    return strokes;
  }

  private static parseStrokes(rawStrokes: Array<Object>): Array<WhiteboardStroke> {
    const strokes: Array<WhiteboardStroke> = [];
    for (let i: number = 0; i < rawStrokes.length; i++) {
      const sRec: Record<string, Object> | null = JsonFieldReader.asRecord(rawStrokes[i]);
      if (sRec === null) {
        continue;
      }
      const rawPoints: Array<Object> = JsonFieldReader.arr(sRec, 'points');
      const pts: Array<WhiteboardPoint> = [];
      for (let j: number = 0; j < rawPoints.length; j++) {
        const ptRec: Record<string, Object> | null = JsonFieldReader.asRecord(rawPoints[j]);
        if (ptRec !== null) {
          pts.push({
            x: JsonFieldReader.num(ptRec, 'x', 0),
            y: JsonFieldReader.num(ptRec, 'y', 0),
            pressure: JsonFieldReader.num(ptRec, 'pressure', 1.0)
          });
        }
      }
      strokes.push({
        id: JsonFieldReader.str(sRec, 'id'),
        authorId: JsonFieldReader.str(sRec, 'authorId'),
        tool: JsonFieldReader.num(sRec, 'tool', WhiteboardTool.PEN) as WhiteboardTool,
        colorArgb: JsonFieldReader.num(sRec, 'colorArgb', 0xFF0D7A67),
        widthNormalized: JsonFieldReader.num(sRec, 'widthNormalized', 0.005),
        points: pts,
        createdAtMs: JsonFieldReader.num(sRec, 'createdAtMs', 0)
      });
    }
    return strokes;
  }
}
