// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// In-memory record of recent 'already integrated in pending changelist' collisions
// that RoboMerge swallowed -- i.e. reclaimed the stranded changelist and let the merge
// re-run next tick, instead of raising an empty "Integration error" block and paging
// people. This is the data an administrator watches after a deploy to judge whether the
// swallow is papering over a real, recurring problem, and to see the exact stranded CL
// behind each occurrence so it can be investigated.
//
// Ephemeral, like the admin overrides and the backout-restore log: a fixed-size ring
// buffer in process memory, lost on restart. Operational telemetry, not persisted state.

export type IntegrationCollisionOutcome = 'reclaimed-retry-pending' | 'reclaim-failed'

export interface IntegrationCollisionLogEntry {
	time: string             // ISO timestamp
	edge: string             // "source -> target"
	sourceCl: number         // source change being integrated when the collision hit
	collidingCl: number      // the stranded pending CL already open on the client
	fileCount: number        // files open in the colliding CL (-1 if it couldn't be counted)
	outcome: IntegrationCollisionOutcome
	detail?: string          // colliding CL's first description line / extra context
	swarmURL?: string        // server's Swarm base, for the admin-page CL links
}

const MAX_ENTRIES = 100
const entries: IntegrationCollisionLogEntry[] = []

export function recordIntegrationCollision(entry: Omit<IntegrationCollisionLogEntry, 'time'>) {
	entries.push({ time: new Date().toISOString(), ...entry })
	if (entries.length > MAX_ENTRIES) {
		entries.splice(0, entries.length - MAX_ENTRIES)
	}
}

// Most-recent-first copy for display.
export function getIntegrationCollisionLog(): IntegrationCollisionLogEntry[] {
	return entries.slice().reverse()
}

// Test hook.
export function _clearIntegrationCollisionLog() {
	entries.length = 0
}
