// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Unit tests for applyNodeRenames: migrating persisted state when a node is
// renamed via 'previousNames'. Covers the node record move, edge sub-record
// remap on sibling nodes, conflict name rewrites, case-insensitive matching,
// and safe re-runs (current name already populated).

import { ContextualLogger } from '../common/logger'
import { applyNodeRenames } from './settings'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('NodeRename')

	let fails = 0
	let assertions = 0
	let testName = ''
	const assert = (cond: boolean, msg: string) => {
		if (!cond) {
			logger.error(`"${testName}" failed: ${colors.error(msg)}`)
			++fails
		}
		++assertions
	}

	// ---- top-level node record is moved to the new name ----
	testName = 'node record moved'
	{
		const obj: any = {
			version: '1.0.0',
			OLD: { lastCl: 42, edges: {} }
		}
		const res = applyNodeRenames(obj, [{ newName: 'NEW', previousNames: ['OLD'] }])
		assert(obj.OLD === undefined, 'old node key should be removed')
		assert(obj.NEW && obj.NEW.lastCl === 42, 'state should move under the new name')
		assert(res.changedNodes.indexOf('NEW') >= 0, 'NEW should be reported as changed')
		assert(res.removedNames.indexOf('OLD') >= 0, 'OLD should be reported for DB deletion')
		assert(res.mutated, 'mutated should be true after a move')
	}

	// ---- user-supplied previousNames need not be upper case ----
	testName = 'case-insensitive previousNames'
	{
		const obj: any = { version: '1.0.0', OLD: { lastCl: 7, edges: {} } }
		applyNodeRenames(obj, [{ newName: 'new', previousNames: ['old'] }])
		assert(obj.NEW && obj.NEW.lastCl === 7, 'lower-case rename inputs should still match/target upper-case keys')
		assert(obj.OLD === undefined && obj.old === undefined, 'old key gone regardless of case')
	}

	// ---- sibling edge targeting the renamed node is remapped ----
	testName = 'sibling edge remapped'
	{
		const obj: any = {
			version: '1.0.0',
			SIBLING: { lastCl: 1, edges: { OLD: { lastCl: 99 }, OTHER: { lastCl: 5 } } },
			OLD: { lastCl: 42, edges: {} }
		}
		applyNodeRenames(obj, [{ newName: 'NEW', previousNames: ['OLD'] }])
		assert(obj.SIBLING.edges.NEW && obj.SIBLING.edges.NEW.lastCl === 99, 'sibling edge should be rekeyed to NEW')
		assert(obj.SIBLING.edges.OLD === undefined, 'stale sibling edge key should be removed')
		assert(obj.SIBLING.edges.OTHER && obj.SIBLING.edges.OTHER.lastCl === 5, 'unrelated edges untouched')
	}

	// ---- conflict blocked/target names are rewritten ----
	testName = 'conflict names rewritten'
	{
		const obj: any = {
			version: '1.0.0',
			OLD: { lastCl: 42, edges: {}, conflicts: [{ blockedBranchName: 'OLD', targetBranchName: 'DOWNSTREAM', cl: 1 }] },
			SIBLING: { lastCl: 1, edges: {}, conflicts: [{ blockedBranchName: 'SIBLING', targetBranchName: 'OLD', cl: 2 }] }
		}
		applyNodeRenames(obj, [{ newName: 'NEW', previousNames: ['OLD'] }])
		assert(obj.NEW.conflicts[0].blockedBranchName === 'NEW', 'own-record blocked name should become NEW')
		assert(obj.NEW.conflicts[0].targetBranchName === 'DOWNSTREAM', 'unrelated target name untouched')
		assert(obj.SIBLING.conflicts[0].targetBranchName === 'NEW', 'sibling conflict target should become NEW')
		assert(obj.SIBLING.conflicts[0].blockedBranchName === 'SIBLING', 'sibling blocked name untouched')
	}

	// ---- safe to re-run: both names have state, so neither is touched ----
	testName = 'safe re-run keeps both records'
	{
		const obj: any = {
			version: '1.0.0',
			NEW: { lastCl: 100, edges: {} },   // live state accrued under the new name
			OLD: { lastCl: 42, edges: {} }     // leftover, can't be merged into NEW
		}
		const res = applyNodeRenames(obj, [{ newName: 'NEW', previousNames: ['OLD'] }])
		assert(obj.NEW.lastCl === 100, 'live NEW state must not be clobbered by the old record')
		assert(obj.OLD && obj.OLD.lastCl === 42, 'old record kept: it is the only copy of that history')
		assert(res.removedNames.length === 0, 'nothing reported for DB deletion')
		assert(res.collisions.length === 1, 'the clash should be reported')
		assert(!res.mutated, 'mutated should be false when nothing could be moved')
	}

	// ---- an edge sub-record clash is reported, not dropped ----
	testName = 'edge clash keeps both sub-records'
	{
		const obj: any = {
			version: '1.0.0',
			SIBLING: { lastCl: 1, edges: { OLD: { lastCl: 99 }, NEW: { lastCl: 120 } } },
			NEW: { lastCl: 5, edges: {} }
		}
		const res = applyNodeRenames(obj, [{ newName: 'NEW', previousNames: ['OLD'] }])
		assert(obj.SIBLING.edges.NEW.lastCl === 120, 'live NEW edge must not be clobbered')
		assert(obj.SIBLING.edges.OLD && obj.SIBLING.edges.OLD.lastCl === 99, 'old edge sub-record kept')
		assert(res.collisions.length === 1, 'the edge clash should be reported')
	}

	// ---- no matching records is a no-op (old name never existed) ----
	testName = 'no-op when nothing matches'
	{
		const obj: any = { version: '1.0.0', ALPHA: { lastCl: 1, edges: {} } }
		const res = applyNodeRenames(obj, [{ newName: 'NEW', previousNames: ['OLD'] }])
		assert(obj.ALPHA && obj.ALPHA.lastCl === 1, 'unrelated node untouched')
		assert(res.changedNodes.length === 0, 'nothing changed')
		// OLD never existed, so it is NOT reported for deletion (no record to remove)
		assert(res.removedNames.length === 0, 'no removals reported when old name never existed')
		assert(!res.mutated, 'mutated should be false when nothing matched')
	}

	// ---- empty renames list returns clean ----
	testName = 'empty renames'
	{
		const obj: any = { version: '1.0.0', ALPHA: { lastCl: 1 } }
		const res = applyNodeRenames(obj, [])
		assert(res.changedNodes.length === 0 && res.removedNames.length === 0, 'empty input yields empty result')
		assert(!res.mutated, 'mutated should be false for empty input')
	}

	if (fails === 0) {
		logger.info(`NodeRename tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`NodeRename tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
