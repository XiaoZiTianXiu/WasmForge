// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { ContextualLogger } from '../common/logger'
import { computeBlockageOps, FailureKind } from './status-types'

// Unit tests for the single source of truth on blockage operation availability.
// Every surface (Slack buttons, web UI branch view + acknowledge page, and the
// op handlers) derives from computeBlockageOps, so these assertions pin the one
// place the rules live.
export async function runTests(parentLogger: ContextualLogger): Promise<number> {
	const logger = parentLogger.createChild('BlockageOps')
	let fails = 0
	let assertions = 0
	const assert = (cond: boolean, msg: string) => {
		++assertions
		if (!cond) {
			logger.error(`FAILED: ${msg}`)
			++fails
		}
	}

	// No target action (e.g. a syntax error): only acknowledge.
	{
		const ops = computeBlockageOps({ kind: 'Syntax error', hasAction: false })
		assert(ops.acknowledge, 'acknowledge is always available')
		assert(!ops.shelf && !ops.stomp && !ops.skip && !ops.unlock && !ops.approve,
			'no target action -> no shelf/stomp/skip/unlock/approve')
	}

	// Merge conflict with a target: shelf + stomp + skip, no unlock, no approve.
	{
		const ops = computeBlockageOps({ kind: 'Merge conflict', hasAction: true })
		assert(ops.shelf, 'merge conflict -> shelf')
		assert(ops.stomp, 'merge conflict -> stomp')
		assert(ops.skip, 'merge conflict -> skip (allowed by default)')
		assert(!ops.unlock, 'merge conflict -> no unlock')
		assert(!ops.approve, 'merge conflict -> no approve')
		assert(!ops.submitShelf, 'merge conflict on an edge that takes no shelf -> no submit shelf')
	}

	// Submit Shelf: the same-server kinds RoboMerge would shelve, plus an exclusive check-out or an integration
	// error; only where the edge takes a shelf, only with a target.
	{
		for (const kind of ['Merge conflict', 'Exclusive check-out', 'Commit failure', 'Stomp backout restore needed', 'Integration error'] as FailureKind[]) {
			assert(computeBlockageOps({ kind, hasAction: true, shelfSubmitConfigured: true }).submitShelf, `${kind} + shelfSubmitConfigured -> submit shelf`)
		}
		for (const kind of ['Approval required', 'Syntax error', 'Blocked', 'Disallowed files', 'Transfer error'] as FailureKind[]) {
			assert(!computeBlockageOps({ kind, hasAction: true, shelfSubmitConfigured: true }).submitShelf, `${kind} -> no submit shelf`)
		}
		assert(!computeBlockageOps({ kind: 'Merge conflict', hasAction: false, shelfSubmitConfigured: true }).submitShelf,
			'no target action -> no submit shelf')
	}

	// Approval required with a target AND an approverFilter (opted in): approve; no stomp/unlock.
	{
		const ops = computeBlockageOps({ kind: 'Approval required', hasAction: true, approverConfigured: true })
		assert(ops.approve, 'approval required + approverConfigured -> approve')
		assert(!ops.stomp, 'approval required -> no stomp')
		assert(!ops.unlock, 'approval required -> no unlock')
	}

	// Approval required but no approverFilter (not opted in): no approve option.
	{
		const ops = computeBlockageOps({ kind: 'Approval required', hasAction: true })
		assert(!ops.approve, 'approval required without approverConfigured -> no approve (opt-in)')
	}

	// approve needs a target action like the others.
	{
		const ops = computeBlockageOps({ kind: 'Approval required', hasAction: false, approverConfigured: true })
		assert(!ops.approve, 'no target action -> no approve')
	}

	// The reported bug: stomp-backout-restore must offer shelf (the web UI used to hide it).
	{
		const ops = computeBlockageOps({ kind: 'Stomp backout restore needed', hasAction: true })
		assert(ops.shelf, 'stomp backout restore needed -> shelf (regression guard for the web UI drift)')
		assert(!ops.stomp, 'stomp backout restore needed -> no stomp')
		assert(!ops.unlock, 'stomp backout restore needed -> no unlock')
	}

	// Exclusive check-out: unlock only; never shelf or stomp.
	{
		const ops = computeBlockageOps({ kind: 'Exclusive check-out', hasAction: true })
		assert(ops.unlock, 'exclusive check-out -> unlock')
		assert(!ops.shelf, 'exclusive check-out -> no shelf')
		assert(!ops.stomp, 'exclusive check-out -> no stomp')
	}

	// Commit failure / Transfer error: shelf yes, stomp/unlock no.
	for (const kind of ['Commit failure', 'Transfer error'] as FailureKind[]) {
		const ops = computeBlockageOps({ kind, hasAction: true })
		assert(ops.shelf, `${kind} -> shelf`)
		assert(!ops.stomp, `${kind} -> no stomp`)
		assert(!ops.unlock, `${kind} -> no unlock`)
	}

	// disallowSkip suppresses skip only, not shelf/stomp.
	{
		const ops = computeBlockageOps({ kind: 'Merge conflict', hasAction: true, disallowSkip: true })
		assert(!ops.skip, 'disallowSkip -> no skip')
		assert(ops.shelf && ops.stomp, 'disallowSkip does not affect shelf/stomp')
	}

	// A kind not in SHELF_KINDS (e.g. Integration error) gets no shelf even with a target.
	{
		const ops = computeBlockageOps({ kind: 'Integration error', hasAction: true })
		assert(!ops.shelf, 'integration error -> no shelf (not a shelvable kind)')
	}

	if (fails === 0) {
		logger.info(`blockage-ops: ${assertions} assertion(s) passed`)
	}
	return fails
}
