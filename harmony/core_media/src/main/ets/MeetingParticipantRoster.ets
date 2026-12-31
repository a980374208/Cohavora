// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { KernelTrackKind, KernelTrackSource, NativeParticipantIdentityKey } from 'core_kernel';
import { ChatMessage, MeetingUiState, ParticipantRole, ParticipantUiState, TileQuality } from 'core_model';

class ParticipantEntry {
  readonly sid: string;
  key: NativeParticipantIdentityKey | null = null;
  microphone: string = '';
  shareAudio: string = '';
  camera: string = '';
  share: string = '';
  private voiceTimer: number | undefined = undefined;
  private voiceRevision: number = 0;

  constructor(sid: string) {
    this.sid = sid;
  }

  public clearVoiceExpiry(): void {
    const timer = this.voiceTimer;
    if (timer === undefined) return;
    this.voiceTimer = undefined;
    ++this.voiceRevision;
    clearTimeout(timer);
  }

  public renewVoice(expire: () => void): void {
    this.clearVoiceExpiry();
    const revision = ++this.voiceRevision;
    this.voiceTimer = setTimeout((): void => {
      // An already queued expiry can survive clearTimeout and timer ID reuse.
      if (revision !== this.voiceRevision || this.voiceTimer === undefined) return;
      this.voiceTimer = undefined;
      expire();
    }, 500);
  }
}

/** One roster per room. A track or data packet alone is not a join. */
export class MeetingParticipantRoster {
  private counter: number = 0;
  private readonly entries = new Map<string, ParticipantEntry>();
  private readonly directoryNames = new Set<string>();
  private readonly messages = new Map<ChatMessage, NativeParticipantIdentityKey>();

  public clear(): void {
    this.entries.forEach((entry: ParticipantEntry): void => entry.clearVoiceExpiry());
    this.entries.clear();
    this.directoryNames.clear();
    this.messages.clear();
  }

  public sid(identity: string): string | undefined {
    return this.entries.get(identity)?.sid;
  }

  public join(identity: string, sid: string): void {
    if (identity.length > 0 && !this.entries.has(identity)) this.entries.set(identity, new ParticipantEntry(sid));
  }

  public accepts(identity: string, participantSid: string): boolean {
    return !!participantSid && this.sid(identity) === participantSid;
  }

  public upsert(state: MeetingUiState, identity: string, displayName: string, nativeName: boolean,
    role: ParticipantRole, isSip: boolean): void {
    const participant = state.participants.find((item: ParticipantUiState): boolean => item.identity === identity);
    if (nativeName) this.directoryNames.delete(identity);
    if (participant !== undefined) {
      if (nativeName || this.directoryNames.has(identity) || participant.displayName === identity ||
        !participant.displayName.trim() || participant.displayName.trim().toLowerCase() === 'participant-name') {
        if (!nativeName) this.directoryNames.add(identity);
        participant.displayName = displayName;
      }
      participant.isSip = isSip;
      return;
    }
    if (!nativeName) this.directoryNames.add(identity);
    state.participants.push({
      identity: identity, displayName: displayName, faceUrl: '', role: role, isLocal: false,
      isSpeaking: false, audioLevel: 0, micMuted: true, cameraEnabled: false, cameraTrackSid: '',
      screenShareEnabled: false, screenShareTrackSid: '', handRaised: false, quality: TileQuality.GOOD,
      joinedAtMs: Date.now(), isSip: isSip
    });
  }

  public refreshNames(state: MeetingUiState, resolve: (id: string) => string): boolean {
    let changed = false;
    for (const participant of state.participants) {
      if (!this.directoryNames.has(participant.identity)) continue;
      const resolved = resolve(participant.identity);
      if (participant.displayName !== resolved) {
        participant.displayName = resolved;
        changed = true;
      }
    }
    return changed;
  }

  public leave(state: MeetingUiState, identity: string): NativeParticipantIdentityKey | null {
    const entry = this.entries.get(identity);
    if (entry === undefined) return null;
    this.entries.delete(identity);
    entry.clearVoiceExpiry();
    this.directoryNames.delete(identity);
    state.participants = state.participants.filter((p: ParticipantUiState): boolean => p.identity !== identity);
    if (state.activeShareParticipantId === identity) {
      state.activeShareParticipantId = '';
      state.activeShareTrackSid = '';
    }
    return entry.key;
  }

  public current(identity: string): NativeParticipantIdentityKey | null {
    return this.entries.get(identity)?.key ?? null;
  }

  public key(identity: string, generation: number): NativeParticipantIdentityKey | null {
    const entry = this.entries.get(identity);
    if (entry === undefined) return null;
    if (generation <= 0 || entry.key?.nativeRoomGeneration === generation) return entry.key;
    entry.key = {
      nativeRoomGeneration: generation, incarnation: ++this.counter, sid: entry.sid, identity: identity
    };
    return entry.key;
  }

  public retireOtherGenerations(generation: number): Array<NativeParticipantIdentityKey> {
    const retired: Array<NativeParticipantIdentityKey> = [];
    if (generation <= 0) return retired;
    this.entries.forEach((entry: ParticipantEntry): void => {
      if (entry.key !== null && entry.key.nativeRoomGeneration !== generation) {
        retired.push(entry.key);
        entry.key = null;
      }
    });
    return retired;
  }

  public rememberMessage(message: ChatMessage): void {
    const key = this.current(message.senderIdentity);
    if (!message.isLocal && key !== null) this.messages.set(message, key);
  }

  public forgetMessage(message: ChatMessage): void {
    this.messages.delete(message);
  }

  public ownsMessage(message: ChatMessage, sender: NativeParticipantIdentityKey): boolean {
    return this.messages.get(message) === sender;
  }

  public acceptsAudio(identity: string, participantSid: string, trackSid: string): boolean {
    const entry = this.entries.get(identity);
    return !!participantSid && !!trackSid && entry?.sid === participantSid &&
      (entry.microphone === trackSid || entry.shareAudio === trackSid);
  }

  public applyVoice(state: MeetingUiState, identity: string, sid: string, trackSid: string,
    speaking: boolean, expire: () => void): ParticipantUiState | null {
    const entry = this.entries.get(identity);
    if (!entry || !sid || entry.sid !== sid || !trackSid || entry.microphone !== trackSid) return null;
    const participant = state.participants.find((item: ParticipantUiState): boolean => item.identity === identity);
    if (!participant || participant.isLocal || participant.micMuted) return null;
    // Native VAD reports positive pulses. Renew even if the visible value is unchanged.
    if (speaking) entry.renewVoice(expire);
    else entry.clearVoiceExpiry();
    if (participant.isSpeaking === speaking) return null;
    participant.isSpeaking = speaking;
    if (!speaking) participant.audioLevel = 0;
    return participant;
  }

  public applyTrack(
    state: MeetingUiState, event: number, identity: string, sid: string, source: number, kind: number,
    muted: boolean, participantSid: string
  ): boolean {
    const entry = this.entries.get(identity);
    if (!entry || !participantSid || entry.sid !== participantSid || !sid ||
      (event !== 0 && event !== 1 && event !== 2)) return false;
    const participant = state.participants.find((item: ParticipantUiState): boolean => item.identity === identity);
    if (participant === undefined || participant.isLocal) return false;
    const added = event !== 1;
    const active = added && !muted;
    const nextSid = added ? sid : '';
    if (kind === KernelTrackKind.AUDIO) {
      if (source === KernelTrackSource.SCREEN_SHARE_AUDIO) {
        if (event === 0 || entry.shareAudio === sid) entry.shareAudio = nextSid;
        return false;
      }
      if (event !== 0 && entry.microphone !== sid) return false;
      const changed = participant.micMuted !== !active || entry.microphone !== nextSid;
      if (!active || entry.microphone !== nextSid) {
        entry.clearVoiceExpiry();
        participant.isSpeaking = false;
        participant.audioLevel = 0;
      }
      entry.microphone = nextSid;
      participant.micMuted = !active;
      return changed;
    }
    if (kind !== KernelTrackKind.VIDEO) return false;
    if (source !== KernelTrackSource.SCREEN_SHARE) {
      if (event !== 0 && entry.camera !== sid) return false;
      const changed = participant.cameraEnabled !== active || entry.camera !== nextSid;
      entry.camera = nextSid;
      participant.cameraEnabled = active;
      participant.cameraTrackSid = nextSid;
      return changed;
    }
    if (event !== 0 && entry.share !== sid) return false;
    if (event === 2) return false;
    const ownsShare = state.activeShareParticipantId === identity && state.activeShareTrackSid === sid;
    const changed = entry.share !== nextSid || added !== ownsShare;
    entry.share = nextSid;
    participant.screenShareEnabled = added;
    participant.screenShareTrackSid = nextSid;
    if (added || ownsShare) {
      state.activeShareParticipantId = added ? identity : '';
      state.activeShareTrackSid = nextSid;
    }
    return changed;
  }
}
