// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { readProcessArgs } from '../common/args'
import { ContextualLogger } from '../common/logger'
import { HELP_PAGE_URL_ARG, MCP_MODE_ARG, SHARED_ARGS } from './shared-args'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

function withArgv(argv: string[], env: {[key: string]: string | undefined}, body: () => void) {
	const savedArgv = process.argv
	const savedEnv: {[key: string]: string | undefined} = {}
	for (const key of Object.keys(env)) {
		savedEnv[key] = process.env[key]
		if (env[key] === undefined) {
			delete process.env[key]
		}
		else {
			process.env[key] = env[key]
		}
	}
	try {
		process.argv = ['node', 'test'].concat(argv)
		body()
	}
	finally {
		process.argv = savedArgv
		for (const key of Object.keys(savedEnv)) {
			if (savedEnv[key] === undefined) {
				delete process.env[key]
			}
			else {
				process.env[key] = savedEnv[key]
			}
		}
	}
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('SharedArgs')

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

	const read = (table: {[key: string]: any}) => readProcessArgs(table, logger)!

	testName = 'every shared arg declares an env var and a default'
	for (const name of Object.keys(SHARED_ARGS)) {
		assert(!!SHARED_ARGS[name].env, `${name} declares an env var`)
		assert(SHARED_ARGS[name].dflt !== undefined, `${name} declares a default`)
	}

	// The defect this consolidation fixes: the web process declared helpPageURL
	// with the boolean match form, so -helpPageURL=x matched nothing and a bare
	// -helpPageURL yielded the literal flag text.
	testName = 'helpPageURL reads a value from the command line'
	withArgv(['-helpPageURL=https://wiki/robomerge'], {HELP_PAGE_URL: undefined}, () => {
		assert(read({helpPageURL: HELP_PAGE_URL_ARG}).helpPageURL === 'https://wiki/robomerge',
			'-helpPageURL=x must be read from argv')
	})
	withArgv([], {HELP_PAGE_URL: 'https://env/help'}, () => {
		assert(read({helpPageURL: HELP_PAGE_URL_ARG}).helpPageURL === 'https://env/help',
			'HELP_PAGE_URL must be read from the environment')
	})
	withArgv(['-helpPageURL=https://argv/help'], {HELP_PAGE_URL: 'https://env/help'}, () => {
		assert(read({helpPageURL: HELP_PAGE_URL_ARG}).helpPageURL === 'https://argv/help',
			'argv must win over the environment')
	})
	withArgv([], {HELP_PAGE_URL: undefined}, () => {
		assert(read({helpPageURL: HELP_PAGE_URL_ARG}).helpPageURL === '/help', 'unset falls back to the default')
	})

	testName = 'the shared boolean flags read their presence and their env var'
	withArgv(['-devMode'], {ROBO_DEV_MODE: undefined}, () => {
		assert(read(SHARED_ARGS).devMode === true, '-devMode turns it on')
	})
	withArgv([], {ROBO_DEV_MODE: 'false'}, () => {
		assert(read(SHARED_ARGS).devMode === false, 'ROBO_DEV_MODE=false turns it off')
	})
	withArgv([], {ROBO_DEV_MODE: undefined}, () => {
		assert(read(SHARED_ARGS).devMode === false, 'unset leaves it off')
	})
	withArgv(['-behindLoadBalancer'], {ROBO_BEHIND_LOADBALANCER: undefined}, () => {
		assert(read(SHARED_ARGS).behindLoadBalancer === true, '-behindLoadBalancer turns it on')
	})
	withArgv([], {ROBO_BEHIND_LOADBALANCER: 'false'}, () => {
		assert(read(SHARED_ARGS).behindLoadBalancer === false, 'ROBO_BEHIND_LOADBALANCER=false turns it off')
	})
	withArgv(['-previewOnly', '-ignoreUnknownTargets'], {}, () => {
		const args = read(SHARED_ARGS)
		assert(args.previewOnly === true && args.ignoreUnknownTargets === true,
			'several flags can be set together')
		assert(args.behindLoadBalancer === false, 'an unmentioned flag keeps its default')
	})

	testName = 'mcpMode reads a value and fails closed on one it cannot parse'
	withArgv(['-mcpMode=off'], {ROBO_MCP_MODE: undefined}, () => {
		assert(read({mcpMode: MCP_MODE_ARG}).mcpMode === 'off', '-mcpMode=off must be read from argv')
	})
	withArgv([], {ROBO_MCP_MODE: 'readOnly'}, () => {
		assert(read({mcpMode: MCP_MODE_ARG}).mcpMode === 'readOnly', 'ROBO_MCP_MODE is read from the environment')
	})
	withArgv([], {ROBO_MCP_MODE: 'nonsense'}, () => {
		assert(read({mcpMode: MCP_MODE_ARG}).mcpMode === 'off', 'a value we cannot parse fails closed')
	})
	withArgv([], {ROBO_MCP_MODE: undefined}, () => {
		assert(read({mcpMode: MCP_MODE_ARG}).mcpMode === 'full', 'unset serves the full surface')
	})

	if (fails === 0) {
		logger.info(`Shared args tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`Shared args tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
