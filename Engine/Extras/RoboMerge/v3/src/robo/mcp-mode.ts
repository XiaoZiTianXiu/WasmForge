// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from '../common/logger'

const mcpModeLogger = new ContextualLogger('MCPMode')

export type MCPMode = 'full' | 'readOnly' | 'off'

export const MCP_MODES: MCPMode[] = ['off', 'readOnly', 'full']

export function modeRank(mode: MCPMode): number {
	return MCP_MODES.indexOf(mode)
}

export function parseMCPMode(raw: string | undefined | null): MCPMode | undefined {
	if (raw === undefined || raw === null) {
		return undefined
	}
	const normalized = String(raw).trim().toLowerCase()
	return MCP_MODES.find(m => m.toLowerCase() === normalized)
}

// The lower of the two. Used wherever a requested mode meets a deployed ceiling.
export function clampMode(requested: MCPMode, ceiling: MCPMode): MCPMode {
	return modeRank(requested) <= modeRank(ceiling) ? requested : ceiling
}

// Refusal text for a caller whose own access is read-only, on /mcp and the REST routes alike.
export const READ_ONLY_CALLER_MESSAGE = 'Your RoboMerge access is read-only'

export function writesAllowed(mode: MCPMode): boolean {
	return mode === 'full'
}

export interface ResolvedMode {
	mode: MCPMode
	lastLowered?: MCPMode
	warning?: string
}

export function resolveMode(
	ceiling: MCPMode, reported: string | undefined | null, lastLowered?: MCPMode): ResolvedMode {
	const retained = lastLowered && modeRank(lastLowered) < modeRank(ceiling) ? lastLowered : undefined
	const parsed = parseMCPMode(reported)
	if (!parsed) {
		const mode = retained || ceiling
		return {
			mode,
			lastLowered: retained,
			warning: `MCP mode: bot reported "${reported}"; using "${mode}"`
		}
	}
	const live = clampMode(parsed, ceiling)
	const mode = retained ? clampMode(live, retained) : live
	return {mode, lastLowered: modeRank(mode) < modeRank(ceiling) ? mode : undefined}
}

// What the web process should retain after an admin sets the mcpMode tweakable.
// Anything below the ceiling sticks across a bot respawn; asking for the ceiling
// itself is the reset, and stops the retention.
export function retainedMode(requested: string | undefined | null, ceiling: MCPMode): MCPMode | undefined {
	const parsed = parseMCPMode(requested)
	return parsed && modeRank(parsed) < modeRank(ceiling) ? parsed : undefined
}

export function parseBootMode(raw: string | undefined | null): MCPMode {
	if (raw === undefined || raw === null || String(raw).trim() === '') {
		return 'full'
	}
	const parsed = parseMCPMode(raw)
	if (!parsed) {
		mcpModeLogger.error(
			`ROBO_MCP_MODE / -mcpMode: "${raw}" is not one of ${MCP_MODES.join(', ')}. ` +
			`Refusing to serve MCP on this instance (mode: off) rather than guess. Fix the deployed value.`)
		return 'off'
	}
	return parsed
}

