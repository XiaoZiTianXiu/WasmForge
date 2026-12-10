// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FailureKind, ShelfSubmitStatus } from "./status-types";

export enum Resolution {
	RESOLVED = 'resolved',
	SKIPPED = 'skipped',
	CANCELLED = 'cancelled',
	DUNNO = 'fixed(?)'
}

// made to be minimal/serialisable
export interface PersistentConflict {
	// upper case branch names
	blockedBranchName: string
	targetBranchName?: string
	targetStream?: string

	cl: number
	sourceCl: number
	author: string
	owner: string

	kind: FailureKind
	approverConfigured?: boolean
	shelfSubmit?: ShelfSubmitStatus
	disableStompReason?: string
	time: Date

	nagCount: number
	lastNagTime?: Date

	ugsIssue: number

	resolution?: Resolution
	resolvingCl?: number
	resolvingAuthor?: string
	timeTakenToResolveSeconds?: number
	resolvingReason?: string
	resolvingReasonCode?: string   // machine-readable skip intent: 'willredo' | 'notrelevant'

	// Set when the Acknowledge button is clicked
	acknowledger?: string
	acknowledgedAt?: Date

	// Compact fingerprint of failure details for circumstance-change detection on retry.
	// Content varies by kind — see buildDetailsSnapshot() in conflicts.ts.
	// May be absent after a service restart if the persisted copy was shrunk for BSON limits.
	detailsSnapshot?: string[]
	detailsSnapshotTruncated?: boolean   // true if list exceeded MAX_SNAPSHOT_ENTRIES

	// Set at startup on a conflict another bot claims (previousBot) when moving it failed:
	// left open for the retry rather than closed because this bot no longer has the edge
	heldForMove?: boolean
}

export function PersistentConflictToString(conflict: PersistentConflict) {
	return `${conflict.blockedBranchName}->${conflict.targetBranchName}(${conflict.kind}) @ CL#${conflict.cl} (sourceCL: ${conflict.sourceCl})`
}