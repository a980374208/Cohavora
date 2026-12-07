// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { KernelNativeBridge } from './KernelNativeBridge';
import { BusinessNativeBridge } from './BusinessNativeBridge';
import {
  KernelCapabilitySummary,
  KernelVideoEncoderPreference,
  NativeCapabilities,
  NativeVideoEncoderCapabilities
} from './NativeAbiContract';

/**
 * Queries capability, ABI version, E2EE availability, and AVCodec/X264 encoder preference
 * directly from libcohavora_ohos_napi.so without ArkTS fallbacks.
 */
export class KernelInfoProvider {
  public static getCapabilitiesSummary(): KernelCapabilitySummary {
    const abiVersion: number = KernelNativeBridge.verifyAbiCompatibility();
    const abiTag: string = KernelNativeBridge.abiTag();
    const businessAbiVersion: number = BusinessNativeBridge.verifyBusinessAbiCompatibility();
    const businessAbiTag: string = BusinessNativeBridge.businessAbiTag();
    const caps: NativeCapabilities = KernelNativeBridge.capabilities();
    const encoderCaps: NativeVideoEncoderCapabilities = KernelNativeBridge.getVideoEncoderCapabilities();
    const e2eeBackendAvailable: boolean = KernelNativeBridge.e2eeBackendAvailable();

    return {
      abiVersion: abiVersion,
      abiTag: abiTag,
      businessAbiVersion: businessAbiVersion,
      businessAbiTag: businessAbiTag,
      supportsAudio: caps.supportsAudio,
      supportsVideo: caps.supportsVideo,
      supportsScreenShare: caps.supportsScreenShare,
      supportsDataChannel: caps.supportsDataChannel,
      supportsE2ee: caps.supportsE2ee,
      supportsWhiteboard: caps.supportsWhiteboard,
      supportsVirtualBackground: caps.supportsVirtualBackground,
      e2eeBackendAvailable: e2eeBackendAvailable,
      avcodecOhosAvailable: encoderCaps.avcodecOhosAvailable,
      activeVideoCodec: encoderCaps.activeCodec,
      videoEncoderSummary: encoderCaps.encoderSummary,
      videoDecoderSummary: encoderCaps.decoderSummary,
      hwAvcName: encoderCaps.hwH264Name,
      hwHevcName: encoderCaps.hwH265Name
    };
  }

  public static setVideoEncoderPreference(preference: KernelVideoEncoderPreference): void {
    KernelNativeBridge.setVideoEncoderPreference(preference);
  }

  public static getVideoEncoderCapabilities(): NativeVideoEncoderCapabilities {
    return KernelNativeBridge.getVideoEncoderCapabilities();
  }
}
