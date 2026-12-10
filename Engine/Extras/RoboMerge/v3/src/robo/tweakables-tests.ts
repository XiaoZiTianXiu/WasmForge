// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Unit tests for the admin tweakables layer: the RoboArgs override mechanism,
// the registry's validation/apply/reset, drift reporting, and that log
// verbosity routes to the logger rather than the override map.

import { ContextualLogger } from '../common/logger'
import { Args } from '../common/args'
import { RoboArgs } from './roboargs'
import { applyTweakable, getTweakableView } from './tweakables'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

// Minimal args covering every field the tweakable getters read. vault points at
// a path with no vault.json, which Vault tolerates (warns, stays invalid).
function makeArgs(): Args {
	return {
		vault: '/nonexistent-vault-for-tests',
		maxStompFileCount: 20000,
		stompVerifyBatchSize: 1000,
		maxReconsiderFiles: 50000,
		exclusiveLockOpenedsToRun: 100,
		slowMergeNoRetrySeconds: 600,
		stompBackoutRestoreGloballyDisabled: false,
		mcpMode: 'full',
	}
}

function viewFor(key: string) {
	return getTweakableView().find(t => t.key === key)!
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('Tweakables')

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

	const savedLogLevel = ContextualLogger.getLogLevel()

	// ---- RoboArgs override / effective / clear ----
	testName = 'RoboArgs override basics'
	RoboArgs.Init(makeArgs())
	assert(RoboArgs.maxStompFileCount === 20000, 'boot value should pass through')
	assert(!RoboArgs.isOverridden('maxStompFileCount'), 'no override after Init')
	RoboArgs.setOverride('maxStompFileCount', 5)
	assert(RoboArgs.maxStompFileCount === 5, 'override should take effect')
	assert(RoboArgs.isOverridden('maxStompFileCount'), 'isOverridden should report true')
	RoboArgs.clearOverride('maxStompFileCount')
	assert(RoboArgs.maxStompFileCount === 20000, 'clear should restore boot value')

	testName = 'RoboArgs Init clears overrides'
	RoboArgs.setOverride('maxReconsiderFiles', 1)
	RoboArgs.Init(makeArgs())
	assert(!RoboArgs.isOverridden('maxReconsiderFiles'), 'Init should drop prior overrides')

	testName = 'stompVerifyBatchSize override still clamps to >= 1'
	RoboArgs.setOverride('stompVerifyBatchSize', 0)
	assert(RoboArgs.stompVerifyBatchSize === 1, 'getter must clamp an override of 0 up to 1')
	RoboArgs.clearOverride('stompVerifyBatchSize')

	// ---- Registry: int validation ----
	testName = 'int tweakable validation'
	RoboArgs.Init(makeArgs())
	let r = applyTweakable('maxStompFileCount', '50')
	assert(r.ok, 'valid int should apply')
	assert(RoboArgs.maxStompFileCount === 50, 'applied int should be live')
	r = applyTweakable('maxStompFileCount', '-1')
	assert(!r.ok && (r as any).status === 400, 'below-min int should be rejected with 400')
	r = applyTweakable('maxStompFileCount', 'notanumber')
	assert(!r.ok && (r as any).status === 400, 'non-numeric int should be rejected')
	assert(RoboArgs.maxStompFileCount === 50, 'rejected changes must not alter the live value')

	// ---- Registry: bool validation / coercion ----
	testName = 'bool tweakable validation'
	RoboArgs.Init(makeArgs())
	r = applyTweakable('stompBackoutRestoreGloballyDisabled', 'true')
	assert(r.ok, 'string "true" should apply')
	assert(RoboArgs.stompBackoutRestoreGloballyDisabled === true, 'kill switch should be on')
	r = applyTweakable('stompBackoutRestoreGloballyDisabled', false)
	assert(r.ok, 'boolean false should apply')
	assert(RoboArgs.stompBackoutRestoreGloballyDisabled === false, 'kill switch should be off')
	r = applyTweakable('stompBackoutRestoreGloballyDisabled', 'maybe')
	assert(!r.ok, 'non-boolean should be rejected')

	// ---- Registry: drift + reset to boot ----
	testName = 'drift reporting and reset-to-boot'
	RoboArgs.Init(makeArgs())
	assert(viewFor('maxStompFileCount').overridden === false, 'no drift at boot')
	applyTweakable('maxStompFileCount', '7')
	assert(viewFor('maxStompFileCount').overridden === true, 'drift after override')
	// Setting back to the boot value should drop the override, not store it.
	applyTweakable('maxStompFileCount', '20000')
	assert(viewFor('maxStompFileCount').overridden === false, 'setting boot value clears drift')
	assert(!RoboArgs.isOverridden('maxStompFileCount'), 'reset-to-boot should clear the override entry')

	// ---- Registry: old/new values reported ----
	testName = 'applyTweakable reports old and new values'
	RoboArgs.Init(makeArgs())
	const res = applyTweakable('exclusiveLockOpenedsToRun', '250')
	assert(res.ok && (res as any).oldValue === 100 && (res as any).newValue === 250,
		'should report 100 -> 250')

	// ---- Registry: unknown key ----
	testName = 'unknown tweakable'
	r = applyTweakable('noSuchKey', '1')
	assert(!r.ok && (r as any).status === 404, 'unknown key should be 404')

	// ---- logVerbosity routes to the logger, not the override map ----
	testName = 'logVerbosity routes to ContextualLogger'
	RoboArgs.Init(makeArgs())
	r = applyTweakable('logVerbosity', 'verbose')
	assert(r.ok, 'valid log level should apply')
	assert(ContextualLogger.getLogLevel() === 'verbose', 'logger level should change')
	assert(!RoboArgs.isOverridden('logVerbosity'), 'logVerbosity must not land in the override map')
	r = applyTweakable('logVerbosity', 'nonsense')
	assert(!r.ok, 'invalid log level should be rejected')

	// restore global logger state
	ContextualLogger.setLogLevel(savedLogLevel, logger)

	if (fails === 0) {
		logger.info(`Tweakables tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`Tweakables tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
