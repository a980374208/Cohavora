// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum RemoteControlRole {
  NONE = 'none',
  VIEWER_CONTROLLER = 'controller',
  HOST_SHARER = 'sharer'
}

export enum RemoteControlPhase {
  IDLE = 'idle',
  REQUESTING = 'requesting',
  PENDING_APPROVAL = 'pending_approval',
  ACTIVE = 'active',
  REVOKED = 'revoked'
}

export interface RemoteControlSessionState {
  phase: RemoteControlPhase;
  role: RemoteControlRole;
  controllerIdentity: string;
  controllerName: string;
  targetIdentity: string;
  allowAnnotation: boolean;
  expiresAtMs: number;
}

export enum ControlInputType {
  POINTER_MOVE = 0,
  POINTER_DOWN = 1,
  POINTER_UP = 2,
  SCROLL = 3,
  KEY_DOWN = 4,
  KEY_UP = 5,
  TEXT_INPUT = 6
}

export interface ControlInputEvent {
  eventType: ControlInputType;
  normalizedX: number;
  normalizedY: number;
  deltaX: number;
  deltaY: number;
  keyCode: number;
  text: string;
  timestampMs: number;
}

export enum AnnotationTool {
  PEN = 0,
  ARROW = 1,
  HIGHLIGHT = 2,
  LASER = 3,
  ERASER = 4
}

export enum AnnotationDrawAction {
  ADD_STROKE = 0,
  UNDO = 1,
  CLEAR = 2,
  CLEAR_BY_AUTHOR = 3
}

export interface AnnotationPoint {
  x: number;
  y: number;
}

export interface AnnotationStroke {
  strokeId: string;
  authorId: string;
  tool: AnnotationTool;
  colorArgb: number;
  widthNormalized: number;
  points: Array<AnnotationPoint>;
  targetStreamId: string;
  shapeTool?: string;
  text?: string;
}

export interface AnnotationSessionState {
  enabled: boolean;
  targetStreamId: string;
  selectedTool: AnnotationTool;
  selectedColorArgb: number;
  widthNormalized: number;
  strokes: Array<AnnotationStroke>;
}

export function createIdleRemoteControlState(): RemoteControlSessionState {
  return {
    phase: RemoteControlPhase.IDLE,
    role: RemoteControlRole.NONE,
    controllerIdentity: '',
    controllerName: '',
    targetIdentity: '',
    allowAnnotation: true,
    expiresAtMs: 0
  };
}
