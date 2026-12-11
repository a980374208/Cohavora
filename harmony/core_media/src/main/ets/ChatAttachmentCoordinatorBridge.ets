// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { fileIo } from '@kit.CoreFileKit';
import {
  BusinessNativeBridge,
  CohavoraLogger,
  NativeAttachmentRecoveryResult,
  NativeAttachmentStepListResult,
  NativeChatAttachmentValidation,
  NativeInboundTransferKey,
  NativeOutboundCancelResult,
  NativeOutboundEnqueueResult,
  NativeOutboundPollResult,
  NativeOutboundResumeResult,
  NativeParticipantIdentityKey
} from 'core_kernel';
import { ChatAttachmentMetadata } from 'core_model';
import { util } from '@kit.ArkTS';

const LOG_TAG: string = 'ChatAttachmentBridge';

export const TOPIC_CHAT_DATA: string = 'chat';
const DEFAULT_MAX_ATTACHMENT_BYTES: number = 25 * 1024 * 1024;

/**
 * Validates chat attachments and computes SHA-256 / Base64 envelopes via C11 business ABI.
 */
export class ChatAttachmentCoordinatorBridge {
  public static validateFile(
    filePath: string,
    mimeType: string,
    maxBytes: number = DEFAULT_MAX_ATTACHMENT_BYTES
  ): NativeChatAttachmentValidation {
    return BusinessNativeBridge.chatAttachmentValidateAndHash(filePath, mimeType, maxBytes);
  }

  public static async validateFileAsync(
    filePath: string,
    mimeType: string,
    maxBytes: number = DEFAULT_MAX_ATTACHMENT_BYTES
  ): Promise<NativeChatAttachmentValidation> {
    return BusinessNativeBridge.chatAttachmentValidateAndHashAsync(filePath, mimeType, maxBytes);
  }

  public static buildMetadata(
    filePath: string,
    fileName: string,
    mimeType: string,
    maxBytes: number = DEFAULT_MAX_ATTACHMENT_BYTES
  ): ChatAttachmentMetadata | null {
    const result: NativeChatAttachmentValidation = ChatAttachmentCoordinatorBridge.validateFile(
      filePath,
      mimeType,
      maxBytes
    );
    if (!result.valid) {
      return null;
    }
    return {
      attachmentId: util.generateRandomUUID(true),
      fileName: fileName,
      mimeType: result.mimeType.length > 0 ? result.mimeType : mimeType,
      sizeBytes: result.sizeBytes,
      sha256Hex: result.sha256Hex,
      localUri: filePath,
      thumbnailBase64: result.base64Preview
    };
  }

  public static async buildMetadataAsync(
    filePath: string,
    fileName: string,
    mimeType: string,
    maxBytes: number = DEFAULT_MAX_ATTACHMENT_BYTES
  ): Promise<ChatAttachmentMetadata | null> {
    const result: NativeChatAttachmentValidation = await ChatAttachmentCoordinatorBridge.validateFileAsync(
      filePath,
      mimeType,
      maxBytes
    );
    if (!result.valid) {
      return null;
    }
    return {
      attachmentId: util.generateRandomUUID(true),
      fileName: fileName,
      mimeType: result.mimeType.length > 0 ? result.mimeType : mimeType,
      sizeBytes: result.sizeBytes,
      sha256Hex: result.sha256Hex,
      localUri: filePath,
      thumbnailBase64: result.base64Preview
    };
  }

  public static sha256Hex(payload: ArrayBuffer): string {
    return BusinessNativeBridge.chatAttachmentSha256Hex(payload);
  }

  public static encodeBase64(payload: ArrayBuffer): string {
    return BusinessNativeBridge.chatAttachmentBase64Encode(payload);
  }

  public static decodeBase64(encoded: string): ArrayBuffer {
    return BusinessNativeBridge.chatAttachmentBase64Decode(encoded);
  }
}

export class ChatTransferSession {
  private assemblerHandle: number = 0;
  private outboundHandle: number = 0;
  private readonly coordinatorSession: number = Date.now();
  private encryptionRevision: number = 0;

  constructor() {
    this.assemblerHandle = BusinessNativeBridge.attachmentAssemblerCreate();
    this.outboundHandle = BusinessNativeBridge.outboundQueueCreate();
  }

  public destroy(): void {
    if (this.assemblerHandle > 0) {
      const h: number = this.assemblerHandle;
      this.assemblerHandle = 0;
      try {
        BusinessNativeBridge.attachmentAssemblerClearAll(h);
        BusinessNativeBridge.attachmentAssemblerDestroy(h);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'destroy.assembler', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    if (this.outboundHandle > 0) {
      const h: number = this.outboundHandle;
      this.outboundHandle = 0;
      try {
        BusinessNativeBridge.outboundQueueClearAll(h);
        BusinessNativeBridge.outboundQueueDestroy(h);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'destroy.outboundQueue', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public onEncryptionChanged(): NativeAttachmentStepListResult | null {
    this.encryptionRevision++;
    if (this.assemblerHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.attachmentAssemblerOnEncryptionChanged(this.assemblerHandle);
  }

  public hasPendingPrimaryCommit(transferId: string): boolean {
    if (this.outboundHandle <= 0 || transferId.length === 0) {
      return false;
    }
    return BusinessNativeBridge.outboundQueueHasPendingPrimaryCommit(this.outboundHandle, transferId);
  }

  public async enqueueOutboundFileAsync(
    messageId: string,
    attachment: ChatAttachmentMetadata,
    seq: number,
    recipientIdentity: string,
    authorizedRecipients: Array<string>
  ): Promise<NativeOutboundEnqueueResult | null> {
    if (this.outboundHandle <= 0 || attachment.localUri.length === 0) {
      return null;
    }
    try {
      const stat: fileIo.Stat = await fileIo.stat(attachment.localUri);
      if (stat.size <= 0 || stat.size > DEFAULT_MAX_ATTACHMENT_BYTES) {
        return null;
      }
      const f: fileIo.File = await fileIo.open(attachment.localUri, fileIo.OpenMode.READ_ONLY);
      let data: ArrayBuffer;
      try {
        data = new ArrayBuffer(stat.size);
        await fileIo.read(f.fd, data);
      } finally {
        await fileIo.close(f);
      }
      if (this.outboundHandle <= 0) {
        return null;
      }
      return BusinessNativeBridge.outboundQueueEnqueue(
        this.outboundHandle,
        messageId,
        attachment.mimeType,
        attachment.fileName,
        data,
        seq,
        recipientIdentity,
        authorizedRecipients,
        Date.now()
      );
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'enqueueOutboundFileAsync', err as Object);
      return null;
    }
  }

  public pollNextPacket(nowMs: number, bufferedBytes: number, peers: Array<string>): NativeOutboundPollResult | null {
    if (this.outboundHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.outboundQueuePollNextPacket(this.outboundHandle, nowMs, bufferedBytes, peers);
  }

  public markPacketSent(nowMs: number): void {
    if (this.outboundHandle > 0) {
      BusinessNativeBridge.outboundQueueMarkCurrentPacketSent(this.outboundHandle, nowMs);
    }
  }

  public handleResumeRequest(
    senderIdentity: string,
    localIdentity: string,
    rawJson: string,
    nowMs: number
  ): NativeOutboundResumeResult | null {
    if (this.outboundHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.outboundQueueHandleResumeRequestRaw(
      this.outboundHandle,
      senderIdentity,
      localIdentity,
      rawJson,
      nowMs
    );
  }

  public cancelOutboundById(id: string): NativeOutboundCancelResult | null {
    if (this.outboundHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.outboundQueueCancelById(this.outboundHandle, id);
  }

  public pruneOutboundCache(nowMs: number): void {
    if (this.outboundHandle > 0) {
      BusinessNativeBridge.outboundQueuePruneCache(this.outboundHandle, nowMs);
    }
  }

  public onMediaPacketRaw(
    senderKey: NativeParticipantIdentityKey,
    senderName: string,
    localIdentity: string,
    rawJson: string,
    nowMs: number
  ): NativeAttachmentStepListResult | null {
    if (this.assemblerHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.attachmentAssemblerOnMediaPacketRaw(
      this.assemblerHandle,
      this.coordinatorSession,
      this.encryptionRevision,
      senderKey,
      senderName,
      localIdentity,
      rawJson,
      nowMs
    );
  }

  public onMediaUnavailable(
    senderKey: NativeParticipantIdentityKey,
    wireTransferId: string,
    nowMs: number
  ): NativeAttachmentStepListResult | null {
    if (this.assemblerHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.attachmentAssemblerOnMediaUnavailable(
      this.assemblerHandle,
      this.coordinatorSession,
      this.encryptionRevision,
      senderKey,
      wireTransferId,
      nowMs
    );
  }

  public commitCompletedTransfer(key: NativeInboundTransferKey, nowMs: number): void {
    if (this.assemblerHandle > 0) {
      BusinessNativeBridge.attachmentAssemblerCommitCompletedTransfer(this.assemblerHandle, key, nowMs);
    }
  }

  public cancelParticipantTransfers(
    senderKey: NativeParticipantIdentityKey,
    nowMs: number
  ): NativeAttachmentStepListResult | null {
    if (this.assemblerHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.attachmentAssemblerCancelParticipantTransfers(this.assemblerHandle, senderKey, nowMs);
  }

  public tickRecovery(
    nowMs: number,
    force: boolean,
    participantIds: Array<string>,
    participantSids: Array<string>,
    validSenders: Array<string>
  ): NativeAttachmentRecoveryResult | null {
    if (this.assemblerHandle <= 0) {
      return null;
    }
    return BusinessNativeBridge.attachmentAssemblerTickRecovery(
      this.assemblerHandle,
      nowMs,
      force,
      participantIds,
      participantSids,
      validSenders
    );
  }

  public async persistCompletedBytesAsync(
    cacheDir: string,
    fileName: string,
    bytes: Uint8Array
  ): Promise<string> {
    const safeName: string = fileName.replace(/[\\/]/g, '_');
    const targetPath: string = `${cacheDir}/chat_recv_${Date.now()}_${safeName.length > 0 ? safeName : 'attachment.bin'}`;
    try {
      const f: fileIo.File = await fileIo.open(
        targetPath,
        fileIo.OpenMode.CREATE | fileIo.OpenMode.WRITE_ONLY | fileIo.OpenMode.TRUNC
      );
      try {
        const outBuf: ArrayBuffer = new ArrayBuffer(bytes.byteLength);
        new Uint8Array(outBuf).set(bytes);
        await fileIo.write(f.fd, outBuf);
      } finally {
        await fileIo.close(f);
      }
      return targetPath;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'persistCompletedBytesAsync', err as Object);
      return '';
    }
  }
}
