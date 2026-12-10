// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { ContextualLogger } from '../common/logger'
import { Context } from './settings'
import { PauseState } from './state-interfaces'
import { BlockagePauseInfoMinimal } from './status-types'

// Acknowledging a blockage holds off RoboMerge's next retry for a while, and never brings one forward
export async function runTests(parentLogger: ContextualLogger): Promise<number> {
	const logger = parentLogger.createChild('PauseState')
	let fails = 0
	let assertions = 0
	const assert = (cond: boolean, msg: string) => {
		++assertions
		if (!cond) {
			logger.error(`FAILED: ${msg}`)
			++fails
		}
	}

	const context = { get: () => undefined, set: () => {} } as unknown as Context
	const blockage = { type: 'branch-stop', change: 100, sourceCl: 100, owner: 'someone', author: 'someone' } as unknown as BlockagePauseInfoMinimal
	const minutesFromNow = (state: PauseState) => (new Date(state.blockagePauseInfo!.endsAt!).getTime() - Date.now()) / 60000

	{
		const state = new PauseState(() => {}, context)
		state.block({ ...blockage }, 5 * 60)
		assert(Math.abs(minutesFromNow(state) - 5) < 0.1, 'a fresh blockage retries after 5 minutes')
		state.acknowledge('resolver')
		assert(Math.abs(minutesFromNow(state) - 10) < 0.1, `acknowledging pushes the retry to 10 minutes out (${minutesFromNow(state)})`)
		assert(state.blockagePauseInfo!.acknowledger === 'resolver', 'and records who acknowledged')
		state.unblock()
	}

	{
		const state = new PauseState(() => {}, context)
		state.block({ ...blockage }, 60 * 60)
		state.acknowledge('resolver')
		assert(Math.abs(minutesFromNow(state) - 60) < 0.1, `a retry already further out than the leeway is left alone (${minutesFromNow(state)})`)
		state.unblock()
	}

	{
		const state = new PauseState(() => {}, context)
		state.block({ ...blockage })
		state.acknowledge('resolver')
		assert(!state.blockagePauseInfo!.endsAt, 'a blockage with no automatic retry gets none from acknowledging')
		state.unblock()
	}

	{
		const state = new PauseState(() => {}, context)
		state.acknowledge('resolver')
		assert(!state.isBlocked(), 'acknowledging an unblocked edge does nothing')
	}

	if (fails === 0) {
		logger.info(`pause-state: ${assertions} assertion(s) passed`)
	}
	return fails
}
