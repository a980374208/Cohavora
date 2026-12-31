// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  CohavoraLogger, NativeAttachmentStep, NativeChatParsedPacket, NativeInboundTransferKey,
  NativeParticipantIdentityKey
} from 'core_kernel';
import { ChatAttachmentMetadata, ChatMessage } from 'core_model';
import { ChatTransferSession } from './ChatAttachmentCoordinatorBridge';
import { MeetingParticipantRoster } from './MeetingParticipantRoster';
import { MeetingSessionTasks } from './MeetingSessionTasks';

const LOG_TAG = 'MeetingAttachmentTransfers';
export const CHAT_HISTORY_LIMIT = 500;
const COMPLETED = 3;
const FAILED = 4;
const SEND_REPLAY = 2;
const SEND_PRIMARY = 3;

export interface AttachmentHost {
  localIdentity: string;
  roster: MeetingParticipantRoster;
  tasks: MeetingSessionTasks;
  current: () => boolean;
  ownsPeer: (peer: NativeParticipantIdentityKey) => boolean;
  connected: () => boolean;
  cacheDir: () => string;
  peers: () => Array<string>;
  buffered: () => number;
  send: (json: string, destinations: Array<string>) => void;
  push: (message: ChatMessage) => void;
  order: () => number;
  changed: () => void;
}

interface InboundOwner {
  message: ChatMessage;
  sender: NativeParticipantIdentityKey;
  key: NativeInboundTransferKey;
  writing: boolean;
}

interface InboundRecall {
  sender: NativeParticipantIdentityKey;
  seq: number;
  recipient: string;
}

interface OutboundOwner {
  message: ChatMessage;
  recipient: NativeParticipantIdentityKey | null;
  transferId: string;
  evicted: boolean;
  retired: boolean;
}

function sameKey(a: NativeInboundTransferKey, b: NativeInboundTransferKey): boolean {
  return a.coordinatorSession === b.coordinatorSession && a.nativeRoomGeneration === b.nativeRoomGeneration &&
    a.participantIncarnation === b.participantIncarnation && a.encryptionRevision === b.encryptionRevision &&
    a.wireTransferId === b.wireTransferId;
}

/** Session-local UI and file owners. Assembly, replay, authorization and retry timing stay in the core. */
export class MeetingAttachmentTransfers {
  private readonly session: ChatTransferSession;
  private readonly host: AttachmentHost;
  private readonly incoming = new Map<string, InboundOwner>();
  private readonly inboundRecalls: Array<InboundRecall> = [];
  private readonly outgoing = new Map<string, OutboundOwner>();
  private closed: boolean = false;
  private pumping: boolean = false;
  private sending: boolean = false;
  private nextRecoveryPoll: number = 0;

  constructor(session: ChatTransferSession, host: AttachmentHost) {
    this.session = session;
    this.host = host;
  }

  private current(): boolean {
    return !this.closed && this.host.current();
  }

  public destroy(): void {
    if (this.closed) return;
    this.closed = true;
    this.incoming.clear();
    this.inboundRecalls.length = 0;
    this.outgoing.clear();
    this.session.destroy();
  }

  public enqueue(message: ChatMessage, recipient: NativeParticipantIdentityKey | null): void {
    if (!this.current() || !message.isLocal || message.attachment === null || message.recalled ||
      this.outgoing.has(message.messageId)) return;
    if (message.isPrivate && (recipient === null || recipient.identity !== message.recipientIdentity ||
      this.host.roster.current(recipient.identity) !== recipient)) {
      message.transferFailed = true;
      this.host.changed();
      return;
    }
    const owner: OutboundOwner = { message: message, recipient: recipient, transferId: '', evicted: false, retired: false };
    this.outgoing.set(message.messageId, owner);
    this.submit(owner, message.attachment).catch((err: Object): void => {
      CohavoraLogger.warn(LOG_TAG, 'submit', err);
      this.failOutbound(owner);
    });
  }

  private owns(owner: OutboundOwner): boolean {
    const peer = owner.recipient;
    return this.current() && this.outgoing.get(owner.message.messageId) === owner && !owner.message.recalled &&
      !owner.retired && (peer === null || (this.host.roster.current(peer.identity) === peer && this.host.ownsPeer(peer)));
  }

  private retireOutbound(owner: OutboundOwner): void {
    if (owner.retired || !owner.transferId) return;
    owner.retired = true;
    this.session.recallOutbound(owner.transferId);
  }

  private failOutbound(owner: OutboundOwner): void {
    if (!this.current() || this.outgoing.get(owner.message.messageId) !== owner) return;
    this.outgoing.delete(owner.message.messageId);
    owner.message.transferFailed = true;
    if (owner.transferId) this.session.cancelOutboundById(owner.transferId);
    this.host.changed();
  }

  private async submit(owner: OutboundOwner, attachment: ChatAttachmentMetadata): Promise<void> {
    const msg = owner.message;
    const to = owner.recipient?.identity ?? '';
    const destinations = to ? [to] : [];
    const seq = msg.wireSeq ?? 0;
    const result = await this.session.enqueueOutboundFileAsync(msg.messageId, attachment, seq, to,
      to ? destinations : this.host.peers(), (): boolean => this.owns(owner));
    if (!this.current()) return;
    if (result === null || result.status !== 0 || !result.accepted || !result.transferId ||
      result.messageId !== msg.messageId || result.seq !== seq) {
      this.failOutbound(owner);
      return;
    }
    owner.transferId = result.transferId;
    if (!this.owns(owner)) {
      if (msg.recalled) this.retireOutbound(owner);
      else if (this.outgoing.get(msg.messageId) === owner) this.failOutbound(owner);
      else this.session.cancelOutboundById(owner.transferId);
      return;
    }
    if (result.startPacketJson) this.host.send(result.startPacketJson, destinations);
    if (!this.owns(owner)) return;
    this.sending = true;
    this.schedule();
  }

  public recall(message: ChatMessage): void {
    if (!this.current() || !message.recalled || message.attachment === null) return;
    if (message.isLocal) {
      const owner = this.outgoing.get(message.messageId);
      if (owner === undefined || owner.message !== message) return;
      this.outgoing.delete(message.messageId);
      this.retireOutbound(owner);
    } else {
      const id = message.attachment.attachmentId;
      const owner = this.incoming.get(id);
      if (owner === undefined || owner.message !== message) return;
      this.incoming.delete(id);
      this.session.cancelInbound(id);
    }
  }

  public forget(message: ChatMessage): void {
    const owner = this.outgoing.get(message.messageId);
    if (owner?.message !== message) return;
    owner.evicted = true;
    if (message.transferProgress === 100) this.outgoing.delete(message.messageId);
  }

  private wasRecalled(sender: NativeParticipantIdentityKey, seq: number, recipient: string): boolean {
    return this.inboundRecalls.some((entry: InboundRecall): boolean =>
      entry.sender === sender && entry.seq === seq && entry.recipient === recipient);
  }

  public resolveInboundRecall(sender: NativeParticipantIdentityKey, seq: number, recipient: string,
    visible: ChatMessage | null): ChatMessage | null {
    if (!this.current() || sender !== this.host.roster.current(sender.identity) ||
      (recipient.length > 0 && recipient !== this.host.localIdentity) || this.wasRecalled(sender, seq, recipient)) return null;
    // The history window may have evicted a row whose transfer is still active.
    // Require the same unambiguous match across both visible and in-flight rows.
    let selected = visible;
    for (const owner of this.incoming.values()) {
      const message = owner.message;
      if (owner.sender !== sender || message.wireSeq !== seq ||
        (message.isPrivate ? message.recipientIdentity : '') !== recipient) continue;
      if (selected !== null && selected !== message) return null;
      selected = message;
    }
    // The UI may receive a recall before the core emits the first transfer step.
    if (this.inboundRecalls.length >= CHAT_HISTORY_LIMIT) this.inboundRecalls.shift();
    this.inboundRecalls.push({ sender: sender, seq: seq, recipient: recipient });
    return selected;
  }

  public cancelParticipantTransfers(sender: NativeParticipantIdentityKey): void {
    for (let i = this.inboundRecalls.length - 1; i >= 0; i--) {
      if (this.inboundRecalls[i].sender === sender) this.inboundRecalls.splice(i, 1);
    }
    this.session.clearPeerReplays(sender.identity);
    this.outgoing.forEach((owner: OutboundOwner): void => {
      // A completed row retains its wire ID for local recall only. A rejoined
      // peer with the same identity cannot inherit the previous replay grant.
      if (owner.recipient !== sender) return;
      if (owner.message.transferProgress === 100) this.retireOutbound(owner);
      else this.failOutbound(owner);
    });
    const result = this.session.cancelParticipantTransfers(sender, Date.now());
    if (result !== null) this.apply(result.steps);
  }

  public onEncryptionChanged(): void {
    const result = this.session.onEncryptionChanged();
    if (result !== null) this.apply(result.steps);
  }

  public receive(
    sender: NativeParticipantIdentityKey, senderName: string, packet: NativeChatParsedPacket, raw: string
  ): void {
    if (!this.current() || sender !== this.host.roster.current(sender.identity)) return;
    if (packet.kind === 5) {
      for (const owner of this.outgoing.values()) {
        if (owner.transferId === packet.transferId && owner.recipient !== null && owner.recipient !== sender) return;
      }
      const result = this.session.handleResumeRequest(sender.identity, this.host.localIdentity, raw, Date.now());
      if (result === null || result.status !== 0) return;
      if (result.emitUnavailable && result.unavailablePacketJson && result.destinationIdentity === sender.identity) {
        this.host.send(result.unavailablePacketJson, [sender.identity]);
      }
      if (result.queuedReplay) {
        this.sending = true;
        this.schedule();
      }
      return;
    }
    const result = packet.kind === 6 ? this.session.onMediaUnavailable(sender, packet.transferId, Date.now()) :
      this.session.onMediaPacketRaw(sender, senderName, this.host.localIdentity, raw, Date.now());
    if (result !== null && result.status === 0) this.apply(result.steps);
  }

  private createInbound(step: NativeAttachmentStep): InboundOwner | null {
    const sender = this.host.roster.current(step.senderIdentity);
    if (!sender || sender.identity === this.host.localIdentity ||
      sender.incarnation !== step.key.participantIncarnation || sender.nativeRoomGeneration !== step.key.nativeRoomGeneration ||
      (step.isPrivate && step.recipientIdentity !== this.host.localIdentity)) return null;
    if (this.wasRecalled(sender, step.seq, step.isPrivate ? step.recipientIdentity : '')) {
      this.session.cancelInbound(step.uiTransferId);
      return null;
    }
    const message: ChatMessage = {
      messageId: step.uiTransferId, senderIdentity: sender.identity, senderName: step.senderName || sender.identity,
      text: '', timestampMs: Date.now(), isLocal: false, displayOrder: this.host.order(),
      wireSeq: step.seq, isPrivate: step.isPrivate, recipientIdentity: step.recipientIdentity, recalled: false,
      attachment: {
        attachmentId: step.uiTransferId, fileName: step.fileName, mimeType: step.mediaType || 'application/octet-stream',
        sizeBytes: step.totalSize, sha256Hex: step.fileHashHex, localUri: '', thumbnailBase64: ''
      }
    };
    const owner: InboundOwner = { message: message, key: step.key, sender: sender, writing: false };
    this.incoming.set(step.uiTransferId, owner);
    this.host.push(message);
    return owner;
  }

  private apply(steps: Array<NativeAttachmentStep>): void {
    let changed = false;
    for (const step of steps) {
      if (step.status === 0 || !step.uiTransferId) continue;
      const owner = this.incoming.get(step.uiTransferId) ?? this.createInbound(step);
      if (!owner || !sameKey(owner.key, step.key) || owner.message.recalled ||
        (step.senderIdentity && step.senderIdentity !== owner.sender.identity)) continue;
      const msg = owner.message;
      if (step.status === FAILED) {
        this.incoming.delete(step.uiTransferId);
        msg.transferFailed = true;
      } else if (!owner.writing) {
        msg.transferFailed = false;
        msg.transferProgress = Math.min(99, step.progress);
        if (step.status === COMPLETED) {
          owner.writing = true;
          this.persist(owner, step).catch((err: Object): void => {
            CohavoraLogger.warn(LOG_TAG, 'persist', err);
          });
        }
      }
      changed = true;
    }
    if (this.incoming.size > 0) this.schedule();
    if (changed) this.host.changed();
  }

  private async persist(owner: InboundOwner, step: NativeAttachmentStep): Promise<void> {
    const msg = owner.message;
    let uri = '';
    try {
      if (step.completedBytes !== null && step.completedBytes.byteLength === step.totalSize) {
        uri = await this.session.persistCompletedBytesAsync(this.host.cacheDir(), step.fileName, step.completedBytes);
      }
      if (!this.current() || this.incoming.get(step.uiTransferId) !== owner || msg.recalled ||
        this.host.roster.current(owner.sender.identity) !== owner.sender || msg.attachment === null) return;
      if (!this.host.ownsPeer(owner.sender)) {
        this.incoming.delete(step.uiTransferId);
        this.session.cancelInbound(step.uiTransferId);
        msg.transferFailed = true;
        this.host.changed();
        return;
      }
      if (!uri.trim()) throw new Error('Attachment persistence failed');
      this.session.commitCompletedTransfer(owner.key, Date.now());
      this.incoming.delete(step.uiTransferId);
      msg.attachment.localUri = uri;
      uri = '';
      msg.transferProgress = 100;
      msg.transferFailed = false;
    } catch (err) {
      if (!this.current() || this.incoming.get(step.uiTransferId) !== owner) return;
      CohavoraLogger.warn(LOG_TAG, 'commit', err as Object);
      owner.writing = false;
      msg.transferFailed = true;
      this.session.resetPendingWrite(owner.key);
    } finally {
      if (uri) await this.session.discardPendingFile(uri);
    }
    if (this.current()) this.host.changed();
  }

  private schedule(): void {
    this.host.tasks.ensureOutbound(() => this.pump());
  }

  private recover(now: number): void {
    if (!this.incoming.size || now < this.nextRecoveryPoll) return;
    this.nextRecoveryPoll = now + 1000;
    const peers = this.host.peers();
    const sids = peers.map((id: string): string => this.host.roster.sid(id) ?? '');
    const result = this.session.tickRecovery(now, false, peers, sids, peers);
    if (result === null || result.status !== 0) return;
    this.apply(result.steps);
    for (const resume of result.resumes) {
      const owner = this.incoming.get(resume.uiTransferId);
      if (!owner || owner.writing || !sameKey(owner.key, resume.key) ||
        this.host.roster.current(resume.senderKey.identity) !== owner.sender || !this.host.ownsPeer(owner.sender)) continue;
      this.host.send(resume.requestJson, [owner.sender.identity]);
    }
  }

  private pump(): void {
    if (this.pumping || !this.current() || !this.host.connected()) return;
    this.pumping = true;
    try {
      const now = Date.now();
      this.recover(now);
      if (!this.sending) return;
      const poll = this.session.pollNextPacket(now, this.host.buffered(), this.host.peers());
      if (poll === null || poll.action === 0) {
        this.sending = false;
        return;
      }
      if ((poll.action !== SEND_PRIMARY && poll.action !== SEND_REPLAY) || !poll.packetJson) return;
      const owner = this.outgoing.get(poll.messageId);
      if (owner === undefined || !this.owns(owner) || owner.transferId !== poll.transferId ||
        (owner.recipient !== null && (poll.destinations.length !== 1 || poll.destinations[0] !== owner.recipient.identity))) {
        if (owner?.recipient && owner.transferId === poll.transferId) {
          if (owner.message.transferProgress === 100) this.retireOutbound(owner);
          else this.failOutbound(owner);
        } else if (poll.action === SEND_REPLAY) {
          for (const id of poll.destinations) this.session.clearPeerReplays(id);
        } else this.session.cancelOutboundById(poll.transferId);
        return;
      }
      this.host.send(poll.packetJson, poll.destinations);
      if (!this.owns(owner)) return;
      this.session.markPacketSent(Date.now());
      if (poll.action === SEND_REPLAY) return;
      const done = poll.completed && !this.session.hasPendingPrimaryCommit(poll.transferId);
      owner.message.transferProgress = done ? 100 : Math.min(99, poll.progress);
      if (done && owner.evicted) this.outgoing.delete(owner.message.messageId);
      this.host.changed();
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'pump', err as Object);
    } finally {
      this.pumping = false;
      if (!this.sending && this.incoming.size === 0 && this.current()) this.host.tasks.stopOutbound();
    }
  }
}
