// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface ShareFitRect {
  left: number;
  top: number;
  width: number;
  height: number;
}

export interface ViewportTransformState {
  scale: number;
  offsetX: number;
  offsetY: number;
}

export class ShareViewportMath {
  public static readonly MIN_SCALE: number = 1.0;
  public static readonly MAX_SCALE: number = 4.0;
  public static readonly DOUBLE_TAP_SCALE: number = 2.0;

  public static computeFitRect(
    viewportWidth: number,
    viewportHeight: number,
    contentWidth: number,
    contentHeight: number
  ): ShareFitRect {
    if (viewportWidth <= 0 || viewportHeight <= 0) {
      return { left: 0, top: 0, width: 0, height: 0 };
    }
    if (contentWidth <= 0 || contentHeight <= 0) {
      return { left: 0, top: 0, width: viewportWidth, height: viewportHeight };
    }
    const vpAspect: number = viewportWidth / viewportHeight;
    const contentAspect: number = contentWidth / contentHeight;
    let fitW: number = viewportWidth;
    let fitH: number = viewportHeight;
    if (contentAspect > vpAspect) {
      fitH = viewportWidth / contentAspect;
    } else {
      fitW = viewportHeight * contentAspect;
    }
    return {
      left: (viewportWidth - fitW) * 0.5,
      top: (viewportHeight - fitH) * 0.5,
      width: fitW,
      height: fitH
    };
  }

  public static inverseTransformNormalized(
    viewportX: number,
    viewportY: number,
    viewportWidth: number,
    viewportHeight: number,
    contentWidth: number,
    contentHeight: number,
    state: ViewportTransformState
  ): Array<number> {
    const fit: ShareFitRect = ShareViewportMath.computeFitRect(
      viewportWidth,
      viewportHeight,
      contentWidth,
      contentHeight
    );
    if (fit.width <= 0 || fit.height <= 0 || state.scale <= 0) {
      return [0, 0];
    }
    const cx: number = viewportWidth * 0.5;
    const cy: number = viewportHeight * 0.5;
    const unscaledX: number = ((viewportX - state.offsetX - cx) / state.scale) + cx;
    const unscaledY: number = ((viewportY - state.offsetY - cy) / state.scale) + cy;
    const nx: number = Math.min(1, Math.max(0, (unscaledX - fit.left) / fit.width));
    const ny: number = Math.min(1, Math.max(0, (unscaledY - fit.top) / fit.height));
    return [nx, ny];
  }

  public static clampScale(scale: number): number {
    if (!Number.isFinite(scale)) {
      return ShareViewportMath.MIN_SCALE;
    }
    return Math.min(Math.max(scale, ShareViewportMath.MIN_SCALE), ShareViewportMath.MAX_SCALE);
  }

  public static clampOffsetsForFit(
    scale: number,
    offsetX: number,
    offsetY: number,
    viewportWidth: number,
    viewportHeight: number,
    contentWidth: number,
    contentHeight: number
  ): ViewportTransformState {
    const clampedScale: number = ShareViewportMath.clampScale(scale);
    if (clampedScale <= 1.001 || viewportWidth <= 0 || viewportHeight <= 0) {
      return { scale: 1.0, offsetX: 0, offsetY: 0 };
    }
    const fit: ShareFitRect = ShareViewportMath.computeFitRect(
      viewportWidth,
      viewportHeight,
      contentWidth,
      contentHeight
    );
    const maxOffsetX: number = Math.max(0, ((fit.width * clampedScale) - viewportWidth) * 0.5);
    const maxOffsetY: number = Math.max(0, ((fit.height * clampedScale) - viewportHeight) * 0.5);
    return {
      scale: clampedScale,
      offsetX: Math.min(Math.max(offsetX, -maxOffsetX), maxOffsetX),
      offsetY: Math.min(Math.max(offsetY, -maxOffsetY), maxOffsetY)
    };
  }

  public static clampOffsets(
    scale: number,
    offsetX: number,
    offsetY: number,
    viewportWidth: number,
    viewportHeight: number
  ): ViewportTransformState {
    const clampedScale: number = ShareViewportMath.clampScale(scale);
    if (clampedScale <= 1.001 || viewportWidth <= 0 || viewportHeight <= 0) {
      return { scale: 1.0, offsetX: 0, offsetY: 0 };
    }
    const maxOffsetX: number = ((clampedScale - 1.0) * viewportWidth) * 0.5;
    const maxOffsetY: number = ((clampedScale - 1.0) * viewportHeight) * 0.5;
    return {
      scale: clampedScale,
      offsetX: Math.min(Math.max(offsetX, -maxOffsetX), maxOffsetX),
      offsetY: Math.min(Math.max(offsetY, -maxOffsetY), maxOffsetY)
    };
  }

  public static toggleDoubleTap(currentScale: number): ViewportTransformState {
    if (currentScale > 1.15) {
      return { scale: 1.0, offsetX: 0, offsetY: 0 };
    }
    return { scale: ShareViewportMath.DOUBLE_TAP_SCALE, offsetX: 0, offsetY: 0 };
  }
}
