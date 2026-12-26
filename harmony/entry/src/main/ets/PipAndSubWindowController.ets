// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { BuilderNode, FrameNode, NodeController, PiPWindow, typeNode, UIContext, window } from '@kit.ArkUI';
import { deviceInfo } from '@kit.BasicServicesKit';
import { CohavoraLogger, KernelNativeBridge } from 'core_kernel';
import { AnnotationSubWindowController } from 'feature_annotation';
import { PipPolicy, PipRationalAspect } from 'core_model';
import { EntryRuntimeBridge } from './EntryRuntimeBridge';

const LOG_TAG: string = 'PipAndSubWindowController';

export const PIP_SURFACE_COMPONENT_ID: string = 'cohavora_meeting_pip_surface';

export interface PipVideoTarget {
  roomHandle: number;
  participantIdentity: string;
  trackSid: string;
  trackSource: number;
  isLocalCamera: boolean;
  mirrorHorizontal: boolean;
  isSecure: boolean;
}

export interface PipOverlayState {
  displayName: string;
  faceUrl: string;
  statusText: string;
  micMuted: boolean;
  isSpeaking: boolean;
  accentColor: string;
  statusHighlight: boolean;
}

function extractOverlayMonogram(name: string): string {
  const trimmed: string = name.trim();
  if (trimmed.length === 0) {
    return '?';
  }
  return trimmed.substring(0, 1).toUpperCase();
}

class PipOverlayRenderParams {
  showPlaceholder: boolean = true;
  displayName: string = 'Cohavora';
  monogram: string = 'C';
  faceUrl: string = '';
  statusText: string = '';
  micMuted: boolean = true;
  isSpeaking: boolean = false;
  accentColor: string = '#FF14B8A6';
  statusHighlight: boolean = false;

  public clone(): PipOverlayRenderParams {
    const copy: PipOverlayRenderParams = new PipOverlayRenderParams();
    copy.showPlaceholder = this.showPlaceholder;
    copy.displayName = this.displayName;
    copy.monogram = this.monogram;
    copy.faceUrl = this.faceUrl;
    copy.statusText = this.statusText;
    copy.micMuted = this.micMuted;
    copy.isSpeaking = this.isSpeaking;
    copy.accentColor = this.accentColor;
    copy.statusHighlight = this.statusHighlight;
    return copy;
  }

  public equals(other: PipOverlayRenderParams): boolean {
    return this.showPlaceholder === other.showPlaceholder &&
      this.displayName === other.displayName &&
      this.monogram === other.monogram &&
      this.faceUrl === other.faceUrl &&
      this.statusText === other.statusText &&
      this.micMuted === other.micMuted &&
      this.isSpeaking === other.isSpeaking &&
      this.accentColor === other.accentColor &&
      this.statusHighlight === other.statusHighlight;
  }
}

@Builder
function buildPipOverlay(params: PipOverlayRenderParams) {
  Stack({ alignContent: Alignment.Center }) {
    Column({ space: 8 }) {
      Stack({ alignContent: Alignment.Center }) {
        Column()
          .width(52)
          .height(52)
          .borderRadius(26)
          .backgroundColor(params.accentColor)
        Text(params.monogram)
          .fontSize(21)
          .fontWeight(FontWeight.Bold)
          .fontColor('#FFFFFFFF')
          .accessibilityLevel('no')
        if (params.faceUrl.length > 0) {
          Image(params.faceUrl)
            .width(52)
            .height(52)
            .borderRadius(26)
            .objectFit(ImageFit.Cover)
            .autoResize(true)
            .accessibilityLevel('no')
        }
      }
      .width(52)
      .height(52)
      .borderRadius(26)
      .clip(true)
      .border({
        width: params.isSpeaking && !params.micMuted ? 2 : 0,
        color: params.isSpeaking && !params.micMuted ? '#FF2DD4BF' : '#00000000'
      })

      Row({ space: 5 }) {
        Column()
          .width(6)
          .height(6)
          .borderRadius(3)
          .backgroundColor(params.micMuted ? '#FFEF4444' : (params.isSpeaking ? '#FF2DD4BF' : '#FF94A3B8'))
          .accessibilityLevel('no')
        Text(params.displayName)
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor('#FFFFFFFF')
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .constraintSize({ maxWidth: '86%' })
      }
      .padding({ left: 8, right: 8, top: 4, bottom: 4 })
      .borderRadius(999)
      .backgroundColor('#AA0B111A')
      .justifyContent(FlexAlign.Center)
      .alignItems(VerticalAlign.Center)
      .constraintSize({ maxWidth: '92%' })

      Text(params.statusText)
        .fontSize(10)
        .fontWeight(FontWeight.Medium)
        .fontColor(params.statusHighlight ? '#FF2DD4BF' : '#FF94A3B8')
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
        .visibility(params.statusText.length > 0 ? Visibility.Visible : Visibility.None)
    }
    .width('100%')
    .height('100%')
    .padding({ left: 10, right: 10 })
    .justifyContent(FlexAlign.Center)
    .alignItems(HorizontalAlign.Center)
    .backgroundColor('#FF141D2B')
    .border({
      width: params.isSpeaking && !params.micMuted ? 2 : 1,
      color: params.isSpeaking && !params.micMuted ? '#FF2DD4BF' : '#24FFFFFF'
    })
    .visibility(params.showPlaceholder ? Visibility.Visible : Visibility.None)
    .hitTestBehavior(HitTestMode.None)
  }
  .width('100%')
  .height('100%')
  .backgroundColor(Color.Transparent)
  .hitTestBehavior(HitTestMode.None)
}

class PipCustomUiHost {
  private rootNode: BuilderNode<[PipOverlayRenderParams]> | null = null;
  private boundUiContext: UIContext | null = null;
  private currentParams: PipOverlayRenderParams = new PipOverlayRenderParams();

  public hasActiveNode(): boolean {
    return this.rootNode !== null;
  }

  public makeNode(uiContext: UIContext | undefined): FrameNode | null {
    const hasPipCtx: boolean = uiContext !== undefined && uiContext !== null;
    let effectiveCtx: UIContext | null = hasPipCtx ? (uiContext as UIContext) : null;
    if (effectiveCtx === null) {
      try {
        const mainWin: window.Window | null = EntryRuntimeBridge.getMainWindow();
        if (mainWin !== null) {
          effectiveCtx = mainWin.getUIContext();
          CohavoraLogger.info(
            LOG_TAG,
            'customUi.makeNode.fallbackCtx',
            `ok=${effectiveCtx !== null ? 1 : 0}`
          );
        }
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'customUi.makeNode.fallbackCtx', err as Object);
        effectiveCtx = null;
      }
    }
    if (effectiveCtx === null) {
      CohavoraLogger.warn(LOG_TAG, 'customUi.makeNode.noCtx', 'both pip and main uiContext null');
      return null;
    }
    this.disposeNode();
    try {
      const node: BuilderNode<[PipOverlayRenderParams]> = new BuilderNode<[PipOverlayRenderParams]>(effectiveCtx);
      node.build(wrapBuilder<[PipOverlayRenderParams]>(buildPipOverlay), this.currentParams.clone());
      this.rootNode = node;
      this.boundUiContext = effectiveCtx;
      const frameNode: FrameNode | null = node.getFrameNode();
      CohavoraLogger.info(
        LOG_TAG,
        'customUi.makeNode',
        `placeholder=${this.currentParams.showPlaceholder ? 1 : 0} hasFrame=${frameNode !== null ? 1 : 0}`
      );
      return frameNode;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'customUi.makeNode', err as Object);
      this.disposeNode();
      return null;
    }
  }

  public updateParams(next: PipOverlayRenderParams): void {
    if (this.currentParams.equals(next)) {
      return;
    }
    const showChanged: boolean = this.currentParams.showPlaceholder !== next.showPlaceholder;
    this.currentParams = next;
    const node: BuilderNode<[PipOverlayRenderParams]> | null = this.rootNode;
    const uiCtx: UIContext | null = this.boundUiContext;
    if (node !== null && uiCtx !== null) {
      const payload: PipOverlayRenderParams = next.clone();
      try {
        uiCtx.runScopedTask(() => {
          node.update(payload);
        });
        if (showChanged) {
          CohavoraLogger.info(LOG_TAG, 'customUi.update', `placeholder=${next.showPlaceholder ? 1 : 0}`);
        }
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'customUi.update', err as Object);
      }
    }
  }

  public disposeNode(): void {
    const node: BuilderNode<[PipOverlayRenderParams]> | null = this.rootNode;
    this.rootNode = null;
    this.boundUiContext = null;
    if (node !== null) {
      try {
        node.dispose();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'customUi.dispose', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }
}

class PipCustomUiNodeController extends NodeController {
  private readonly host: PipCustomUiHost;

  constructor(host: PipCustomUiHost) {
    super();
    this.host = host;
  }

  override makeNode(uiContext: UIContext): FrameNode | null {
    return this.host.makeNode(uiContext);
  }

  override aboutToDisappear(): void {
    this.host.disposeNode();
  }
}

interface PipSurfaceLifecycleHandler {
  onCreated: (surfaceId: string) => void;
  onChanged: (surfaceId: string, width: number, height: number) => void;
  onDestroyed: (surfaceId: string) => void;
}

class PipXComponentController extends XComponentController {
  private readonly handler: PipSurfaceLifecycleHandler;

  constructor(handler: PipSurfaceLifecycleHandler) {
    super();
    this.handler = handler;
  }

  override onSurfaceCreated(surfaceId: string): void {
    this.handler.onCreated(surfaceId);
  }

  override onSurfaceChanged(surfaceId: string, rect: SurfaceRect): void {
    this.handler.onChanged(surfaceId, rect.surfaceWidth, rect.surfaceHeight);
  }

  override onSurfaceDestroyed(surfaceId: string): void {
    this.handler.onDestroyed(surfaceId);
  }
}

/**
 * Plan A HarmonyOS windowing host:
 * 1. `@kit.ArkUI` `PiPWindow` with a dedicated full-size `typeNode.XComponent`
 *    (`VIDEO_MEETING` / `VIDEO_CALL` template with mic/camera/hangup controls).
 * 2. `windowStage.createSubWindow` annotation host (`AnnotationSubWindowController`)
 *    with Draw vs Pass-through touch toggle and strict `destroyWindow()` on exit.
 */
export class PipAndSubWindowController {
  private readonly context: common.UIAbilityContext;
  private readonly annotationController: AnnotationSubWindowController = new AnnotationSubWindowController();
  private pipController: PiPWindow.PiPController | null = null;
  private pipContentNode: typeNode.XComponent | null = null;
  private pipComponentController: PipXComponentController;
  private readonly customUiHost: PipCustomUiHost = new PipCustomUiHost();
  private pipCustomUiController: PipCustomUiNodeController;
  private pipTemplateType: PiPWindow.PiPTemplateType | null = null;
  private pipAutoStartEnabled: boolean = false;
  private pipActive: boolean = false;
  private pipState: PiPWindow.PiPState = PiPWindow.PiPState.STOPPED;
  private manualPipStartInFlight: boolean = false;
  private manualPipSuppressDismissUntilMs: number = 0;
  private pipDismissInFlight: boolean = false;
  private pipSettingAllowed: boolean = true;
  private pipSecureEnabled: boolean = false;
  private pipConfigEpoch: number = 0;
  private pipCreateInFlight: Promise<void> | null = null;

  private surfaceSeq: number = 0;
  private activeSurfaceId: string = '';
  private activeSlotId: string = '';
  private pendingSurfaceId: string = '';
  private pendingAttachTimerId: number = -1;
  private boundTargetKey: string = '';
  private boundRoomHandle: number = 0;
  private currentTarget: PipVideoTarget | null = null;
  private currentOverlayState: PipOverlayState | null = null;
  private firstFrameRenderedForKey: string = '';
  private lastContentW: number = 0;
  private lastContentH: number = 0;
  private frameDrivenSizeForKey: string = '';

  public onPipMicToggle: () => void = () => {};
  public onPipCameraSwitch: () => void = () => {};
  public onPipHangup: () => void = () => {};
  public onPipActiveChanged: (active: boolean) => void = (_active: boolean) => {};

  constructor(context: common.UIAbilityContext) {
    this.context = context;
    this.pipCustomUiController = new PipCustomUiNodeController(this.customUiHost);
    this.pipComponentController = new PipXComponentController({
      onCreated: (surfaceId: string): void => {
        this.handleSurfaceCreated(surfaceId);
      },
      onChanged: (surfaceId: string, width: number, height: number): void => {
        this.handleSurfaceChanged(surfaceId, width, height);
      },
      onDestroyed: (surfaceId: string): void => {
        this.handleSurfaceDestroyed(surfaceId);
      }
    });
  }

  private updatePipActive(active: boolean): void {
    if (this.pipActive === active) {
      return;
    }
    this.pipActive = active;
    this.onPipActiveChanged(active);
  }

  public isPipActive(): boolean {
    return this.pipActive;
  }

  public isPipActiveOrPending(): boolean {
    return this.pipActive || this.pipCreateInFlight !== null;
  }

  public getAnnotationController(): AnnotationSubWindowController {
    return this.annotationController;
  }

  public setOverlayState(state: PipOverlayState | null): void {
    this.currentOverlayState = state;
    this.syncCustomUiOverlay();
  }

  private shouldShowPlaceholder(): boolean {
    return this.currentTarget === null ||
      this.boundTargetKey.length === 0 ||
      this.firstFrameRenderedForKey !== this.boundTargetKey;
  }

  private syncCustomUiOverlay(): void {
    const params: PipOverlayRenderParams = new PipOverlayRenderParams();
    params.showPlaceholder = this.shouldShowPlaceholder();
    if (this.currentOverlayState !== null) {
      const name: string = this.currentOverlayState.displayName.trim();
      params.displayName = name.length > 0 ? name : 'Cohavora';
      params.monogram = extractOverlayMonogram(params.displayName);
      params.faceUrl = this.currentOverlayState.faceUrl.trim();
      params.statusText = this.currentOverlayState.statusText;
      params.micMuted = this.currentOverlayState.micMuted;
      params.isSpeaking = this.currentOverlayState.isSpeaking;
      params.accentColor = this.currentOverlayState.accentColor.length > 0
        ? this.currentOverlayState.accentColor
        : '#FF14B8A6';
      params.statusHighlight = this.currentOverlayState.statusHighlight;
    }
    this.customUiHost.updateParams(params);
  }

  public setVideoTarget(target: PipVideoTarget | null): void {
    this.currentTarget = target;
    if (target === null) {
      this.firstFrameRenderedForKey = '';
    }
    if (
      this.pipContentNode !== null &&
      !this.pipContentNode.isDisposed() &&
      target !== null &&
      target.isSecure !== this.pipSecureEnabled
    ) {
      try {
        this.pipContentNode.attribute.enableSecure(target.isSecure);
        this.pipSecureEnabled = target.isSecure;
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'setVideoTarget.enableSecure', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.reconcileTargetBinding(false);
    this.syncCustomUiOverlay();
  }

  private clearPendingAttachTimer(): void {
    if (this.pendingAttachTimerId >= 0) {
      clearTimeout(this.pendingAttachTimerId);
      this.pendingAttachTimerId = -1;
    }
  }

  private attachNativeSurface(surfaceId: string): void {
    if (surfaceId.length === 0) {
      return;
    }
    if (this.pipController === null && this.pipCreateInFlight === null) {
      return;
    }
    if (surfaceId === this.activeSurfaceId && this.activeSlotId.length > 0) {
      this.clearPendingAttachTimer();
      this.pendingSurfaceId = '';
      this.reconcileTargetBinding(false);
      return;
    }
    this.teardownNativeSurface();
    if (deviceInfo.sdkApiVersion >= 22) {
      try {
        this.pipComponentController.setXComponentSurfaceConfig({ isOpaque: true });
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'setSurfaceConfig', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.surfaceSeq += 1;
    const slotId: string = `${PIP_SURFACE_COMPONENT_ID}_${this.surfaceSeq}`;
    let attached: boolean = false;
    try {
      attached = KernelNativeBridge.attachXComponentSurface(slotId, surfaceId);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'attachXComponentSurface', err as Object);
      attached = false;
    }
    if (!attached) {
      CohavoraLogger.warn(LOG_TAG, 'attachXComponentSurface.false', slotId);
      return;
    }
    CohavoraLogger.info(LOG_TAG, 'onSurfaceCreated', `slot=${slotId} attached=1`);
    this.activeSlotId = slotId;
    this.activeSurfaceId = surfaceId;
    try {
      KernelNativeBridge.setXComponentFrameSizeCallback(
        slotId,
        (w: number, h: number): void => {
          this.handleFrameSizeChanged(slotId, w, h);
        }
      );
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'setFrameSizeCallback', err as Object);
    }
    this.reconcileTargetBinding(true);
  }

  private handleSurfaceCreated(surfaceId: string): void {
    if (surfaceId.length === 0) {
      return;
    }
    if (this.pipController === null && this.pipCreateInFlight === null) {
      return;
    }
    if (surfaceId === this.activeSurfaceId && this.activeSlotId.length > 0) {
      this.reconcileTargetBinding(false);
      return;
    }
    if (surfaceId === this.pendingSurfaceId && this.pendingAttachTimerId >= 0) {
      return;
    }
    this.teardownNativeSurface();
    if (deviceInfo.sdkApiVersion >= 22) {
      try {
        this.pipComponentController.setXComponentSurfaceConfig({ isOpaque: true });
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'setSurfaceConfig', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    // Defer EGL attach until onSurfaceChanged delivers a non-zero SurfaceRect so
    // cold-start PiP XComponent surfaces do not lock EGLSurface to 0x0.
    this.pendingSurfaceId = surfaceId;
    this.pendingAttachTimerId = setTimeout(() => {
      this.pendingAttachTimerId = -1;
      if (this.pipController === null && this.pipCreateInFlight === null) {
        this.pendingSurfaceId = '';
        return;
      }
      if (this.pendingSurfaceId === surfaceId && this.activeSlotId.length === 0) {
        this.attachNativeSurface(surfaceId);
      }
    }, 250);
  }

  private handleSurfaceChanged(surfaceId: string, width: number, height: number): void {
    if (surfaceId.length === 0) {
      return;
    }
    if (this.pipController === null && this.pipCreateInFlight === null) {
      return;
    }
    const hasValidSize: boolean = width > 0 && height > 0;
    if (hasValidSize && (surfaceId !== this.activeSurfaceId || this.activeSlotId.length === 0)) {
      this.attachNativeSurface(surfaceId);
    }
    if (this.activeSlotId.length > 0 && surfaceId === this.activeSurfaceId) {
      CohavoraLogger.info(
        LOG_TAG,
        'onSurfaceChanged',
        `slot=${this.activeSlotId} rect=${Math.round(width)}x${Math.round(height)}`
      );
      try {
        KernelNativeBridge.updateXComponentSurfaceSize(this.activeSlotId, width, height);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'updateSurfaceSize', CohavoraLogger.formatSafeError(err as Object));
      }
      this.reconcileTargetBinding(false);
    }
  }

  private handleSurfaceDestroyed(surfaceId: string): void {
    if (surfaceId.length > 0 && (surfaceId === this.activeSurfaceId || surfaceId === this.pendingSurfaceId)) {
      this.teardownNativeSurface();
    }
  }

  private teardownNativeSurface(): void {
    this.clearPendingAttachTimer();
    this.pendingSurfaceId = '';
    const slotId: string = this.activeSlotId;
    const roomHandle: number = this.boundRoomHandle;
    const hadBound: boolean = this.boundTargetKey.length > 0;
    this.activeSlotId = '';
    this.activeSurfaceId = '';
    this.boundTargetKey = '';
    this.boundRoomHandle = 0;
    this.frameDrivenSizeForKey = '';
    this.firstFrameRenderedForKey = '';
    this.syncCustomUiOverlay();
    if (slotId.length === 0) {
      return;
    }
    if (hadBound) {
      try {
        KernelNativeBridge.unbindXComponentSurface(roomHandle, slotId);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'teardown.unbind', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    try {
      KernelNativeBridge.setXComponentFrameSizeCallback(slotId, null);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'teardown.clearSizeCb', CohavoraLogger.formatSafeError(err as Object));
    }
    try {
      KernelNativeBridge.detachXComponentSurface(slotId);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'teardown.detach', CohavoraLogger.formatSafeError(err as Object));
    }
    try {
      KernelNativeBridge.unregisterXComponentSurface(slotId);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'teardown.unregister', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private buildTargetKey(slotId: string, target: PipVideoTarget): string {
    const effectiveTrackSid: string = target.isLocalCamera ? '' : target.trackSid;
    return `${slotId}|${target.roomHandle}|${target.participantIdentity}|${effectiveTrackSid}|` +
      `${target.trackSource}|${target.isLocalCamera ? 1 : 0}|${target.mirrorHorizontal ? 1 : 0}`;
  }

  private reconcileTargetBinding(force: boolean = false): void {
    if (this.activeSlotId.length === 0 || this.activeSurfaceId.length === 0) {
      return;
    }
    const target: PipVideoTarget | null = this.currentTarget;
    if (
      target === null ||
      (!target.isLocalCamera && (target.roomHandle <= 0 || target.participantIdentity.length === 0))
    ) {
      if (this.boundTargetKey.length > 0) {
        try {
          KernelNativeBridge.unbindXComponentSurface(this.boundRoomHandle, this.activeSlotId);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'reconcile.unbind', CohavoraLogger.formatSafeError(err as Object));
        }
        this.boundTargetKey = '';
        this.boundRoomHandle = 0;
        this.frameDrivenSizeForKey = '';
      }
      this.firstFrameRenderedForKey = '';
      this.syncCustomUiOverlay();
      CohavoraLogger.info(LOG_TAG, 'reconcileTargetBinding', `slot=${this.activeSlotId} target=none`);
      return;
    }
    const nextKey: string = this.buildTargetKey(this.activeSlotId, target);
    if (!force && nextKey === this.boundTargetKey) {
      return;
    }
    try {
      KernelNativeBridge.setXComponentRenderOptions(this.activeSlotId, target.mirrorHorizontal, true);
      KernelNativeBridge.bindXComponentSurface(
        target.roomHandle,
        this.activeSlotId,
        target.participantIdentity,
        target.trackSid,
        target.trackSource,
        target.isLocalCamera
      );
      if (nextKey !== this.boundTargetKey) {
        this.frameDrivenSizeForKey = '';
        this.firstFrameRenderedForKey = '';
      }
      this.boundTargetKey = nextKey;
      this.boundRoomHandle = target.roomHandle;
      this.syncCustomUiOverlay();
      CohavoraLogger.info(
        LOG_TAG,
        'reconcileTargetBinding',
        `slot=${this.activeSlotId} isLocal=${target.isLocalCamera ? 1 : 0} src=${target.trackSource} room=${target.roomHandle > 0 ? 1 : 0}`
      );
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'reconcileTargetBinding', err as Object);
    }
  }

  private handleFrameSizeChanged(slotId: string, w: number, h: number): void {
    if (slotId !== this.activeSlotId || w <= 0 || h <= 0) {
      return;
    }
    if (this.boundTargetKey.length > 0 && this.firstFrameRenderedForKey !== this.boundTargetKey) {
      this.firstFrameRenderedForKey = this.boundTargetKey;
      this.syncCustomUiOverlay();
    }
    if (this.pipController === null) {
      return;
    }
    const rw: number = Math.round(w);
    const rh: number = Math.round(h);
    if (rw <= 0 || rh <= 0) {
      return;
    }
    if (rw !== this.lastContentW || rh !== this.lastContentH) {
      try {
        this.pipController.updateContentSize(rw, rh);
        this.lastContentW = rw;
        this.lastContentH = rh;
        this.frameDrivenSizeForKey = this.boundTargetKey;
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'handleFrameSizeChanged', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  private tryAttachSurfaceFallback(): void {
    if (this.activeSurfaceId.length > 0 || this.pendingSurfaceId.length > 0) {
      return;
    }
    try {
      const sid: string = this.pipComponentController.getXComponentSurfaceId();
      if (sid.length > 0) {
        this.handleSurfaceCreated(sid);
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'tryAttachSurfaceFallback', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private resolveUiContext(): UIContext | null {
    const mainWin: window.Window | null = EntryRuntimeBridge.getMainWindow();
    if (mainWin === null) {
      return null;
    }
    try {
      return mainWin.getUIContext();
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'resolveUiContext', err as Object);
      return null;
    }
  }

  private ensureContentNode(uiCtx: UIContext): typeNode.XComponent {
    if (this.pipContentNode !== null && !this.pipContentNode.isDisposed()) {
      return this.pipContentNode;
    }
    const node: typeNode.XComponent = typeNode.createNode(uiCtx, 'XComponent', {
      type: XComponentType.SURFACE,
      controller: this.pipComponentController
    });
    const secure: boolean = this.currentTarget !== null ? this.currentTarget.isSecure : false;
    node.attribute.width('100%').height('100%').enableSecure(secure);
    this.pipSecureEnabled = secure;
    this.pipContentNode = node;
    return node;
  }

  private disposeContentNode(): void {
    if (this.pipContentNode === null) {
      return;
    }
    const node: typeNode.XComponent = this.pipContentNode;
    this.pipContentNode = null;
    this.pipSecureEnabled = false;
    try {
      if (!node.isDisposed()) {
        node.dispose();
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'disposeContentNode', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private async createPipControllerInternal(
    targetTemplate: PiPWindow.PiPTemplateType,
    isDirectCall: boolean,
    contentW: number,
    contentH: number,
    createEpoch: number
  ): Promise<void> {
    const uiCtx: UIContext | null = this.resolveUiContext();
    if (uiCtx === null) {
      CohavoraLogger.debug(LOG_TAG, 'createPipControllerInternal', 'uiContext not ready');
      return;
    }
    let createdCtrl: PiPWindow.PiPController | null = null;
    try {
      const contentNode: typeNode.XComponent = this.ensureContentNode(uiCtx);
      const controlGroups: Array<PiPWindow.PiPControlGroup> = isDirectCall
        ? [
          PiPWindow.VideoCallControlGroup.MICROPHONE_SWITCH,
          PiPWindow.VideoCallControlGroup.CAMERA_SWITCH,
          PiPWindow.VideoCallControlGroup.HANG_UP_BUTTON
        ]
        : [
          PiPWindow.VideoMeetingControlGroup.MICROPHONE_SWITCH,
          PiPWindow.VideoMeetingControlGroup.CAMERA_SWITCH,
          PiPWindow.VideoMeetingControlGroup.HANG_UP_BUTTON
        ];
      this.pipCustomUiController = new PipCustomUiNodeController(this.customUiHost);
      const config: PiPWindow.PiPConfiguration = {
        context: this.context,
        componentController: this.pipComponentController,
        templateType: targetTemplate,
        contentWidth: contentW,
        contentHeight: contentH,
        controlGroups: controlGroups,
        customUIController: this.pipCustomUiController
      };
      if (deviceInfo.sdkApiVersion >= 22) {
        config.cornerAdsorptionEnabled = true;
      }
      const ctrl: PiPWindow.PiPController = await PiPWindow.create(config, contentNode);
      createdCtrl = ctrl;
      if (this.pipConfigEpoch !== createEpoch) {
        try {
          ctrl.setAutoStartEnabled(false);
        } catch (_err) {
        }
        try {
          await ctrl.stopPiP();
        } catch (_stopErr) {
        }
        return;
      }
      this.pipController = ctrl;
      this.pipTemplateType = targetTemplate;
      this.lastContentW = contentW;
      this.lastContentH = contentH;
      this.frameDrivenSizeForKey = '';
      if (deviceInfo.sdkApiVersion >= 20) {
        try {
          this.pipSettingAllowed = await ctrl.getPiPSettingSwitch();
        } catch (_swErr) {
          this.pipSettingAllowed = true;
        }
      } else {
        this.pipSettingAllowed = true;
      }
      if (this.pipConfigEpoch !== createEpoch || this.pipController !== ctrl) {
        return;
      }
      ctrl.on('controlEvent', (control: PiPWindow.ControlEventParam) => {
        if (control.controlType === PiPWindow.PiPControlType.MICROPHONE_SWITCH) {
          this.onPipMicToggle();
        } else if (control.controlType === PiPWindow.PiPControlType.CAMERA_SWITCH) {
          this.onPipCameraSwitch();
        } else if (control.controlType === PiPWindow.PiPControlType.HANG_UP_BUTTON) {
          this.onPipHangup();
        }
      });
      ctrl.on('stateChange', (state: PiPWindow.PiPState, reason: string) => {
        CohavoraLogger.info(LOG_TAG, 'stateChange', `state=${state}`);
        this.pipState = state;
        if (state === PiPWindow.PiPState.ABOUT_TO_START || state === PiPWindow.PiPState.STARTED) {
          this.updatePipActive(true);
          this.tryAttachSurfaceFallback();
          this.reconcileTargetBinding(false);
          this.syncCustomUiOverlay();
          if (state === PiPWindow.PiPState.STARTED && !this.customUiHost.hasActiveNode()) {
            try {
              CohavoraLogger.info(LOG_TAG, 'customUi.triggerRebuild', '1');
              this.pipCustomUiController.rebuild();
            } catch (err) {
              CohavoraLogger.warn(LOG_TAG, 'customUi.triggerRebuild', err as Object);
            }
          }
        } else if (state === PiPWindow.PiPState.ABOUT_TO_STOP || state === PiPWindow.PiPState.ABOUT_TO_RESTORE) {
          this.updatePipActive(false);
        } else if (state === PiPWindow.PiPState.STOPPED || state === PiPWindow.PiPState.ERROR) {
          if (state === PiPWindow.PiPState.ERROR) {
            CohavoraLogger.warn(LOG_TAG, 'stateChange.ERROR', reason);
          }
          this.updatePipActive(false);
          this.teardownNativeSurface();
          this.customUiHost.disposeNode();
        }
      });
      if (deviceInfo.sdkApiVersion >= 22) {
        try {
          ctrl.on('activeStatusChange', (active: boolean) => {
            this.updatePipActive(active);
          });
        } catch (_actErr) {
        }
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'createPipControllerInternal', err as Object);
      if (createdCtrl === null && this.pipConfigEpoch === createEpoch) {
        this.pipController = null;
        this.pipTemplateType = null;
        this.pipState = PiPWindow.PiPState.STOPPED;
        this.manualPipStartInFlight = false;
        this.manualPipSuppressDismissUntilMs = 0;
        this.pipDismissInFlight = false;
        this.disposeContentNode();
        this.updatePipActive(false);
      }
    }
  }

  public async ensurePipConfigured(
    inMeeting: boolean,
    connected: boolean,
    isSharingLocalScreen: boolean,
    hasRemoteShare: boolean,
    micMuted: boolean,
    isDirectCall: boolean = false,
    cameraOn: boolean = true
  ): Promise<void> {
    let pipSupported: boolean = false;
    try {
      pipSupported = PiPWindow.isPiPEnabled();
    } catch (_err) {
      pipSupported = false;
    }
    if (!pipSupported) {
      this.updatePipActive(false);
      return;
    }
    const targetTemplate: PiPWindow.PiPTemplateType = isDirectCall
      ? PiPWindow.PiPTemplateType.VIDEO_CALL
      : PiPWindow.PiPTemplateType.VIDEO_MEETING;
    if (this.pipController !== null && this.pipTemplateType !== targetTemplate) {
      await this.stopPip();
    }

    const shouldAuto: boolean = PipPolicy.shouldEnterPipOnBackground(
      inMeeting,
      connected,
      isSharingLocalScreen
    );
    const aspect: PipRationalAspect = PipPolicy.resolveAspectRatio(hasRemoteShare, !hasRemoteShare);
    const contentW: number = aspect.numerator * 120;
    const contentH: number = aspect.denominator * 120;

    if (this.pipController === null && inMeeting && connected) {
      if (this.pipCreateInFlight === null) {
        const createEpoch: number = this.pipConfigEpoch;
        const p: Promise<void> = this.createPipControllerInternal(
          targetTemplate,
          isDirectCall,
          contentW,
          contentH,
          createEpoch
        ).finally(() => {
          if (this.pipCreateInFlight === p) {
            this.pipCreateInFlight = null;
          }
        });
        this.pipCreateInFlight = p;
      }
      await this.pipCreateInFlight;
    }

    if (this.pipController !== null) {
      try {
        const effectiveAuto: boolean = shouldAuto && this.pipSettingAllowed;
        if (this.pipAutoStartEnabled !== effectiveAuto) {
          this.pipController.setAutoStartEnabled(effectiveAuto);
          this.pipAutoStartEnabled = effectiveAuto;
        }
        if (this.frameDrivenSizeForKey.length === 0 && (contentW !== this.lastContentW || contentH !== this.lastContentH)) {
          this.pipController.updateContentSize(contentW, contentH);
          this.lastContentW = contentW;
          this.lastContentH = contentH;
        }
        this.pipController.updatePiPControlStatus(
          PiPWindow.PiPControlType.MICROPHONE_SWITCH,
          micMuted ? PiPWindow.PiPControlStatus.CLOSE : PiPWindow.PiPControlStatus.OPEN
        );
        this.pipController.updatePiPControlStatus(
          PiPWindow.PiPControlType.CAMERA_SWITCH,
          cameraOn ? PiPWindow.PiPControlStatus.OPEN : PiPWindow.PiPControlStatus.CLOSE
        );
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'ensurePipConfigured.update', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public notifyHostBackgrounded(): void {
    this.manualPipSuppressDismissUntilMs = 0;
  }

  private async minimizeHostAbilityForPip(): Promise<void> {
    if (deviceInfo.deviceType === '2in1') {
      const mainWin: window.Window | null = EntryRuntimeBridge.getMainWindow();
      if (mainWin !== null) {
        try {
          await mainWin.minimize();
          return;
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'minimizeHost.minimize2in1', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    }
    try {
      await this.context.moveAbilityToBackground();
      return;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'minimizeHost.moveBg', CohavoraLogger.formatSafeError(err as Object));
    }
    const mainWin: window.Window | null = EntryRuntimeBridge.getMainWindow();
    if (mainWin !== null) {
      try {
        await mainWin.minimize();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'minimizeHost.fallbackMinimize', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public dismissActivePipForForeground(): void {
    if (this.manualPipStartInFlight || this.pipDismissInFlight) {
      return;
    }
    if (Date.now() < this.manualPipSuppressDismissUntilMs) {
      return;
    }
    const ctrl: PiPWindow.PiPController | null = this.pipController;
    if (ctrl === null) {
      return;
    }
    const isShowingOrStarting: boolean =
      this.pipActive ||
      this.pipState === PiPWindow.PiPState.ABOUT_TO_START ||
      this.pipState === PiPWindow.PiPState.STARTED;
    if (!isShowingOrStarting) {
      return;
    }
    this.pipDismissInFlight = true;
    CohavoraLogger.info(LOG_TAG, 'dismissActivePipForForeground', `state=${this.pipState}`);
    ctrl.stopPiP()
      .catch((err: Object) => {
        CohavoraLogger.debug(
          LOG_TAG,
          'dismissActivePipForForeground.stop',
          CohavoraLogger.formatSafeError(err)
        );
      })
      .finally(() => {
        this.pipDismissInFlight = false;
      });
  }

  public async startManualPip(): Promise<boolean> {
    if (this.manualPipStartInFlight) {
      return true;
    }
    if (this.pipCreateInFlight !== null) {
      await this.pipCreateInFlight;
    }
    if (this.pipController === null) {
      CohavoraLogger.warn(LOG_TAG, 'startManualPip', 'pipController is null');
      return false;
    }
    this.manualPipStartInFlight = true;
    this.manualPipSuppressDismissUntilMs = Date.now() + 600;
    try {
      const alreadyShowing: boolean =
        this.pipActive ||
        this.pipState === PiPWindow.PiPState.ABOUT_TO_START ||
        this.pipState === PiPWindow.PiPState.STARTED;
      if (!alreadyShowing) {
        await this.pipController.startPiP();
      }
      this.manualPipSuppressDismissUntilMs = Date.now() + 600;
      await this.minimizeHostAbilityForPip();
      return true;
    } catch (err) {
      this.manualPipSuppressDismissUntilMs = 0;
      CohavoraLogger.warn(LOG_TAG, 'startManualPip', err as Object);
      return false;
    } finally {
      this.manualPipStartInFlight = false;
    }
  }

  public async stopPip(): Promise<void> {
    this.pipConfigEpoch += 1;
    const stopEpoch: number = this.pipConfigEpoch;
    this.teardownNativeSurface();
    const ctrl: PiPWindow.PiPController | null = this.pipController;
    this.pipController = null;
    this.pipTemplateType = null;
    this.pipAutoStartEnabled = false;
    this.pipState = PiPWindow.PiPState.STOPPED;
    this.manualPipStartInFlight = false;
    this.manualPipSuppressDismissUntilMs = 0;
    this.pipDismissInFlight = false;
    const inFlight: Promise<void> | null = this.pipCreateInFlight;
    if (inFlight !== null) {
      try {
        await inFlight;
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopPip.inFlight', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    const effectiveCtrl: PiPWindow.PiPController | null =
      ctrl !== null ? ctrl : (this.pipConfigEpoch === stopEpoch ? this.pipController : null);
    if (effectiveCtrl !== null && effectiveCtrl === this.pipController) {
      this.pipController = null;
    }
    if (effectiveCtrl !== null) {
      try {
        effectiveCtrl.setAutoStartEnabled(false);
        await effectiveCtrl.stopPiP();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopPip.stop', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        effectiveCtrl.off('controlEvent');
        effectiveCtrl.off('stateChange');
        if (deviceInfo.sdkApiVersion >= 22) {
          effectiveCtrl.off('activeStatusChange');
        }
      } catch (_err) {
      }
    }
    if (this.pipConfigEpoch === stopEpoch && this.pipController === null && this.pipCreateInFlight === null) {
      this.teardownNativeSurface();
      this.customUiHost.disposeNode();
      this.disposeContentNode();
      this.lastContentW = 0;
      this.lastContentH = 0;
      this.frameDrivenSizeForKey = '';
      this.updatePipActive(false);
    }
  }

  public async openSubWindowAnnotation(windowStage: window.WindowStage | null): Promise<boolean> {
    if (windowStage === null) {
      return false;
    }
    return this.annotationController.open(
      windowStage,
      'pages/AnnotationSubWindowPage',
      'pages/AnnotationToolbarWindowPage',
      this.context
    );
  }

  public async closeSubWindowAnnotation(): Promise<void> {
    await this.annotationController.close();
  }

  public async cleanupAll(): Promise<void> {
    await this.closeSubWindowAnnotation();
    await this.stopPip();
  }
}
