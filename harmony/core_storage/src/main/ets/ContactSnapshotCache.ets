// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { relationalStore } from '@kit.ArkData';
import { common } from '@kit.AbilityKit';
import { JSON, taskpool } from '@kit.ArkTS';
import { deviceInfo } from '@kit.BasicServicesKit';
import { CohavoraLogger } from 'core_kernel';
import {
  ContactDirectorySnapshot,
  OrgTreeModel,
  createEmptyOrgTree
} from 'core_model';
import { AccountScope } from './AccountScope';
import { SQL_CREATE_CURSOR_TABLE, SQL_CREATE_SNAPSHOT_TABLE } from './StorageSqlSchema';
import {
  parseContactDirectoryTask,
  parseOrgTreeTask,
  rdbClearScopeTask,
  rdbSaveSinceSeqTask,
  rdbSaveSnapshotTask
} from './StorageTaskWorkers';

const DB_NAME: string = 'cohavora_contacts.db';

export interface ScopedContactsCacheEntry {
  directory: ContactDirectorySnapshot;
  orgTree: OrgTreeModel;
  syncedAtMs: number;
}

/**
 * RelationalStore cache storing contacts, groups, org tree, and WS since_seq per AccountScope.
 */
export class ContactSnapshotCache {
  private readonly context: common.Context;
  private store: relationalStore.RdbStore | null = null;
  private openingPromise: Promise<relationalStore.RdbStore> | null = null;
  private readonly writeRunner: taskpool.SequenceRunner = new taskpool.SequenceRunner('cohavora_rdb_writer');
  private writeQueueTail: Promise<void> = Promise.resolve();

  constructor(context: common.Context) {
    this.context = context;
  }

  private async openAndInitStore(): Promise<relationalStore.RdbStore> {
    const config: relationalStore.StoreConfig = {
      name: DB_NAME,
      securityLevel: relationalStore.SecurityLevel.S2
    };
    const rdb: relationalStore.RdbStore = await relationalStore.getRdbStore(this.context, config);
    await rdb.executeSql(SQL_CREATE_SNAPSHOT_TABLE);
    await rdb.executeSql(SQL_CREATE_CURSOR_TABLE);
    return rdb;
  }

  private async ensureStore(): Promise<relationalStore.RdbStore> {
    if (this.store !== null) {
      return this.store;
    }
    if (this.openingPromise !== null) {
      return this.openingPromise;
    }
    const inflight: Promise<relationalStore.RdbStore> = this.openAndInitStore();
    this.openingPromise = inflight;
    try {
      const rdb: relationalStore.RdbStore = await inflight;
      this.store = rdb;
      return rdb;
    } finally {
      if (this.openingPromise === inflight) {
        this.openingPromise = null;
      }
    }
  }

  private runSerializedWrite(
    workerCall: () => Promise<void>,
    fallbackCall: () => Promise<void>
  ): Promise<void> {
    const nextOp: Promise<void> = this.writeQueueTail.then(async () => {
      try {
        await workerCall();
      } catch (workerErr) {
        CohavoraLogger.warn('ContactSnapshotCache', 'taskpoolWriteFallback', workerErr as Object);
        await fallbackCall();
      }
    });
    this.writeQueueTail = nextOp.catch((qErr: Object) => {
      CohavoraLogger.warn('ContactSnapshotCache', 'writeQueueTail', qErr);
    });
    return nextOp;
  }

  private async executeParseTask(fn: Function, rawJson: string): Promise<Object | null> {
    if (deviceInfo.sdkApiVersion >= 24) {
      const task: taskpool.Task = new taskpool.Task(fn, rawJson);
      const res: Object = await taskpool.execute(task, {
        priority: taskpool.Priority.MEDIUM,
        timeout: 10000
      });
      return res as Object | null;
    }
    const res: Object = await taskpool.execute(fn, rawJson);
    return res as Object | null;
  }

  public async saveSnapshot(
    scope: AccountScope,
    directory: ContactDirectorySnapshot,
    orgTree: OrgTreeModel
  ): Promise<void> {
    const dirJson: string = JSON.stringify(directory);
    const orgJson: string = JSON.stringify(orgTree);
    const now: number = Date.now();
    await this.runSerializedWrite(
      async () => {
        await this.ensureStore();
        const task: taskpool.Task = new taskpool.Task(
          rdbSaveSnapshotTask,
          this.context,
          DB_NAME,
          scope.scopeKey,
          dirJson,
          orgJson,
          now
        );
        await this.writeRunner.execute(task);
      },
      async () => {
        const rdb: relationalStore.RdbStore = await this.ensureStore();
        await rdb.executeSql(
          'INSERT OR REPLACE INTO account_contact_snapshot (scope_key, directory_json, org_tree_json, synced_at_ms) VALUES (?, ?, ?, ?)',
          [scope.scopeKey, dirJson, orgJson, now]
        );
      }
    );
  }

  public async loadSnapshot(scope: AccountScope): Promise<ScopedContactsCacheEntry | null> {
    await this.writeQueueTail;
    const rdb: relationalStore.RdbStore = await this.ensureStore();
    const sql: string =
      'SELECT directory_json, org_tree_json, synced_at_ms FROM account_contact_snapshot WHERE scope_key = ? LIMIT 1';

    let dirRaw: string = '';
    let orgRaw: string = '';
    let syncedAtMs: number = 0;

    if (deviceInfo.sdkApiVersion >= 23) {
      const liteSet: relationalStore.LiteResultSet = await rdb.querySqlWithoutRowCount(sql, [scope.scopeKey]);
      try {
        if (!liteSet.goToNextRow()) {
          return null;
        }
        dirRaw = liteSet.getString(0);
        orgRaw = liteSet.getString(1);
        syncedAtMs = liteSet.getLong(2);
      } finally {
        liteSet.close();
      }
    } else {
      const resultSet: relationalStore.ResultSet = await rdb.querySql(sql, [scope.scopeKey]);
      try {
        if (!resultSet.goToFirstRow()) {
          return null;
        }
        dirRaw = resultSet.getString(0);
        orgRaw = resultSet.getString(1);
        syncedAtMs = resultSet.getLong(2);
      } finally {
        resultSet.close();
      }
    }

    let directoryObj: Object | null;
    let orgObj: Object | null;
    try {
      const parsed: Array<Object | null> = await Promise.all([
        this.executeParseTask(parseContactDirectoryTask, dirRaw),
        this.executeParseTask(parseOrgTreeTask, orgRaw)
      ]);
      directoryObj = parsed[0];
      orgObj = parsed[1];
    } catch (taskErr) {
      CohavoraLogger.warn('ContactSnapshotCache', 'taskpoolParseFallback', taskErr as Object);
      directoryObj = JSON.parse(dirRaw);
      orgObj = JSON.parse(orgRaw);
    }
    const directory: ContactDirectorySnapshot = directoryObj !== null
      ? (directoryObj as ContactDirectorySnapshot)
      : { friends: [], friendRequests: [], groups: [], syncedAtMs: syncedAtMs };
    const orgTree: OrgTreeModel = orgObj !== null
      ? (orgObj as OrgTreeModel)
      : createEmptyOrgTree();
    return {
      directory: directory,
      orgTree: orgTree,
      syncedAtMs: syncedAtMs
    };
  }

  public async saveSinceSeq(scope: AccountScope, sinceSeq: number): Promise<void> {
    const cleanSeq: number = Math.max(0, sinceSeq);
    const now: number = Date.now();
    await this.runSerializedWrite(
      async () => {
        await this.ensureStore();
        const task: taskpool.Task = new taskpool.Task(
          rdbSaveSinceSeqTask,
          this.context,
          DB_NAME,
          scope.scopeKey,
          cleanSeq,
          now
        );
        await this.writeRunner.execute(task);
      },
      async () => {
        const rdb: relationalStore.RdbStore = await this.ensureStore();
        await rdb.executeSql(
          'INSERT OR REPLACE INTO account_sync_cursors (scope_key, since_seq, updated_at_ms) VALUES (?, ?, ?)',
          [scope.scopeKey, cleanSeq, now]
        );
      }
    );
  }

  public async loadSinceSeq(scope: AccountScope): Promise<number> {
    await this.writeQueueTail;
    const rdb: relationalStore.RdbStore = await this.ensureStore();
    const sql: string = 'SELECT since_seq FROM account_sync_cursors WHERE scope_key = ? LIMIT 1';
    if (deviceInfo.sdkApiVersion >= 23) {
      const liteSet: relationalStore.LiteResultSet = await rdb.querySqlWithoutRowCount(sql, [scope.scopeKey]);
      try {
        if (!liteSet.goToNextRow()) {
          return 0;
        }
        return liteSet.getLong(0);
      } finally {
        liteSet.close();
      }
    }
    const resultSet: relationalStore.ResultSet = await rdb.querySql(sql, [scope.scopeKey]);
    try {
      if (!resultSet.goToFirstRow()) {
        return 0;
      }
      return resultSet.getLong(0);
    } finally {
      resultSet.close();
    }
  }

  public async clearScope(scope: AccountScope): Promise<void> {
    await this.runSerializedWrite(
      async () => {
        await this.ensureStore();
        const task: taskpool.Task = new taskpool.Task(
          rdbClearScopeTask,
          this.context,
          DB_NAME,
          scope.scopeKey
        );
        await this.writeRunner.execute(task);
      },
      async () => {
        const rdb: relationalStore.RdbStore = await this.ensureStore();
        await rdb.executeSql('DELETE FROM account_contact_snapshot WHERE scope_key = ?', [scope.scopeKey]);
        await rdb.executeSql('DELETE FROM account_sync_cursors WHERE scope_key = ?', [scope.scopeKey]);
      }
    );
  }
}
