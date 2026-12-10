// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Registry of settings an administrator may change live from the admin panel
// without restarting the service. This is the single source of truth for the
// admin page, validation, and the IPC handlers (ipc.ts).
//
// Every change made here is EPHEMERAL: it lives only in process memory (see
// RoboArgs._overrides, or ContextualLogger for log level) and is lost on
// restart, at which point the value returns to the deployed env/argv config.
// To make a change permanent an operator must set the listed environment
// variable in the deployment -- the page surfaces `envVar` for exactly that.

import { ContextualLogger, isNpmLogLevel, NpmLogLevel, NpmLogLevelValues } from '../common/logger'
import { MCPMode, MCP_MODES, modeRank, parseMCPMode } from './mcp-mode'
import { RoboArgs } from './roboargs'

const tweakablesLogger = new ContextualLogger('Tweakables')

export type TweakableType = 'bool' | 'int' | 'enum' | 'string'

type ValidateResult = { ok: true, value: any } | { ok: false, error: string }

interface Tweakable {
	key: string
	label: string
	description: string
	type: TweakableType
	// Environment variable an operator sets to make the change permanent. Empty
	// for runtime-only levers (e.g. log verbosity) that have no boot arg.
	envVar: string
	enumValues?: string[]
	min?: number
	max?: number
	bootValue: () => any        // deployed value (from RoboArgs.args / logger init)
	effectiveValue: () => any   // current live value (override applied)
	validate: (raw: any) => ValidateResult
	apply: (value: any) => void // store the override / push to the live mechanism
	reset: () => void           // drop the override, returning to bootValue
}

// Shape sent to the admin page and returned by the getTweakables IPC handler.
export interface TweakableView {
	key: string
	label: string
	description: string
	type: TweakableType
	envVar: string
	enumValues?: string[]
	min?: number
	max?: number
	bootValue: any
	effectiveValue: any
	overridden: boolean
}

function boolTweakable(
	key: string, label: string, description: string, envVar: string): Tweakable {
	return {
		key, label, description, type: 'bool', envVar,
		bootValue: () => !!RoboArgs.args[key],
		effectiveValue: () => (RoboArgs as any)[key],
		validate: (raw: any) => {
			if (raw === true || raw === false) return { ok: true, value: raw }
			if (raw === 'true') return { ok: true, value: true }
			if (raw === 'false') return { ok: true, value: false }
			return { ok: false, error: `Expected a boolean, got "${raw}"` }
		},
		apply: (value: boolean) => RoboArgs.setOverride(key, value),
		reset: () => RoboArgs.clearOverride(key),
	}
}

function intTweakable(
	key: string, label: string, description: string, envVar: string,
	min: number, max: number): Tweakable {
	return {
		key, label, description, type: 'int', envVar, min, max,
		bootValue: () => RoboArgs.args[key],
		effectiveValue: () => (RoboArgs as any)[key],
		validate: (raw: any) => {
			const n = typeof raw === 'number' ? raw : parseInt(String(raw), 10)
			if (!Number.isInteger(n)) return { ok: false, error: `Expected an integer, got "${raw}"` }
			if (n < min) return { ok: false, error: `Value ${n} is below the minimum of ${min}` }
			if (n > max) return { ok: false, error: `Value ${n} is above the maximum of ${max}` }
			return { ok: true, value: n }
		},
		apply: (value: number) => RoboArgs.setOverride(key, value),
		reset: () => RoboArgs.clearOverride(key),
	}
}

// Comma or space separated tags. The admin tag is always honoured regardless of
// what is stored here, so this cannot lock administrators out.
const nonBotLogTagsTweakable: Tweakable = {
	key: 'nonBotLogTags',
	label: 'Server log access',
	description: 'Tags (comma separated) that may read log lines not tied to any bot: startup, configuration reload, the web server and sign-in, and other shared services. These can mention paths, bots and users a viewer would not otherwise see, so the default is admin only. "admin" is always allowed; add "fte" to open them to all employees.',
	type: 'string',
	envVar: 'ROBO_NON_BOT_LOG_TAGS',
	bootValue: () => RoboArgs.args.nonBotLogTags,
	effectiveValue: () => RoboArgs.nonBotLogTagsRaw,
	validate: (raw: any) => {
		const text = String(raw).trim()
		if (text.length > 200) return { ok: false, error: 'Too long (200 characters at most)' }
		if (!/^[A-Za-z0-9_.:-]*([\s,]+[A-Za-z0-9_.:-]+)*[\s,]*$/.test(text)) {
			return { ok: false, error: 'Expected tag names separated by commas or spaces' }
		}
		return { ok: true, value: text }
	},
	apply: (value: string) => RoboArgs.setOverride('nonBotLogTags', value),
	reset: () => RoboArgs.clearOverride('nonBotLogTags'),
}

// Log verbosity is a runtime-only lever: it has no boot arg, and its live
// mechanism is ContextualLogger rather than the RoboArgs override map. The
// registry's pluggable apply/reset let it render as an ordinary row.
const logVerbosityTweakable: Tweakable = {
	key: 'logVerbosity',
	label: 'Log verbosity',
	description: 'Live log level. Raise to verbose/debug to investigate an incident, then lower it again.',
	type: 'enum',
	envVar: 'ROBO_LOG_LEVEL',
	enumValues: Object.keys(NpmLogLevelValues),
	bootValue: () => ContextualLogger.initLogLevel,
	effectiveValue: () => ContextualLogger.getLogLevel(),
	validate: (raw: any) => isNpmLogLevel(String(raw))
		? { ok: true, value: String(raw) }
		: { ok: false, error: `"${raw}" is not a log level. Try one of: ${Object.keys(NpmLogLevelValues).join(', ')}` },
	apply: (value: NpmLogLevel) => { ContextualLogger.setLogLevel(value, tweakablesLogger) },
	reset: () => { ContextualLogger.setLogLevel(ContextualLogger.initLogLevel, tweakablesLogger) },
}

// MCP mode is an enum with a floor-only rule: validate refuses any value more
// permissive than the deployed one. That is why it is hand-built rather than
// produced by a generic enum helper — the ceiling is the point of the row.
const mcpModeTweakable: Tweakable = {
	key: 'mcpMode',
	label: 'MCP mode',
	description: 'How much of the MCP endpoint (POST /mcp) this instance serves. "readOnly" refuses node_op, edge_op and execute_backout while leaving the read tools working; use it when automated callers are being abusive rather than wrong. "off" makes /mcp return 404. This lever can only LOWER the deployed value: an instance deployed with a lower mode has opted out and cannot be switched up from here.',
	type: 'enum',
	envVar: 'ROBO_MCP_MODE',
	enumValues: [...MCP_MODES],
	bootValue: () => parseMCPMode(RoboArgs.args.mcpMode) ?? 'off',
	effectiveValue: () => RoboArgs.mcpMode,
	validate: (raw: any) => {
		const parsed = parseMCPMode(String(raw))
		if (!parsed) {
			return { ok: false, error: `"${raw}" is not an MCP mode. Try one of: ${MCP_MODES.join(', ')}` }
		}
		const ceiling = parseMCPMode(RoboArgs.args.mcpMode) ?? 'off'
		if (modeRank(parsed) > modeRank(ceiling)) {
			return { ok: false, error: `Cannot raise MCP mode above the deployed value "${ceiling}". Set ROBO_MCP_MODE in the deployment instead.` }
		}
		return { ok: true, value: parsed }
	},
	apply: (value: MCPMode) => RoboArgs.setOverride('mcpMode', value),
	reset: () => RoboArgs.clearOverride('mcpMode'),
}

export const TWEAKABLES: Tweakable[] = [
	mcpModeTweakable,
	boolTweakable(
		'stompBackoutRestoreGloballyDisabled',
		'Disable stomp backout-restore',
		'Kill switch for the auto-restore-on-backout logic. Turn ON to stop the new behavior immediately if it misbehaves.',
		'ROBO_STOMP_BACKOUT_RESTORE_GLOBALLY_DISABLED'),
	boolTweakable(
		'disableIntegrationCollisionSwallow',
		'Disable integration-collision swallow',
		'By default RoboMerge swallows "already integrated in pending changelist" collisions (reclaims the stranded changelist and retries, logging each to the collision audit below). Turn ON to revert to the old behavior: raise an Integration error block instead.',
		'ROBO_DISABLE_INTEGRATION_COLLISION_SWALLOW'),
	intTweakable(
		'maxStompFileCount',
		'Max stomp file count',
		'Upper bound on the number of files a single stomp may touch. Lower it to contain a runaway stomp.',
		'ROBO_MAX_STOMP_FILE_COUNT', 0, 1000000),
	intTweakable(
		'stompBackoutRestoreMaxFiles',
		'Backout-restore max files',
		'Upper bound on the original-CL file count backout-restore will analyze. A larger original (e.g. a stream populate) blocks for human review instead of crashing the node.',
		'ROBO_STOMP_BACKOUT_RESTORE_MAX_FILES', 0, 1000000),
	intTweakable(
		'stompVerifyBatchSize',
		'Stomp verify batch size',
		'Files probed per batch during stomp verification. Lower it to ease P4 load during a storm.',
		'ROBO_STOMP_VERIFY_BATCH_SIZE', 1, 1000000),
	intTweakable(
		'maxReconsiderFiles',
		'Max reconsider files',
		'Upper bound on files examined by a reconsider.',
		'ROBO_MAX_RECONSIDER_FILES', 0, 10000000),
	intTweakable(
		'slowMergeNoRetrySeconds',
		'Slow-merge no-retry threshold (s)',
		'Default cutoff: a merge that fails after at least this many seconds blocks with no retry timer, since each retry redoes the whole integrate and holds up every node in the bot. A human hits Retry instead. Overridable per bot/node/edge in the branchmap; 0 restores automatic retries.',
		'ROBO_SLOW_MERGE_NO_RETRY_SECONDS', 0, 86400),
	intTweakable(
		'exclusiveLockOpenedsToRun',
		'Exclusive-lock opened batch',
		'Batch size for exclusive-lock opened-file queries.',
		'ROBO_EXCLUSIVE_LOCK_OPENEDS_TO_RUN', 0, 1000000),
	nonBotLogTagsTweakable,
	logVerbosityTweakable,
]

const TWEAKABLES_BY_KEY = new Map(TWEAKABLES.map(t => [t.key, t]))

function viewOf(t: Tweakable): TweakableView {
	const bootValue = t.bootValue()
	const effectiveValue = t.effectiveValue()
	return {
		key: t.key, label: t.label, description: t.description, type: t.type,
		envVar: t.envVar, enumValues: t.enumValues, min: t.min, max: t.max,
		bootValue, effectiveValue,
		overridden: effectiveValue !== bootValue,
	}
}

// Current state of every tweakable, for rendering the admin page.
export function getTweakableView(): TweakableView[] {
	return TWEAKABLES.map(viewOf)
}

export type ApplyTweakableResult =
	| { ok: true, key: string, label: string, oldValue: any, newValue: any, overridden: boolean }
	| { ok: false, status: number, error: string }

// Validate and apply a single tweakable change. When the validated value equals
// the boot value, the override is dropped (reset) rather than stored, so the row
// reports no drift. Returns the old and new effective values for the caller to
// log / broadcast.
export function applyTweakable(key: string, rawValue: any): ApplyTweakableResult {
	const t = TWEAKABLES_BY_KEY.get(key)
	if (!t) {
		return { ok: false, status: 404, error: `Unknown tweakable "${key}"` }
	}

	const validation = t.validate(rawValue)
	if (!validation.ok) {
		return { ok: false, status: 400, error: validation.error }
	}

	const oldValue = t.effectiveValue()
	if (validation.value === t.bootValue()) {
		t.reset()
	}
	else {
		t.apply(validation.value)
	}
	const view = viewOf(t)

	return {
		ok: true, key: t.key, label: t.label,
		oldValue, newValue: view.effectiveValue, overridden: view.overridden,
	}
}
