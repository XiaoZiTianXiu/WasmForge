// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { ContextualLogger } from '../common/logger'
import {
	recordIntegrationCollision,
	getIntegrationCollisionLog,
	_clearIntegrationCollisionLog,
} from './integration-collision-log'

// Unit tests for the in-memory integration-collision audit ring buffer surfaced on
// the admin page. Pins: most-recent-first ordering, a timestamp is stamped, and the
// buffer is bounded so a storm of swallows can't grow memory without limit.
export async function runTests(parentLogger: ContextualLogger): Promise<number> {
	const logger = parentLogger.createChild('IntegrationCollisionLog')
	let fails = 0
	let assertions = 0
	const assert = (cond: boolean, msg: string) => {
		++assertions
		if (!cond) {
			logger.error(`FAILED: ${msg}`)
			++fails
		}
	}

	const entry = (collidingCl: number) => {
		return {
			edge: 'Main -> Dev-Example',
			sourceCl: 1000,
			collidingCl,
			fileCount: 3,
			outcome: 'reclaimed-retry-pending' as const,
			detail: 'some change',
		}
	}

	// record + read back, most-recent-first, with a stamped time.
	{
		_clearIntegrationCollisionLog()
		recordIntegrationCollision(entry(1))
		recordIntegrationCollision(entry(2))
		const log = getIntegrationCollisionLog()
		assert(log.length === 2, 'two records -> two entries')
		assert(log[0].collidingCl === 2, 'most recent first')
		assert(log[1].collidingCl === 1, 'older second')
		assert(!!log[0].time && !isNaN(Date.parse(log[0].time)), 'a valid ISO time is stamped')
	}

	// Bounded ring buffer: never exceeds the cap, keeps the newest.
	{
		_clearIntegrationCollisionLog()
		const N = 150
		for (let i = 1; i <= N; ++i) {
			recordIntegrationCollision(entry(i))
		}
		const log = getIntegrationCollisionLog()
		assert(log.length <= 100, `buffer is bounded (got ${log.length})`)
		assert(log[0].collidingCl === N, 'newest entry is retained at the front')
		assert(log[log.length - 1].collidingCl > N - 100, 'oldest retained entry is within the window, not the very first')
	}

	_clearIntegrationCollisionLog()

	if (fails === 0) {
		logger.info(`Integration-collision log tests passed (${assertions} assertions)`)
	}
	return fails
}
