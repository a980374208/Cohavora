// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

/**
 * Mandatory MVD (Model + View + Delegate) lazy data source wrapping ArkUI IDataSource.
 * Always emits incremental ADD / DELETE / CHANGE operations via onDatasetChange instead of
 * reloading the entire list on single-item updates.
 */
export class CohavoraLazyDataSource<T> implements IDataSource {
  private items: Array<T> = [];
  private listeners: Array<DataChangeListener> = [];

  constructor(initialItems: Array<T> = []) {
    for (let i: number = 0; i < initialItems.length; i++) {
      this.items.push(initialItems[i]);
    }
  }

  public totalCount(): number {
    return this.items.length;
  }

  public getData(index: number): T {
    return this.items[index];
  }

  public getAllSnapshot(): Array<T> {
    const copy: Array<T> = [];
    for (let i: number = 0; i < this.items.length; i++) {
      copy.push(this.items[i]);
    }
    return copy;
  }

  public registerDataChangeListener(listener: DataChangeListener): void {
    if (this.listeners.indexOf(listener) < 0) {
      this.listeners.push(listener);
    }
  }

  public unregisterDataChangeListener(listener: DataChangeListener): void {
    const pos: number = this.listeners.indexOf(listener);
    if (pos >= 0) {
      this.listeners.splice(pos, 1);
    }
  }

  public setItemAt(index: number, item: T, key: string): void {
    if (index < 0 || index >= this.items.length) {
      return;
    }
    this.items[index] = item;
    const changeOp: DataChangeOperation = {
      type: DataOperationType.CHANGE,
      index: index,
      key: key
    };
    this.emitDatasetOperations([changeOp]);
  }

  public insertRange(index: number, additions: Array<T>, keyOf: (item: T) => string): void {
    if (additions.length === 0) {
      return;
    }
    const safeIndex: number = Math.min(Math.max(0, index), this.items.length);
    const keys: Array<string> = [];
    for (let i: number = 0; i < additions.length; i++) {
      keys.push(keyOf(additions[i]));
    }
    const chunkSize: number = 4096;
    for (let offset: number = 0; offset < additions.length; offset += chunkSize) {
      const slice: Array<T> = additions.slice(offset, offset + chunkSize);
      this.items.splice(safeIndex + offset, 0, ...slice);
    }
    const addOp: DataAddOperation = {
      type: DataOperationType.ADD,
      index: safeIndex,
      count: additions.length,
      key: keys
    };
    this.emitDatasetOperations([addOp]);
  }

  public removeRange(index: number, count: number): void {
    if (count <= 0 || index < 0 || index >= this.items.length) {
      return;
    }
    const safeCount: number = Math.min(count, this.items.length - index);
    this.items.splice(index, safeCount);
    const delOp: DataDeleteOperation = {
      type: DataOperationType.DELETE,
      index: index,
      count: safeCount
    };
    this.emitDatasetOperations([delOp]);
  }

  public updateItems(
    next: Array<T>,
    keyOf: (item: T) => string,
    sameContent: (a: T, b: T) => boolean,
    renderKeyOf?: (item: T) => string
  ): void {
    const prev: Array<T> = this.items;
    if (prev.length === 0 && next.length === 0) {
      return;
    }

    const effKey = (item: T): string => (renderKeyOf !== undefined ? renderKeyOf(item) : keyOf(item));

    if (prev.length === 0) {
      this.insertRange(0, next, effKey);
      return;
    }

    if (next.length === 0) {
      this.removeRange(0, prev.length);
      return;
    }

    const nextKeys: Set<string> = new Set<string>();
    for (let i: number = 0; i < next.length; i++) {
      nextKeys.add(keyOf(next[i]));
    }

    // Build surviving sequence after deleting removed keys from back to front.
    const ops: Array<DataOperation> = [];
    const surviving: Array<T> = [];
    const survivingKeys: Array<string> = [];
    for (let i: number = 0; i < prev.length; i++) {
      surviving.push(prev[i]);
      survivingKeys.push(keyOf(prev[i]));
    }

    let deleteRunEnd: number = -1;
    let deleteRunCount: number = 0;
    for (let i: number = surviving.length - 1; i >= 0; i--) {
      const k: string = survivingKeys[i];
      if (!nextKeys.has(k)) {
        if (deleteRunEnd === -1) {
          deleteRunEnd = i;
          deleteRunCount = 1;
        } else if (i === deleteRunEnd - deleteRunCount) {
          deleteRunCount += 1;
        } else {
          const flushStart: number = deleteRunEnd - deleteRunCount + 1;
          const delOp: DataDeleteOperation = {
            type: DataOperationType.DELETE,
            index: flushStart,
            count: deleteRunCount
          };
          ops.push(delOp);
          surviving.splice(flushStart, deleteRunCount);
          survivingKeys.splice(flushStart, deleteRunCount);
          deleteRunEnd = i;
          deleteRunCount = 1;
        }
      } else if (deleteRunEnd !== -1) {
        const flushStart: number = deleteRunEnd - deleteRunCount + 1;
        const delOp: DataDeleteOperation = {
          type: DataOperationType.DELETE,
          index: flushStart,
          count: deleteRunCount
        };
        ops.push(delOp);
        surviving.splice(flushStart, deleteRunCount);
        survivingKeys.splice(flushStart, deleteRunCount);
        deleteRunEnd = -1;
        deleteRunCount = 0;
      }
    }
    if (deleteRunEnd !== -1) {
      const flushStart: number = deleteRunEnd - deleteRunCount + 1;
      const delOp: DataDeleteOperation = {
        type: DataOperationType.DELETE,
        index: flushStart,
        count: deleteRunCount
      };
      ops.push(delOp);
      surviving.splice(flushStart, deleteRunCount);
      survivingKeys.splice(flushStart, deleteRunCount);
    }

    // Check if surviving keys form an exact ordered subsequence of next.
    let orderAligned: boolean = surviving.length <= next.length;
    if (orderAligned) {
      let sIdx: number = 0;
      for (let nIdx: number = 0; nIdx < next.length && sIdx < survivingKeys.length; nIdx++) {
        if (keyOf(next[nIdx]) === survivingKeys[sIdx]) {
          sIdx += 1;
        }
      }
      if (sIdx !== survivingKeys.length) {
        orderAligned = false;
      }
    }

    // Detect single-element reorder and emit DataOperationType.MOVE when surviving matches next as a permutation.
    let movedTargetIndex: number = -1;
    if (!orderAligned && surviving.length === next.length && surviving.length >= 2) {
      const nextSeqKeys: Array<string> = [];
      for (let i: number = 0; i < next.length; i++) {
        nextSeqKeys.push(keyOf(next[i]));
      }
      let left: number = 0;
      while (left < survivingKeys.length && survivingKeys[left] === nextSeqKeys[left]) {
        left += 1;
      }
      let right: number = survivingKeys.length - 1;
      while (right > left && survivingKeys[right] === nextSeqKeys[right]) {
        right -= 1;
      }
      let moveFrom: number = -1;
      let moveTo: number = -1;
      if (left < right && survivingKeys[left] === nextSeqKeys[right]) {
        let forwardMatch: boolean = true;
        for (let k: number = left; k < right; k++) {
          if (survivingKeys[k + 1] !== nextSeqKeys[k]) {
            forwardMatch = false;
            break;
          }
        }
        if (forwardMatch) {
          moveFrom = left;
          moveTo = right;
        }
      }
      if (moveFrom < 0 && left < right && survivingKeys[right] === nextSeqKeys[left]) {
        let backwardMatch: boolean = true;
        for (let k: number = left + 1; k <= right; k++) {
          if (survivingKeys[k - 1] !== nextSeqKeys[k]) {
            backwardMatch = false;
            break;
          }
        }
        if (backwardMatch) {
          moveFrom = right;
          moveTo = left;
        }
      }
      if (moveFrom >= 0 && moveTo >= 0) {
        surviving.splice(moveFrom, 1);
        surviving.splice(moveTo, 0, next[moveTo]);
        const movedKey: string = survivingKeys.splice(moveFrom, 1)[0];
        survivingKeys.splice(moveTo, 0, movedKey);
        const moveOp: DataMoveOperation = {
          type: DataOperationType.MOVE,
          index: { from: moveFrom, to: moveTo }
        };
        if (renderKeyOf !== undefined) {
          moveOp.key = renderKeyOf(next[moveTo]);
        }
        ops.push(moveOp);
        movedTargetIndex = moveTo;
        orderAligned = true;
      }
    }

    if (!orderAligned) {
      const clearAll: DataDeleteOperation = {
        type: DataOperationType.DELETE,
        index: 0,
        count: prev.length
      };
      const allKeys: Array<string> = [];
      const newItems: Array<T> = [];
      for (let i: number = 0; i < next.length; i++) {
        allKeys.push(effKey(next[i]));
        newItems.push(next[i]);
      }
      const addAll: DataAddOperation = {
        type: DataOperationType.ADD,
        index: 0,
        count: next.length,
        key: allKeys
      };
      this.items = newItems;
      this.emitDatasetOperations([clearAll, addAll]);
      return;
    }

    // Emit contiguous ADD runs for inserted items and CHANGE ops for modified existing items.
    let cursor: number = 0;
    while (cursor < next.length) {
      const idKey: string = keyOf(next[cursor]);
      if (cursor < survivingKeys.length && survivingKeys[cursor] === idKey) {
        if (cursor !== movedTargetIndex && !sameContent(surviving[cursor], next[cursor])) {
          surviving[cursor] = next[cursor];
          const chgOp: DataChangeOperation = {
            type: DataOperationType.CHANGE,
            index: cursor,
            key: effKey(next[cursor])
          };
          ops.push(chgOp);
        }
        cursor += 1;
      } else {
        const addStart: number = cursor;
        const nextSurvivor: string | undefined = survivingKeys[cursor];
        const addBatchKeys: Array<string> = [];
        while (
          cursor < next.length &&
          (nextSurvivor === undefined || nextSurvivor !== keyOf(next[cursor]))
        ) {
          const item: T = next[cursor];
          surviving.splice(cursor, 0, item);
          survivingKeys.splice(cursor, 0, keyOf(item));
          addBatchKeys.push(effKey(item));
          cursor += 1;
        }
        const addOp: DataAddOperation = {
          type: DataOperationType.ADD,
          index: addStart,
          count: addBatchKeys.length,
          key: addBatchKeys
        };
        ops.push(addOp);
      }
    }

    this.items = surviving;
    if (ops.length > 0) {
      this.emitDatasetOperations(ops);
    }
  }

  private emitDatasetOperations(operations: Array<DataOperation>): void {
    if (operations.length === 0) {
      return;
    }
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i].onDatasetChange(operations);
    }
  }
}
