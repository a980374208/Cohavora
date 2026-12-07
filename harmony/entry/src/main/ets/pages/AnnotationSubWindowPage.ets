// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { AnnotationScreen } from 'feature_annotation';
import { AppSessionController, SessionUiSnapshot } from '../AppSessionController';

@Entry
@Component
struct AnnotationSubWindowPage {
  @State roomHandle: number = 0;
  @State localIdentity: string = 'local';
  @State targetStreamId: string = 'screen_share';
  private controller: AppSessionController | null = null;
  private listener: ((snap: SessionUiSnapshot) => void) | null = null;

  aboutToAppear(): void {
    const existing: AppSessionController | null = AppSessionController.getExisting();
    if (existing !== null) {
      this.controller = existing;
    } else {
      const ctx = this.getUIContext().getHostContext() as common.UIAbilityContext;
      this.controller = AppSessionController.getOrCreate(ctx);
    }
    const listener = (snap: SessionUiSnapshot) => {
      if (this.controller !== null) {
        this.roomHandle = this.controller.getMeetingEngine().getRoomHandle();
      }
      this.localIdentity = snap.meetingState.localIdentity.length > 0
        ? snap.meetingState.localIdentity
        : 'local';
      this.targetStreamId = snap.meetingState.activeShareTrackSid.length > 0
        ? snap.meetingState.activeShareTrackSid
        : 'screen_share';
    };
    this.listener = listener;
    this.controller.addListener(listener);
  }

  aboutToDisappear(): void {
    if (this.controller !== null && this.listener !== null) {
      this.controller.removeListener(this.listener);
    }
    this.listener = null;
  }

  build() {
    Stack() {
      AnnotationScreen({
        roomHandle: this.roomHandle,
        localIdentity: this.localIdentity,
        targetStreamId: this.targetStreamId,
        isSubWindowMode: true,
        annotationBus: this.controller !== null
          ? this.controller.getMeetingEngine().getAnnotationBus()
          : null,
        subWindowController: this.controller !== null
          ? this.controller.getSubWindowController()
          : null,
        onExit: () => {
          if (this.controller !== null) {
            this.controller.getSubWindowController().close();
          }
        }
      })
    }
    .width('100%')
    .height('100%')
    .backgroundColor('transparent')
  }
}
