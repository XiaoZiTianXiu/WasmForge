// WasmForge OPFS Multi-Tab Lease Broker (SharedWorker)
// Coordinates multiple browser tabs open on the same origin/scope so only one primary writer tab
// prunes obsolete OPFS hashes or mutates index.json at a time, eliminating multi-tab OPFS lock races.
'use strict';

/** @type {Map<string, Array<{ port: MessagePort, tabId: string, slotId: number, lastSeen: number }>>} */
const scopes = new Map();
let nextSlotId = 1;

function getScopeList(scopeHash) {
  let list = scopes.get(scopeHash);
  if (!list) {
    list = [];
    scopes.set(scopeHash, list);
  }
  return list;
}

function broadcastRoles(scopeHash) {
  const list = scopes.get(scopeHash);
  if (!list || !list.length) {
    scopes.delete(scopeHash);
    return;
  }
  const primary = list[0];
  for (let i = 0; i < list.length; i++) {
    const entry = list[i];
    try {
      entry.port.postMessage({
        type: 'lease',
        scopeHash,
        tabId: entry.tabId,
        slotId: entry.slotId,
        isPrimaryWriter: entry === primary,
        peerCount: list.length,
      });
    } catch (e) {
      // Closed port will be pruned on next sweep
    }
  }
}

function removeEntry(scopeHash, port) {
  const list = scopes.get(scopeHash);
  if (!list) return;
  const idx = list.findIndex((e) => e.port === port);
  if (idx !== -1) {
    list.splice(idx, 1);
    broadcastRoles(scopeHash);
  }
}

// Reap tabs that vanished without sending 'release' (e.g., hard tab crash) after 45s without heartbeat
setInterval(() => {
  const now = Date.now();
  for (const [scopeHash, list] of scopes.entries()) {
    const before = list.length;
    for (let i = list.length - 1; i >= 0; i--) {
      if (now - list[i].lastSeen > 45000) {
        try { list[i].port.close(); } catch (e) {}
        list.splice(i, 1);
      }
    }
    if (list.length !== before) {
      broadcastRoles(scopeHash);
    }
  }
}, 15000);

self.onconnect = (event) => {
  const port = event.ports && event.ports[0];
  if (!port) return;
  let boundScope = null;

  port.onmessage = (ev) => {
    const msg = ev.data || {};
    if (msg.type === 'register' && typeof msg.scopeHash === 'string') {
      if (boundScope && boundScope !== msg.scopeHash) {
        removeEntry(boundScope, port);
      }
      boundScope = msg.scopeHash;
      const list = getScopeList(boundScope);
      let entry = list.find((e) => e.port === port);
      if (!entry) {
        entry = {
          port,
          tabId: String(msg.tabId || ('tab-' + nextSlotId)),
          slotId: nextSlotId++,
          lastSeen: Date.now(),
        };
        list.push(entry);
      } else {
        entry.lastSeen = Date.now();
      }
      broadcastRoles(boundScope);
    } else if (msg.type === 'heartbeat' && boundScope) {
      const list = scopes.get(boundScope);
      const entry = list && list.find((e) => e.port === port);
      if (entry) entry.lastSeen = Date.now();
    } else if (msg.type === 'release' && boundScope) {
      removeEntry(boundScope, port);
      boundScope = null;
    }
  };

  port.onmessageerror = () => {
    if (boundScope) removeEntry(boundScope, port);
  };

  port.start();
};
