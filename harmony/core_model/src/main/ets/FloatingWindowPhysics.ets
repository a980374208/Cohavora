// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface FloatingPosition {
  x: number;
  y: number;
}

export class FloatingWindowPhysics {
  public static clamp(
    x: number,
    y: number,
    containerWidth: number,
    containerHeight: number,
    cardWidth: number,
    cardHeight: number,
    margin: number = 12,
    topInsetVp: number = 0,
    bottomInsetVp: number = 0
  ): FloatingPosition {
    const minX: number = margin;
    const minY: number = margin + Math.max(0, topInsetVp);
    const maxX: number = Math.max(minX, containerWidth - cardWidth - margin);
    const maxY: number = Math.max(minY, containerHeight - cardHeight - margin - Math.max(0, bottomInsetVp));
    return {
      x: Math.min(Math.max(x, minX), maxX),
      y: Math.min(Math.max(y, minY), maxY)
    };
  }

  public static snapToNearestCorner(
    x: number,
    y: number,
    containerWidth: number,
    containerHeight: number,
    cardWidth: number,
    cardHeight: number,
    margin: number = 12,
    topInsetVp: number = 0,
    bottomInsetVp: number = 0
  ): FloatingPosition {
    const clamped: FloatingPosition = FloatingWindowPhysics.clamp(
      x,
      y,
      containerWidth,
      containerHeight,
      cardWidth,
      cardHeight,
      margin,
      topInsetVp,
      bottomInsetVp
    );
    const centerX: number = clamped.x + cardWidth * 0.5;
    const centerY: number = clamped.y + cardHeight * 0.5;
    const snapRight: boolean = centerX >= containerWidth * 0.5;
    const snapBottom: boolean = centerY >= containerHeight * 0.5;
    const minY: number = margin + Math.max(0, topInsetVp);
    const targetX: number = snapRight
      ? Math.max(margin, containerWidth - cardWidth - margin)
      : margin;
    const targetY: number = snapBottom
      ? Math.max(minY, containerHeight - cardHeight - margin - Math.max(0, bottomInsetVp))
      : minY;
    return { x: targetX, y: targetY };
  }

  public static resolveMagneticDock(
    rawX: number,
    containerWidth: number,
    cardWidth: number
  ): string {
    if (cardWidth <= 0 || containerWidth <= 0) {
      return 'none';
    }
    if (rawX <= -cardWidth * 0.35) {
      return 'left';
    }
    if (rawX + cardWidth >= containerWidth + cardWidth * 0.35) {
      return 'right';
    }
    return 'none';
  }
}
