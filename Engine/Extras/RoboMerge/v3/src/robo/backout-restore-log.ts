// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// In-memory record of recent stomp backout-restore decisions, surfaced on the
// admin panel. This is the data an administrator looks at to decide whether the
// auto-restore logic is behaving and whether to pull its kill switch.
//
// Ephemeral, like the admin overrides: a fixed-size ring buffer in process
// memory, lost on restart. It is operational telemetry, not persisted state.

export type BackoutRestoreLogOutcome = 'restored' | 'blocked' | 'failed' | 'redundant'

export interface BackoutRestoreLogEntry {
	time: string            // ISO timestamp
	target: string          // target branch name
	sourceCl: number        // source CL of the backout being processed
	newCl: number           // CL opened on the target
	outcome: BackoutRestoreLogOutcome
	fileCount: number       // files restored (for 'restored'), else 0
	detail?: string         // short reason for 'blocked' / 'failed'
	swarmURL?: string       // server's Swarm base, for the admin page CL links
}

const MAX_ENTRIES = 50
const entries: BackoutRestoreLogEntry[] = []

export function recordBackoutRestoreDecision(entry: Omit<BackoutRestoreLogEntry, 'time'>) {
	entries.push({ time: new Date().toISOString(), ...entry })
	if (entries.length > MAX_ENTRIES) {
		entries.splice(0, entries.length - MAX_ENTRIES)
	}
}

// Most-recent-first copy for display.
export function getBackoutRestoreLog(): BackoutRestoreLogEntry[] {
	return entries.slice().reverse()
}

// Test hook.
export function _clearBackoutRestoreLog() {
	entries.length = 0
}
