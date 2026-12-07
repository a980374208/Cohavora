// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export const SQL_CREATE_SNAPSHOT_TABLE: string =
  'CREATE TABLE IF NOT EXISTS account_contact_snapshot (' +
  'scope_key TEXT PRIMARY KEY, ' +
  'directory_json TEXT NOT NULL, ' +
  'org_tree_json TEXT NOT NULL, ' +
  'synced_at_ms INTEGER NOT NULL' +
  ')';

export const SQL_CREATE_CURSOR_TABLE: string =
  'CREATE TABLE IF NOT EXISTS account_sync_cursors (' +
  'scope_key TEXT PRIMARY KEY, ' +
  'since_seq INTEGER NOT NULL, ' +
  'updated_at_ms INTEGER NOT NULL' +
  ')';
