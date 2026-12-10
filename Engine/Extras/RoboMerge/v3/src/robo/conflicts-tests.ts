// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { ContextualLogger } from '../common/logger'
import { Branch } from './branch-interfaces'
import { BotConfig } from './branchdefs'
import { PersistentConflict, Resolution } from './conflict-interfaces'
import { Conflicts } from './conflicts'
import { BotEventTriggers } from './events'
import { Context } from './settings'

// A cl blocked on several edges of a node has one conflict per edge. Acknowledging or skipping it
// on one edge must leave the others alone.
export async function runTests(parentLogger: ContextualLogger): Promise<number> {
	const logger = parentLogger.createChild('Conflicts')
	let fails = 0
	let assertions = 0
	const assert = (cond: boolean, msg: string) => {
		++assertions
		if (!cond) {
			logger.error(`FAILED: ${msg}`)
			++fails
		}
	}

	const NODE = 'FN_DEV'
	const branch = (name: string) => ({ name, upperName: name.toUpperCase() } as Branch)
	const physics = branch('Dev-Physics')
	const perfb = branch('Dev-PerfB')

	const conflict = (cl: number, target?: string): PersistentConflict => ({
		blockedBranchName: NODE, cl, sourceCl: cl, author: 'a', owner: 'a', kind: target ? 'Merge conflict' : 'Syntax error',
		time: new Date, nagCount: 0, ugsIssue: -1, ...(target ? { targetBranchName: target.toUpperCase() } : {})
	} as PersistentConflict)

	let unblocked: PersistentConflict[] = []
	const make = () => {
		const persisted = [conflict(100, 'Dev-Physics'), conflict(100, 'Dev-PerfB'), conflict(200), conflict(200, 'Dev-PerfB')]
		const persistence = { get: () => persisted, set: () => {} } as unknown as Context
		const triggers = new BotEventTriggers('TEST', {} as BotConfig)
		unblocked = []
		triggers.onBranchUnblocked(c => unblocked.push(c))
		return new Conflicts(NODE, triggers, persistence, '', false, logger)
	}
	const find = (conflicts: Conflicts, cl: number, target?: string) => conflicts.getConflicts()
		.find(c => c.cl === cl && c.targetBranchName === (target && target.toUpperCase()))

	{
		const conflicts = make()
		assert(conflicts.acknowledgeConflict('fred', 100, physics), 'edge acknowledge finds its conflict')
		assert(find(conflicts, 100, 'Dev-Physics')!.acknowledger === 'fred', 'the edge\'s conflict is acknowledged')
		assert(!find(conflicts, 100, 'Dev-PerfB')!.acknowledger, 'the other edge blocked by the same cl is not')

		conflicts.acknowledgeConflict('wilma', 100, perfb)
		assert(conflicts.unacknowledgeConflict(100, physics), 'edge unacknowledge finds its conflict')
		assert(!find(conflicts, 100, 'Dev-Physics')!.acknowledger, 'the edge\'s conflict is unacknowledged')
		assert(find(conflicts, 100, 'Dev-PerfB')!.acknowledger === 'wilma', 'the other edge keeps its acknowledgement')
	}

	{
		const conflicts = make()
		assert(!conflicts.acknowledgeConflict('fred', 100), 'a node acknowledge does not reach edge conflicts')
		assert(conflicts.acknowledgeConflict('fred', 200), 'a node acknowledge finds the node\'s own blockage')
		assert(find(conflicts, 200)!.acknowledger === 'fred' && !find(conflicts, 200, 'Dev-PerfB')!.acknowledger,
			'and only that')
	}

	const force = (target: string, forcedCl: number) => ({ nodeOrEdgeName: target, sourceBranchUpperName: NODE,
		targetBranchUpperName: target.toUpperCase(), forcedCl, previousCl: forcedCl - 1, culprit: 'fred', reason: 'r', isSkip: true,
		skipReasonCode: 'willredo' })

	{
		const conflicts = make()
		conflicts.onForcedLastCl(force('Dev-Physics', 100))
		assert(!find(conflicts, 100, 'Dev-Physics'), 'skipping on an edge removes its conflict')
		assert(unblocked.length === 1 && unblocked[0].targetBranchName === 'DEV-PHYSICS'
			&& unblocked[0].resolution === Resolution.SKIPPED && unblocked[0].resolvingReasonCode === 'willredo',
			'only that conflict is reported, as skipped with its reason code')
		assert(!!find(conflicts, 100, 'Dev-PerfB'), 'the other edge blocked by the same cl keeps its conflict')
	}

	{
		const conflicts = make()
		conflicts.onForcedLastCl(force(NODE, 200))
		assert(!find(conflicts, 200), 'forcing the node to its blockage removes it')
		assert(unblocked.length === 1 && !unblocked[0].targetBranchName && unblocked[0].resolution === Resolution.SKIPPED,
			'only the node\'s blockage is reported, as skipped')
		assert(!!find(conflicts, 200, 'Dev-PerfB'), 'an edge blocked by the same cl keeps its conflict')
	}

	logger.info(`Conflicts: ${assertions - fails}/${assertions} passed`)
	return fails
}
