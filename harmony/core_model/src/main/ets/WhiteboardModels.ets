// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum WhiteboardTool {
  PEN = 0,
  HIGHLIGHTER = 1,
  ERASER = 2,
  LINE = 3,
  RECTANGLE = 4,
  ELLIPSE = 5,
  LASER_POINTER = 6,
  ARROW = 7,
  TEXT = 8
}

export interface WhiteboardPoint {
  x: number;
  y: number;
  pressure: number;
}

export interface WhiteboardStroke {
  id: string;
  authorId: string;
  tool: WhiteboardTool;
  colorArgb: number;
  widthNormalized: number;
  points: Array<WhiteboardPoint>;
  createdAtMs: number;
  text?: string;
}

export interface WhiteboardPage {
  pageId: string;
  index: number;
  title: string;
  strokes: Array<WhiteboardStroke>;
}

export interface WhiteboardScene {
  boardId: string;
  activePageId: string;
  pages: Array<WhiteboardPage>;
  revision: number;
}

export enum WhiteboardPermission {
  HOST_ONLY = 'host_only',
  ALL_PARTICIPANTS = 'all_participants'
}

export interface RemoteWhiteboardUiState {
  active: boolean;
  boardId: string;
  presenterIdentity: string;
  permission: WhiteboardPermission;
  canEdit: boolean;
  scene: WhiteboardScene;
  selectedTool: WhiteboardTool;
  selectedColorArgb: number;
  strokeWidthNormalized: number;
}

export function createEmptyWhiteboardScene(boardId: string = 'default'): WhiteboardScene {
  return {
    boardId: boardId,
    activePageId: 'page-1',
    pages: [
      {
        pageId: 'page-1',
        index: 0,
        title: 'Page 1',
        strokes: []
      }
    ],
    revision: 0
  };
}
