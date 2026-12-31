// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// These registrations run on the same ArkTS event loop as the room callbacks.
// Timer IDs can be reused, and a cleared timer can already have a queued callback.
class TimerRegistration {
  id: number = -1;
}

interface PendingTask {
  generation: number;
  result: Promise<boolean>;
  finish: (success: boolean, error?: Error) => boolean;
}

/** One pending native operation. A captured completion cannot settle a subsequent registration. */
export class MeetingTaskSlot {
  private active: PendingTask | null = null;
  private deadline: TimerRegistration | null = null;

  public begin(generation: number): PendingTask {
    this.cancel();
    let settle: (success: boolean, error?: Error) => void = () => {};
    const result = new Promise<boolean>((resolve, reject) => {
      settle = (success: boolean, error?: Error): void => {
        if (error !== undefined) reject(error);
        else resolve(success);
      };
    });
    const owner: PendingTask = {
      generation: generation,
      result: result,
      finish: (success: boolean, error?: Error): boolean => {
        if (this.active !== owner) return false;
        this.active = null;
        this.clearDeadline();
        settle(success, error);
        return true;
      }
    };
    this.active = owner;
    return owner;
  }

  public pending(generation: number): PendingTask | null {
    return this.active?.generation === generation ? this.active : null;
  }

  public cancel(): void {
    this.active?.finish(false);
  }

  public arm(generation: number, delayMs: number, onTimeout: () => void, message: string = ''): void {
    const owner = this.pending(generation);
    if (owner === null) return;
    this.clearDeadline();
    const timer = new TimerRegistration();
    this.deadline = timer;
    timer.id = setTimeout((): void => {
      if (this.deadline !== timer || this.active !== owner) return;
      const error = message.length > 0 ? new Error(message) : undefined;
      if (owner.finish(false, error)) onTimeout();
    }, delayMs);
  }

  private clearDeadline(): void {
    const previous = this.deadline;
    this.deadline = null;
    if (previous !== null) clearTimeout(previous.id);
  }
}

/** Detach resources first, then run every independent release and report only step names. */
export class MeetingRetirement {
  readonly failed: Array<string> = [];

  public release(name: string, step: () => void): void {
    try {
      step();
    } catch (_err) {
      this.failed.push(name);
    }
  }

  // Callers transfer already-detached handles. A failed or reentrant unpublish
  // must never skip source destruction or look up a replacement on the host.
  public releaseTrack(
    name: string, room: number, source: number, sid: string,
    unpublish: (room: number, sid: string, source: number) => void, destroy: (source: number) => void
  ): void {
    if (source <= 0) return;
    if (room > 0 && sid.length > 0) this.release(name + 'Track', () => unpublish(room, sid, source));
    this.release(name + 'Source', () => destroy(source));
  }

  public async releaseAsync(name: string, step: () => Promise<void>): Promise<void> {
    try {
      await step();
    } catch (_err) {
      this.failed.push(name);
    }
  }
}

class RoomSyncTimer extends TimerRegistration {
  refreshHost: boolean = false;
  applyPlan: boolean = false;
}

class MeetingInterval {
  private active: TimerRegistration | null = null;

  public start(delayMs: number, tick: () => void, replace: boolean = true): void {
    if (this.active !== null && !replace) return;
    this.stop();
    const timer = new TimerRegistration();
    this.active = timer;
    timer.id = setInterval(() => {
      if (this.active === timer) return tick();
    }, delayMs);
  }

  public stop(): void {
    const previous = this.active;
    this.active = null;
    if (previous !== null) clearInterval(previous.id);
  }
}

/** Owns host tasks only. The shared lifecycle decides when a join is committed. */
export class MeetingSessionTasks {
  readonly startup: MeetingTaskSlot = new MeetingTaskSlot();
  readonly initialAudio: MeetingTaskSlot = new MeetingTaskSlot();
  readonly initialVideo: MeetingTaskSlot = new MeetingTaskSlot();
  private retiring: Promise<void> | null = null;
  private readonly outbound: MeetingInterval = new MeetingInterval();
  private readonly micLevel: MeetingInterval = new MeetingInterval();
  private readonly qos: MeetingInterval = new MeetingInterval();
  private sample: (() => boolean) | null = null;
  private sync: RoomSyncTimer | null = null;
  private readonly generation: () => number;

  constructor(generation: () => number) {
    this.generation = generation;
  }

  public retire(run: () => Promise<void>): Promise<void> {
    if (this.retiring !== null) return this.retiring;
    // Install the barrier before any stop or listener can reenter leaveMeeting.
    let settle: (error?: Error) => void = () => {};
    const barrier = new Promise<void>((resolve, reject) => {
      settle = (error?: Error): void => {
        this.retiring = null;
        if (error !== undefined) reject(error);
        else resolve();
      };
    });
    this.retiring = barrier;
    try {
      this.startup.cancel();
      this.initialAudio.cancel();
      this.initialVideo.cancel();
      run().then((): void => settle(), (err: Error): void => settle(err));
    } catch (err) {
      settle(err as Error);
    }
    return barrier;
  }

  public ensureOutbound(pump: () => void): void {
    const gen = this.generation();
    this.outbound.start(30, (): void => {
      if (gen === this.generation()) pump();
    }, false);
  }

  public stopOutbound(): void {
    this.outbound.stop();
  }

  public startMicLevel(update: () => void): void {
    const gen = this.generation();
    this.micLevel.start(150, (): void => {
      if (gen === this.generation()) update();
    });
  }

  public stopMicLevel(): void {
    this.micLevel.stop();
  }

  public startQos(shouldPoll: () => boolean, expire: () => void,
    poll: (current: () => boolean) => Promise<void>): void {
    const gen = this.generation();
    this.invalidateQos();
    this.qos.start(2000, async (): Promise<void> => {
      if (gen !== this.generation() || !shouldPoll()) return;
      expire();
      if (this.sample !== null || gen !== this.generation()) return;
      const current = (): boolean => this.sample === current && gen === this.generation() && shouldPoll();
      this.sample = current;
      try {
        await poll(current);
      } finally {
        if (this.sample === current) this.sample = null;
      }
    });
  }

  public invalidateQos(): void {
    this.sample = null;
  }

  public stopQos(): void {
    this.invalidateQos();
    this.qos.stop();
  }

  public clearRoomSync(): void {
    const previous = this.sync;
    this.sync = null;
    if (previous !== null) clearTimeout(previous.id);
  }

  public scheduleRoomSync(gen: number, refreshHost: boolean, applyPlan: boolean,
    flush: (refresh: boolean, plan: boolean) => void): void {
    if (gen !== this.generation()) return;
    if (this.sync === null) {
      const timer = new RoomSyncTimer();
      this.sync = timer;
      timer.id = setTimeout((): void => {
        if (this.sync !== timer) return;
        this.sync = null;
        if (gen === this.generation()) flush(timer.refreshHost, timer.applyPlan);
      }, 100);
    }
    this.sync.refreshHost = this.sync.refreshHost || refreshHost;
    this.sync.applyPlan = this.sync.applyPlan || applyPlan;
  }
}
