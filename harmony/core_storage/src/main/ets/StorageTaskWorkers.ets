// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { JSON } from '@kit.ArkTS';
import { relationalStore } from '@kit.ArkData';
import { SQL_CREATE_CURSOR_TABLE, SQL_CREATE_SNAPSHOT_TABLE } from './StorageSqlSchema';

@Concurrent
export async function rdbSaveSnapshotTask(
  context: common.Context,
  dbName: string,
  scopeKey: string,
  dirJson: string,
  orgJson: string,
  syncedAtMs: number
): Promise<void> {
  const rdb: relationalStore.RdbStore = await relationalStore.getRdbStore(context, {
    name: dbName,
    securityLevel: relationalStore.SecurityLevel.S2
  });
  await rdb.executeSql(SQL_CREATE_SNAPSHOT_TABLE);
  await rdb.executeSql(
    'INSERT OR REPLACE INTO account_contact_snapshot (scope_key, directory_json, org_tree_json, synced_at_ms) VALUES (?, ?, ?, ?)',
    [scopeKey, dirJson, orgJson, syncedAtMs]
  );
}

@Concurrent
export async function rdbSaveSinceSeqTask(
  context: common.Context,
  dbName: string,
  scopeKey: string,
  sinceSeq: number,
  updatedAtMs: number
): Promise<void> {
  const rdb: relationalStore.RdbStore = await relationalStore.getRdbStore(context, {
    name: dbName,
    securityLevel: relationalStore.SecurityLevel.S2
  });
  await rdb.executeSql(SQL_CREATE_CURSOR_TABLE);
  await rdb.executeSql(
    'INSERT OR REPLACE INTO account_sync_cursors (scope_key, since_seq, updated_at_ms) VALUES (?, ?, ?)',
    [scopeKey, sinceSeq, updatedAtMs]
  );
}

@Concurrent
export async function rdbClearScopeTask(
  context: common.Context,
  dbName: string,
  scopeKey: string
): Promise<void> {
  const rdb: relationalStore.RdbStore = await relationalStore.getRdbStore(context, {
    name: dbName,
    securityLevel: relationalStore.SecurityLevel.S2
  });
  await rdb.executeSql(SQL_CREATE_SNAPSHOT_TABLE);
  await rdb.executeSql(SQL_CREATE_CURSOR_TABLE);
  await rdb.executeSql('DELETE FROM account_contact_snapshot WHERE scope_key = ?', [scopeKey]);
  await rdb.executeSql('DELETE FROM account_sync_cursors WHERE scope_key = ?', [scopeKey]);
}

@Concurrent
export function parseContactDirectoryTask(dirRaw: string): Object | null {
  return JSON.parse(dirRaw);
}

@Concurrent
export function parseOrgTreeTask(orgRaw: string): Object | null {
  return JSON.parse(orgRaw);
}
