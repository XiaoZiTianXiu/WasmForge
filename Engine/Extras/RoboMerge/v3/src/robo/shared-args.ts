// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Arg } from '../common/args'
import { MCPMode, parseBootMode } from './mcp-mode'

// Boot args read by both the watchdog/web process (roboserver.ts) and the bot
// process (robo.ts). Two literals for one flag drift: helpPageURL had already
// done so, with the web copy using the boolean match form, so -helpPageURL=x was
// silently dropped by the process that serves it.

export const BEHIND_LOAD_BALANCER_ARG: Arg<boolean> = {
	match: /^(-behindLoadBalancer)$/,
	parse: str => str === "false" ? false : true,
	env: 'ROBO_BEHIND_LOADBALANCER',
	dflt: false
}

export const DEV_MODE_ARG: Arg<boolean> = {
	match: /^(-devMode)$/,
	parse: str => str === "false" ? false : true,
	env: 'ROBO_DEV_MODE',
	dflt: false
}

export const HELP_PAGE_URL_ARG: Arg<string> = {
	match: /^-helpPageURL=(.+)$/,
	env: 'HELP_PAGE_URL',
	dflt: '/help'
}

export const IGNORE_UNKNOWN_TARGETS_ARG: Arg<boolean> = {
	match: /^(-ignoreUnknownTargets)$/,
	parse: str => str === "false" ? false : true,
	env: 'ROBO_IGNORE_UNKNOWN_TARGETS',
	dflt: false
}

export const PREVIEW_ONLY_ARG: Arg<boolean> = {
	match: /^(-previewOnly)$/,
	parse: str => str === "false" ? false : true,
	env: 'ROBO_PREVIEW_ONLY',
	dflt: false
}

export const MCP_MODE_ARG: Arg<MCPMode> = {
	match: /^-mcpMode=(.+)$/,
	parse: str => parseBootMode(str),
	env: 'ROBO_MCP_MODE',
	dflt: 'full'
}

export const SHARED_ARGS: {[param: string]: Arg<any>} = {
	behindLoadBalancer: BEHIND_LOAD_BALANCER_ARG,
	devMode: DEV_MODE_ARG,
	helpPageURL: HELP_PAGE_URL_ARG,
	ignoreUnknownTargets: IGNORE_UNKNOWN_TARGETS_ARG,
	mcpMode: MCP_MODE_ARG,
	previewOnly: PREVIEW_ONLY_ARG
}
