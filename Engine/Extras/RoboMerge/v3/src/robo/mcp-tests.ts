// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from '../common/logger'
import { EDGE_OP_REQUIRES, MCP_TOOLS, NODE_OP_REQUIRES, findTool } from './mcp-tools'
import { RoboArgs } from './roboargs'
import { applyTweakable, getTweakableView } from './tweakables'
import { clampMode, MCP_MODES, modeRank, parseBootMode, parseMCPMode, resolveMode, retainedMode } from './mcp-mode'
import { OperationReturnType } from './ipc'
import { dispatchTool, MCPContext } from './mcp-dispatch'
import { handleJsonRpc, MCP_PROTOCOL_VERSION, mcpJsonResult, mcpOffResult, serveMcpRequest } from './mcp-jsonrpc'
import { WebServer } from '../common/webserver'
import { __cookieAuthForTest, __logAppForTest, __mcpRouteForTest, __p4TasksRouteForTest, __secureAppForTest } from './roboserver'
import { Session } from './session'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

function makeModeArgs(): {[key: string]: any} {
	return {
		vault: '/nonexistent-vault-for-tests',
		maxStompFileCount: 20000,
		stompVerifyBatchSize: 1000,
		maxReconsiderFiles: 50000,
		exclusiveLockOpenedsToRun: 100,
		slowMergeNoRetrySeconds: 600,
		stompBackoutRestoreGloballyDisabled: false,
		mcpMode: 'full'
	}
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('MCP')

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

	// ---- registry ----
	testName = 'registry contents'
	assert(MCP_TOOLS.length === 21, `expected 21 tools, got ${MCP_TOOLS.length}`)

	const expectedNames = [
		'get_branches', 'get_branch', 'trace_route', 'track_change', 'preview',
		'is_running', 'whoami', 'list_log_sources', 'get_logs', 'get_workspaces', 'verify_backout',
		'verify_stomp', 'verify_unlock',
		'node_op', 'edge_op', 'execute_backout',
		'execute_stomp', 'execute_unlock', 'create_shelf', 'submit_shelf', 'submit_shelf_as'
	]
	for (const name of expectedNames) {
		assert(!!findTool(name), `registry missing tool "${name}"`)
	}
	assert(!findTool('no_such_tool'), 'findTool must return undefined for an unknown name')

	testName = 'registry naming'
	for (const tool of MCP_TOOLS) {
		assert(!tool.name.startsWith('robomerge_'),
			`"${tool.name}" must be unprefixed — hodor applies spec.toolPrefix`)
		assert(tool.description.length > 0, `"${tool.name}" has an empty description`)
		assert(tool.inputSchema.type === 'object', `"${tool.name}" inputSchema must be an object schema`)
		assert(!('who' in tool.inputSchema.properties),
			`"${tool.name}" must not expose "who" — the server overwrites it from the token`)
	}

	testName = 'registry annotations'
	const writeTools = [
		'node_op', 'edge_op', 'execute_backout', 'execute_stomp', 'execute_unlock', 'create_shelf', 'submit_shelf', 'submit_shelf_as'
	]
	for (const tool of MCP_TOOLS) {
		const expectWrite = writeTools.includes(tool.name)
		assert(tool.annotations.readOnlyHint === !expectWrite,
			`"${tool.name}" readOnlyHint should be ${!expectWrite}`)
	}
	// Clients gate their confirmation prompts on destructiveHint, so every write tool
	// has to declare it rather than leaving it to the default.
	const destructive = ['edge_op', 'execute_backout', 'execute_stomp', 'execute_unlock']
	for (const name of writeTools) {
		assert(findTool(name)!.annotations.destructiveHint === destructive.includes(name),
			`"${name}" destructiveHint should be ${destructive.includes(name)}`)
	}
	for (const tool of MCP_TOOLS) {
		assert(tool.annotations.readOnlyHint || tool.annotations.destructiveHint !== undefined,
			`"${tool.name}" is a write tool and must state destructiveHint either way`)
	}

	// The published enum and the table dispatch enforces are the same facts in two
	// places. They are derived from one object so they cannot drift, and these
	// assertions hold that arrangement in place.
	testName = 'every operation an enum offers states what it requires'
	for (const [tool, table] of [['node_op', NODE_OP_REQUIRES], ['edge_op', EDGE_OP_REQUIRES]] as
		[string, {[op: string]: string[]}][]) {
		const schema = findTool(tool)!.inputSchema
		const offered: string[] = schema.properties.operation.enum
		const declares = (name: string) => Object.prototype.hasOwnProperty.call(schema.properties, name)
		assert(offered.length > 0, `"${tool}" offers no operations`)
		assert(offered.join(',') === Object.keys(table).join(','),
			`"${tool}" offers [${offered}] but the requirement table holds [${Object.keys(table)}]`)
		for (const [op, needed] of Object.entries(table)) {
			for (const name of needed) {
				assert(declares(name),
					`"${tool}" requires "${name}" for ${op} but never declares it`)
				assert(!(schema.required ?? []).includes(name),
					`"${tool}" declares "${name}" unconditionally required, so the per-operation table is dead`)
			}
			assert(!needed.includes('who') && !needed.includes('tags'),
				`"${tool}" must not require caller identity as an argument for ${op}`)
		}
	}

	testName = 'registry required arguments'
	const required = (name: string) => findTool(name)!.inputSchema.required ?? []
	assert(required('get_branches').length === 0, 'get_branches takes no required arguments')
	assert(required('get_branch').join(',') === 'bot,branch', 'get_branch requires bot and branch')
	assert(required('trace_route').join(',') === 'cl,from,to', 'trace_route requires cl, from and to')
	assert(required('get_workspaces').join(',') === 'serverId', 'get_workspaces requires serverId')
	assert(required('node_op').join(',') === 'bot,node,operation', 'node_op requires bot, node and operation')
	assert(required('edge_op').join(',') === 'bot,node,edge,operation', 'edge_op requires bot, node, edge and operation')
	assert(required('submit_shelf').join(',') === 'bot,node,edge,cl,shelfCl', 'submit_shelf requires bot, node, edge, cl and shelfCl')
	assert(required('submit_shelf_as').join(',') === 'shelfCl,user', 'submit_shelf_as requires shelfCl and user')

	// ---- mode ----
	testName = 'mode parsing and ordering'
	assert(MCP_MODES.join(',') === 'off,readOnly,full', 'modes are ordered least to most permissive')
	assert(modeRank('off') < modeRank('readOnly') && modeRank('readOnly') < modeRank('full'),
		'rank must order off < readOnly < full')
	assert(parseMCPMode('full') === 'full', 'parses the canonical value')
	assert(parseMCPMode('READONLY') === 'readOnly', 'parsing is case-insensitive')
	assert(parseMCPMode('  off ') === 'off', 'parsing trims')
	assert(parseMCPMode('nonsense') === undefined, 'an unrecognized value does not parse')
	assert(parseMCPMode(undefined) === undefined, 'an absent value does not parse')

	testName = 'clampMode never exceeds the ceiling'
	assert(clampMode('full', 'readOnly') === 'readOnly', 'full clamped by readOnly is readOnly')
	assert(clampMode('full', 'off') === 'off', 'full clamped by off is off')
	assert(clampMode('off', 'full') === 'off', 'a lower request is honoured')
	assert(clampMode('readOnly', 'readOnly') === 'readOnly', 'equal is honoured')

	testName = 'mcpMode tweakable lowers but never raises'
	RoboArgs.Init({...makeModeArgs(), mcpMode: 'full'})
	assert(RoboArgs.mcpMode === 'full', 'boot value should pass through')

	let modeResult = applyTweakable('mcpMode', 'readOnly')
	assert(modeResult.ok, 'lowering full -> readOnly must be allowed')
	assert(RoboArgs.mcpMode === 'readOnly', 'override should take effect')

	modeResult = applyTweakable('mcpMode', 'off')
	assert(modeResult.ok, 'lowering readOnly -> off must be allowed')
	assert(RoboArgs.mcpMode === 'off', 'override should take effect')

	modeResult = applyTweakable('mcpMode', 'readOnly')
	assert(modeResult.ok, 'off -> readOnly must be allowed; the ceiling is the deployed value, not the current one')
	assert(RoboArgs.mcpMode === 'readOnly', 'coming back up below the ceiling takes effect')

	modeResult = applyTweakable('mcpMode', 'full')
	assert(modeResult.ok, 'returning to the boot value must be allowed')
	assert(RoboArgs.mcpMode === 'full', 'reset returns to the deployed value')
	assert(!getTweakableView().find(t => t.key === 'mcpMode')!.overridden,
		'setting the boot value drops the override rather than storing it')

	testName = 'a deployed "off" cannot be raised at runtime'
	RoboArgs.Init({...makeModeArgs(), mcpMode: 'off'})
	assert(RoboArgs.mcpMode === 'off', 'boot value off')
	modeResult = applyTweakable('mcpMode', 'full')
	assert(!modeResult.ok, 'raising above the deployed ceiling must be refused')
	assert(RoboArgs.mcpMode === 'off', 'a refused change must not take effect')
	modeResult = applyTweakable('mcpMode', 'readOnly')
	assert(!modeResult.ok, 'readOnly is also above a deployed off')
	assert(RoboArgs.mcpMode === 'off', 'still off')

	testName = 'mcpMode is rejected when the value is not a mode'
	RoboArgs.Init({...makeModeArgs(), mcpMode: 'full'})
	modeResult = applyTweakable('mcpMode', 'sideways')
	assert(!modeResult.ok, 'a non-mode value must be rejected')

	testName = 'mcpMode appears on the admin page'
	const modeRow = getTweakableView().find(t => t.key === 'mcpMode')
	assert(!!modeRow, 'mcpMode must be in the tweakables registry')
	assert(modeRow!.envVar === 'ROBO_MCP_MODE', `envVar is ${modeRow!.envVar}`)
	assert(modeRow!.type === 'enum', 'mcpMode is an enum row')
	assert((modeRow!.enumValues ?? []).join(',') === 'off,readOnly,full', 'row offers every mode')

	const statusPayload = () => ({
		statusCode: 200,
		message: 'OK',
		data: {
			startTime: 0,
			version: 'test',
			botStates: [['PUBLIC', {}], ['RESTRICTED', {}], ['HIDDEN', {}]],
			allBranches: [
				{bot: 'PUBLIC', name: 'Main', def: {visibility: 'all'},
					edges: {'DEV-A': {is_blocked: true}, 'DEV-B': {is_blocked: false}},
					conflicts: [{cl: 1, target: 'DEV-A'}, {cl: 2, target: 'DEV-B'}]} as any,
				{bot: 'RESTRICTED', name: 'Main', def: {visibility: ['fte']}},
				{bot: 'HIDDEN', name: 'Main', def: {visibility: 'none'}}
			]
		}
	})

	let lastCall: any = null
	const ctxFor = (tags: string[], p4Users: string[] = []): MCPContext => ({
		user: 'test.user',
		displayName: 'Test User',
		tags: new Set(tags),
		p4Users,
		knownKeys: ['fte', 'admin'],
		sendMessage: async (msg: string, args?: any[]) => {
			lastCall = {msg, args: args ?? []}
			if (msg === 'getBranches') {
				return statusPayload()
			}
			if (msg === 'getBranch') {
				const payload = statusPayload()
				payload.data.allBranches = payload.data.allBranches.filter(b => b.bot === (args ?? [])[0])
				return payload
			}
			return {statusCode: 200, message: 'OK', data: {ok: true}}
		}
	})
	const ctx = () => ctxFor(['fte'])
	const dispatch = async (name: string, args: {[k: string]: any}, c: MCPContext): Promise<OperationReturnType> =>
		(await dispatchTool(name, args, c))!

	testName = 'dispatch maps tools to IPC operations'
	await dispatch('get_branches', {}, ctx())
	assert(lastCall!.msg === 'getBranches', `get_branches -> ${lastCall!.msg}`)
	assert(lastCall!.args[0].who === 'test.user', 'query must carry the server-derived who')
	assert(lastCall!.args[0].tags === 'fte', 'query must carry the server-derived tags')

	// IPC.tagsFromQuery splits on commas, so a caller with several tags has to survive
	// the round trip: a separator it does not split on collapses to one bogus tag and
	// silently costs the user every branch they were entitled to.
	await dispatch('get_branches', {}, ctxFor(['fte', 'admin']))
	assert(lastCall!.args[0].tags === 'fte,admin',
		`several tags are comma-separated, saw "${lastCall!.args[0].tags}"`)

	await dispatch('get_branch', {bot: 'UE5', branch: 'Main'}, ctx())
	assert(lastCall!.msg === 'getBranch', `get_branch -> ${lastCall!.msg}`)
	assert(lastCall!.args[0] === 'UE5' && lastCall!.args[1] === 'Main', 'getBranch args are (bot, branch)')
	assert(lastCall!.args[2] && lastCall!.args[2].tags === 'fte',
		'getBranch must carry the caller identity, or ipc refuses it')

	testName = 'get_branches applies per-user branch visibility'
	const tagless = await dispatch('get_branches', {}, ctxFor([]))
	const taglessNames: string[] = (tagless.data.branches ?? []).map((b: any) => b.bot)
	assert(tagless.statusCode === 200, `tagless get_branches status ${tagless.statusCode}`)
	assert(taglessNames.join(',') === 'PUBLIC',
		`a caller with no tags must see only visibility:'all' branches, saw [${taglessNames}]`)
	assert(tagless.data.insufficientPrivelege !== true || taglessNames.length === 0,
		'insufficientPrivelege must not be set while branches are returned')

	const fteResult = await dispatch('get_branches', {}, ctxFor(['fte']))
	const fteNames: string[] = (fteResult.data.branches ?? []).map((b: any) => b.bot)
	assert(fteNames.join(',') === 'PUBLIC,RESTRICTED',
		`an fte caller sees 'all' and ['fte'] but never 'none', saw [${fteNames}]`)

	testName = 'get_branch refuses a branch the caller may not see'
	const hidden = await dispatch('get_branch', {bot: 'HIDDEN', branch: 'Main'}, ctxFor([]))
	assert(hidden.statusCode === 400, `hidden branch status ${hidden.statusCode}`)
	assert(!hidden.data, 'a refused get_branch must carry no branch data')
	const restrictedToTagless = await dispatch('get_branch', {bot: 'RESTRICTED', branch: 'Main'}, ctxFor([]))
	assert(restrictedToTagless.statusCode === 400, 'a restricted branch is refused to a tagless caller')

	const refusalFor = (bot: string, branch: string) => `No branch found for bot "${bot}" and branch "${branch}"`
	const absent = await dispatch('get_branch', {bot: 'NOSUCHBOT', branch: 'Main'}, ctxFor(['fte']))
	assert(absent.statusCode === 400, 'a branch that does not exist is a 400')
	assert(absent.message === refusalFor('NOSUCHBOT', 'Main')
		&& hidden.message === refusalFor('HIDDEN', 'Main')
		&& restrictedToTagless.message === refusalFor('RESTRICTED', 'Main'),
		'refusal must not distinguish "not permitted" from "does not exist"')
	const visible = await dispatch('get_branch', {bot: 'PUBLIC', branch: 'Main'}, ctxFor([]))
	assert(visible.statusCode === 200 && visible.data.branch.bot === 'PUBLIC',
		'a visible branch is still returned')

	testName = 'get_branch with an edge returns only that edge and its conflicts'
	const oneEdge = await dispatch('get_branch', {bot: 'PUBLIC', branch: 'Main', edge: 'Dev-A'}, ctxFor([]))
	assert(oneEdge.statusCode === 200, `one-edge status ${oneEdge.statusCode}`)
	assert(Object.keys(oneEdge.data.branch.edges).join(',') === 'DEV-A', 'only the asked edge is returned')
	assert(oneEdge.data.branch.conflicts.map((c: any) => c.cl).join(',') === '1', 'only conflicts targeting the edge are returned')
	assert(!('def' in oneEdge.data.branch), 'the branch definition is left out')
	assert(oneEdge.data.branch.bot === 'PUBLIC' && oneEdge.data.branch.name === 'Main', 'the branch identity stays')
	const noEdge = await dispatch('get_branch', {bot: 'PUBLIC', branch: 'Main', edge: 'Nowhere'}, ctxFor([]))
	assert(noEdge.statusCode === 400 && !noEdge.data, 'an edge the branch does not have is a 400')
	const allEdges = await dispatch('get_branch', {bot: 'PUBLIC', branch: 'Main'}, ctxFor([]))
	assert(Object.keys(allEdges.data.branch.edges).length === 2 && 'def' in allEdges.data.branch, 'without edge the whole branch is returned')

	testName = 'unfilterable branch status fails closed'
	const brokenCtx: MCPContext = {
		...ctxFor(['fte']),
		sendMessage: async () => ({statusCode: 200, message: 'OK', data: {unexpected: true}})
	}
	const broken = await dispatch('get_branches', {}, brokenCtx)
	assert(broken.statusCode !== 200,
		'a status the filter cannot parse must not be returned unfiltered')

	testName = 'dispatch maps tools to IPC operations'
	await dispatch('is_running', {bot: 'UE5'}, ctx())
	assert(lastCall!.msg === 'getIsRunning', `is_running -> ${lastCall!.msg}`)
	assert(lastCall!.args[0] === 'UE5', 'getIsRunning first arg is the bot')
	assert(lastCall!.args[1] && lastCall!.args[1].tags === 'fte',
		'getIsRunning must carry identity, or it answers for bots the caller cannot see')

	await dispatch('preview', {cl: 123}, ctx())
	assert(lastCall!.msg === 'preview', `preview -> ${lastCall!.msg}`)
	assert(lastCall!.args[0] === '123' && lastCall!.args[1] === '', 'preview args are (clString, bot)')

	await dispatch('trace_route', {cl: 5, from: 'A', to: 'B'}, ctx())
	assert(lastCall!.msg === 'traceRoute', `trace_route -> ${lastCall!.msg}`)
	assert(lastCall!.args[0].from === 'A' && lastCall!.args[0].to === 'B', 'traceRoute query carries from/to')
	assert(lastCall!.args[1].fte === true, 'traceRoute receives the tags object')

	await dispatch('track_change', {cl: 7}, ctx())
	assert(lastCall!.msg === 'trackChange', `track_change -> ${lastCall!.msg}`)
	assert(lastCall!.args[0].cl === '7', 'trackChange query carries the cl')
	assert(lastCall!.args[1] && lastCall!.args[1].fte === true, 'trackChange receives the tags object')

	await dispatch('verify_backout', {cl: 9, serverId: 'p4-main'}, ctx())
	assert(lastCall!.args[0].serverId === 'p4-main',
		'verifyBackout must get the same serverId as executeBackout, or verify checks a different server')

	await dispatch('verify_backout', {cl: 9}, ctx())
	assert(lastCall!.msg === 'verifyBackout', `verify_backout -> ${lastCall!.msg}`)
	assert(!('serverId' in lastCall!.args[0]),
		'an omitted optional argument stays out of the query — sending "undefined" is a 400 downstream')
	assert(lastCall!.args[0].cl === '9', 'verifyBackout query carries the cl')

	testName = 'log tools carry caller identity and only the arguments they declare'
	await dispatch('list_log_sources', {}, ctxFor(['fte', 'admin']))
	assert(lastCall!.msg === 'getLogSources', `list_log_sources -> ${lastCall!.msg}`)
	assert(lastCall!.args[0].who === 'test.user' && lastCall!.args[0].tags === 'fte,admin',
		'getLogSources must carry the server-derived identity, or ipc refuses it')

	await dispatch('get_logs', {bot: 'UE5', node: 'Main', edge: 'Dev', minLevel: 'warn', since: 12, epoch: 3, limit: 50}, ctx())
	assert(lastCall!.msg === 'getLogs', `get_logs -> ${lastCall!.msg}`)
	const logQuery = lastCall!.args[0]
	assert(logQuery.bot === 'UE5' && logQuery.node === 'Main' && logQuery.edge === 'Dev', 'bot, node and edge are forwarded')
	assert(logQuery.minLevel === 'warn' && logQuery.since === '12' && logQuery.epoch === '3' && logQuery.limit === '50',
		'level and paging arguments are forwarded')
	assert(logQuery.tags === 'fte' && logQuery.who === 'test.user', 'getLogs must carry the caller identity')

	await dispatch('get_logs', {bot: 'UE5'}, ctx())
	assert(lastCall!.args[0].limit === '200', 'an omitted limit gets a modest default')
	await dispatch('get_logs', {server: true}, ctx())
	assert(lastCall!.args[0].server === 'true' && !('bot' in lastCall!.args[0]), 'the server log is asked for with server=true')

	lastCall = null
	const tooMany = await dispatch('get_logs', {bot: 'UE5', limit: 100000}, ctx())
	assert(tooMany.statusCode === 400 && lastCall === null, 'a limit above the maximum is refused before reaching IPC')
	const spoof = await dispatch('get_logs', {bot: 'UE5', tags: 'admin'}, ctx())
	assert(spoof.statusCode === 400 && lastCall === null, 'a caller cannot pass its own tags')

	await dispatch('get_logs', {bot: 'UE5'}, ctxFor(['fte'], ['conUser', 'other']))
	assert(lastCall!.args[0].p4Users === 'conUser,other', 'get_logs carries the default accounts of the caller groups')
	await dispatch('list_log_sources', {}, ctxFor(['fte'], ['conUser']))
	assert(lastCall!.args[0].p4Users === 'conUser', 'list_log_sources carries them too')
	await dispatch('get_logs', {bot: 'UE5'}, ctx())
	assert(lastCall!.args[0].p4Users === '', 'a caller in no group with an account carries none')
	lastCall = null
	const spoofAccounts = await dispatch('get_logs', {bot: 'UE5', p4Users: 'admin'}, ctx())
	assert(spoofAccounts.statusCode === 400 && lastCall === null, 'a caller cannot pass its own default accounts')
	const badLevel = await dispatch('get_logs', {bot: 'UE5', minLevel: 'loud'}, ctx())
	assert(badLevel.statusCode === 400 && lastCall === null, 'an unknown level is refused before reaching IPC')

	testName = 'dispatch maps tools to IPC operations'
	await dispatch('get_workspaces', {serverId: 'p4-main'}, ctx())
	assert(lastCall!.msg === 'getWorkspaces', `get_workspaces -> ${lastCall!.msg}`)
	assert(lastCall!.args[0] === 'test.user', 'getWorkspaces user comes from the session, not the arguments')
	assert(lastCall!.args[1] === 'p4-main', 'getWorkspaces second arg is the server id')

	// ipc.handle reads these back by index with no shared type, so every position has
	// to be named here or a transposition survives. bot and node are both plain
	// strings, which is exactly the pair a reader cannot check by eye.
	await dispatch('node_op', {bot: 'UE5', node: 'Main', operation: 'pause', msg: 'why'}, ctx())
	assert(lastCall!.msg === 'doNodeOp', `node_op -> ${lastCall!.msg}`)
	assert(lastCall!.args[0] === 'UE5', 'doNodeOp first arg is the bot')
	assert(lastCall!.args[1] === 'Main', 'doNodeOp second arg is the node')
	assert(lastCall!.args[2] === 'pause', 'doNodeOp third arg is the operation')
	assert(lastCall!.args[3].msg === 'why', 'doNodeOp query carries msg')
	assert(lastCall!.args[3].who === 'test.user', 'doNodeOp query carries the server-derived who')

	await dispatch('edge_op', {bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'retry'}, ctx())
	assert(lastCall!.msg === 'doEdgeOp', `edge_op -> ${lastCall!.msg}`)
	assert(lastCall!.args[0] === 'UE5' && lastCall!.args[1] === 'Main'
		&& lastCall!.args[2] === 'Dev' && lastCall!.args[3] === 'retry',
		'doEdgeOp args are (bot, node, edge, operation, query)')
	assert(lastCall!.args[4] && lastCall!.args[4].who === 'test.user',
		'doEdgeOp fifth arg is the query — ipc.handle reads args[4], not args[3]')

	// The conflict-resolution pairs are separate tools but the same doNodeOp underneath,
	// so each one's operation name is the only thing distinguishing a verify from the
	// write it precedes.
	for (const [tool, operation] of [
		['verify_stomp', 'verifystomp'], ['verify_unlock', 'verifyunlock'],
		['execute_stomp', 'stompchanges'], ['execute_unlock', 'unlockchanges']
	]) {
		await dispatch(tool, {bot: 'UE5', node: 'Main', cl: 5, target: 'Dev'}, ctx())
		assert(lastCall!.msg === 'doNodeOp', `${tool} -> ${lastCall!.msg}`)
		assert(lastCall!.args[0] === 'UE5' && lastCall!.args[1] === 'Main',
			`${tool} args are (bot, node, operation, query)`)
		assert(lastCall!.args[2] === operation, `${tool} -> ${operation}, saw ${lastCall!.args[2]}`)
		assert(lastCall!.args[3].cl === '5' && lastCall!.args[3].target === 'Dev',
			`${tool} query carries cl and target`)
		assert(lastCall!.args[3].who === 'test.user', `${tool} query carries the server-derived who`)
	}

	await dispatch('create_shelf',
		{bot: 'UE5', node: 'Main', cl: 7, target: 'Dev', workspace: 'ws1', skipAfterShelf: true}, ctx())
	assert(lastCall!.args[2] === 'create_shelf', `create_shelf -> ${lastCall!.args[2]}`)
	assert(lastCall!.args[3].workspace === 'ws1', 'create_shelf query carries the workspace')
	// doOperation reads query.skipAfterShelf === 'true', so the boolean has to arrive
	// as that exact string rather than as a boolean or a truthy object.
	assert(lastCall!.args[3].skipAfterShelf === 'true',
		`skipAfterShelf must reach IPC as the string "true", saw ${JSON.stringify(lastCall!.args[3].skipAfterShelf)}`)

	await dispatch('create_shelf', {bot: 'UE5', node: 'Main', cl: 7, target: 'Dev', workspace: 'ws1'}, ctx())
	assert(!('skipAfterShelf' in lastCall!.args[3]),
		'an omitted skipAfterShelf stays out of the query, which doOperation reads as false')

	// The tool names the target "edge", but doOperation reads it from query.target
	await dispatch('submit_shelf', {bot: 'UE5', node: 'Main', edge: 'Dev', cl: 7, shelfCl: 9}, ctx())
	assert(lastCall!.msg === 'doNodeOp', `submit_shelf -> ${lastCall!.msg}`)
	assert(lastCall!.args[0] === 'UE5' && lastCall!.args[1] === 'Main' && lastCall!.args[2] === 'submit_shelf',
		'submit_shelf args are (bot, node, operation, query)')
	const shelfQuery = lastCall!.args[3]
	assert(shelfQuery.target === 'Dev' && !('edge' in shelfQuery), 'submit_shelf sends the edge as target')
	assert(shelfQuery.cl === '7' && shelfQuery.shelfCl === '9', 'submit_shelf query carries cl and shelfCl')
	assert(shelfQuery.who === 'test.user' && shelfQuery.tags === 'fte', 'submit_shelf query carries the server-derived identity')
	assert(!('resolvedBy' in shelfQuery), 'an omitted resolvedBy stays out of the query')
	await dispatch('submit_shelf', {bot: 'UE5', node: 'Main', edge: 'Dev', cl: 7, shelfCl: 9, resolvedBy: 'ART'}, ctx())
	assert(lastCall!.args[3].resolvedBy === 'ART', 'submit_shelf forwards resolvedBy')

	lastCall = null
	const noShelf = await dispatch('submit_shelf', {bot: 'UE5', node: 'Main', edge: 'Dev', cl: 7}, ctx())
	assert(noShelf.statusCode === 400 && lastCall === null, 'submit_shelf without shelfCl is refused before reaching IPC')
	const spoofEmail = await dispatch('submit_shelf', {bot: 'UE5', node: 'Main', edge: 'Dev', cl: 7, shelfCl: 9, whoEmail: 'a@b'}, ctx())
	assert(spoofEmail.statusCode === 400 && lastCall === null, 'a caller cannot pass the email its identity is mapped from')

	await dispatch('submit_shelf_as', {shelfCl: 9, user: 'some.user', serverId: 'p4-main'}, ctx())
	assert(lastCall!.msg === 'submitShelfAs', `submit_shelf_as -> ${lastCall!.msg}, not a node op`)
	const asUserQuery = lastCall!.args[0]
	assert(asUserQuery.shelfCl === '9' && asUserQuery.user === 'some.user' && asUserQuery.serverId === 'p4-main',
		'submit_shelf_as query carries shelfCl, user and serverId')
	assert(asUserQuery.who === 'test.user' && asUserQuery.tags === 'fte', 'submit_shelf_as query carries the server-derived identity')
	lastCall = null
	const noUser = await dispatch('submit_shelf_as', {shelfCl: 9}, ctx())
	assert(noUser.statusCode === 400 && lastCall === null, 'submit_shelf_as without user is refused before reaching IPC')

	await dispatch('execute_backout', {cl: 42, serverId: 'p4-main'}, ctx())
	assert(lastCall!.msg === 'executeBackout', `execute_backout -> ${lastCall!.msg}`)
	assert(lastCall!.args[0].cl === '42', 'backout query carries the cl as a string')
	assert(lastCall!.args[0].serverId === 'p4-main', 'backout query carries the serverId')

	testName = 'whoami is answered from the session'
	lastCall = null
	const who = await dispatch('whoami', {}, ctx())
	assert(lastCall === null, 'whoami must not make an IPC call')
	assert(who.data.user === 'test.user', 'whoami returns the session user')
	assert(who.data.tags.join(',') === 'fte', 'whoami returns the resolved tags')
	assert(Session.getBotGroupKeys(new Set(['fte'])) === undefined, 'group keys must be hidden from a non-admin')
	assert(Array.isArray(Session.getBotGroupKeys(new Set(['admin']))), 'group keys are shown to an admin')

	testName = 'dispatch rejects bad arguments before calling IPC'
	lastCall = null
	const missing = await dispatch('get_branch', {bot: 'UE5'}, ctx())
	assert(missing.statusCode === 400, 'a missing required argument is a 400')
	assert(lastCall === null, 'a rejected call must not reach IPC')

	testName = 'a boolean argument is type-checked like any other'
	lastCall = null
	const stringBool = await dispatch('create_shelf',
		{bot: 'UE5', node: 'Main', cl: 1, target: 'Dev', workspace: 'ws1', skipAfterShelf: 'true'}, ctx())
	assert(stringBool.statusCode === 400,
		`a string in a boolean argument is a 400, saw ${stringBool.statusCode}`)
	assert(lastCall === null, 'and it must not reach IPC — doOperation would read it as a skip')

	const realBool = await dispatch('create_shelf',
		{bot: 'UE5', node: 'Main', cl: 1, target: 'Dev', workspace: 'ws1', skipAfterShelf: false}, ctx())
	assert(realBool.statusCode === 200, `a real boolean is accepted, saw ${realBool.statusCode}`)

	testName = 'the argument validator refuses what the schema does not declare'
	lastCall = null
	const injectedWho = await dispatch('get_branches', {who: 'someone.else'}, ctx())
	assert(injectedWho.statusCode === 400, 'a caller-supplied who is a 400')
	assert(lastCall === null, 'an injected who must not reach IPC')

	lastCall = null
	const injectedTags = await dispatch('get_branches', {tags: 'admin'}, ctx())
	assert(injectedTags.statusCode === 400, 'caller-supplied tags are a 400')

	lastCall = null
	const injectedEmail = await dispatch('execute_backout', {cl: 5, whoEmail: 'a@b.c'}, ctx())
	assert(injectedEmail.statusCode === 400, 'a caller-supplied whoEmail is a 400')
	assert(lastCall === null, 'an injected whoEmail must not reach IPC')

	lastCall = null
	const bogus = await dispatch('get_branch', {bot: 'UE5', branch: 'Main', extra: 1}, ctx())
	assert(bogus.statusCode === 400, 'an undeclared argument is a 400')

	testName = 'prototype-chain argument names are not declared arguments'
	for (const key of ['constructor', 'toString', 'valueOf', 'hasOwnProperty']) {
		lastCall = null
		const proto = await dispatch('get_branches', {[key]: 'x'}, ctx())
		assert(proto.statusCode === 400, `"${key}" must be rejected as unknown`)
		assert(lastCall === null, `"${key}" must not reach IPC`)
	}
	lastCall = null
	const protoOp = await dispatch('node_op', {bot: 'UE5', node: 'Main', operation: 'constructor'}, ctx())
	assert(protoOp.statusCode === 400,
		'an operation outside the enum is refused before the requirements table is consulted')

	testName = 'changelist arguments are bounded'
	for (const bad of [0, -1, 1e21, 2147483648]) {
		lastCall = null
		const outOfRange = await dispatch('edge_op',
			{bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'set_last_cl', cl: bad, reason: 'r'}, ctx())
		assert(outOfRange.statusCode === 400, `cl ${bad} must be rejected`)
		assert(lastCall === null, `cl ${bad} must not reach IPC`)
	}
	lastCall = null
	const goodCl = await dispatch('edge_op',
		{bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'set_last_cl', cl: 12345678, reason: 'r'}, ctx())
	assert(goodCl.statusCode === 200, 'an in-range cl is accepted')
	assert(lastCall!.args[4].cl === '12345678', 'an in-range cl reaches IPC as a plain decimal string')

	testName = 'declared types are enforced'
	lastCall = null
	const stringCl = await dispatch('track_change', {cl: '12345'}, ctx())
	assert(stringCl.statusCode === 400, 'a stringified integer is refused')
	lastCall = null
	const numericBot = await dispatch('is_running', {bot: 5}, ctx())
	assert(numericBot.statusCode === 400, 'a numeric string argument is refused')

	lastCall = null
	const badOp = await dispatch('node_op', {bot: 'UE5', node: 'Main', operation: 'destroy'}, ctx())
	assert(badOp.statusCode === 400, 'an operation outside the enum is a 400')
	assert(lastCall === null, 'a rejected operation must not reach IPC')

	lastCall = null
	const noMsg = await dispatch('node_op', {bot: 'UE5', node: 'Main', operation: 'pause'}, ctx())
	assert(noMsg.statusCode === 400, 'pause without msg is a 400')

	lastCall = null
	const noReason = await dispatch('edge_op',
		{bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'set_last_cl', cl: 7}, ctx())
	assert(noReason.statusCode === 400, 'set_last_cl without reason is a 400')

	lastCall = null
	const unknown = await dispatch('no_such_tool', {}, ctx())
	assert(unknown.statusCode === 400, 'an unknown tool is a 400')

	// ---- JSON-RPC envelope ----
	testName = 'initialize'
	const init = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 1, method: 'initialize',
			params: {protocolVersion: '2024-11-05'}}), ctx(), 'full')
	assert(init.statusCode === 200, `initialize status ${init.statusCode}`)
	const initBody = JSON.parse(init.body)
	assert(initBody.result.protocolVersion === MCP_PROTOCOL_VERSION,
		'initialize answers with the server version regardless of what the client asked for')
	assert(!!initBody.result.capabilities.tools, 'initialize advertises the tools capability')
	assert(initBody.result.serverInfo.name === 'robomerge', 'initialize names the server')
	assert(initBody.id === 1, 'response id must match the request id')

	testName = 'tools/list'
	const list = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 2, method: 'tools/list', params: {}}), ctx(), 'full')
	const listBody = JSON.parse(list.body)
	assert(listBody.result.tools.length === 21,`tools/list returned ${listBody.result.tools.length} tools`)
	assert(listBody.result.tools.every((t: any) => t.name && t.description && t.inputSchema),
		'every listed tool carries name, description and inputSchema')

	testName = 'tools/call success'
	const call = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 3, method: 'tools/call',
			params: {name: 'get_branches', arguments: {}}}), ctx(), 'full')
	const callBody = JSON.parse(call.body)
	assert(callBody.result.isError !== true, 'a successful call is not an error result')
	assert(callBody.result.content[0].type === 'text', 'result content is text')

	testName = 'tools/call failure is an isError result, not a protocol error'
	const failed = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 4, method: 'tools/call',
			params: {name: 'get_branch', arguments: {bot: 'UE5'}}}), ctx(), 'full')
	const failedBody = JSON.parse(failed.body)
	assert(failed.statusCode === 200, 'a tool failure is still HTTP 200')
	assert(failedBody.result.isError === true, 'a tool failure sets isError')
	assert(failedBody.error === undefined, 'a tool failure is not a JSON-RPC error')

	testName = 'protocol errors'
	const parseErr = await handleJsonRpc('{not json', ctx(), 'full')
	assert(JSON.parse(parseErr.body).error.code === -32700, 'malformed JSON is -32700')

	const methodErr = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 5, method: 'resources/list', params: {}}), ctx(), 'full')
	assert(JSON.parse(methodErr.body).error.code === -32601, 'an unknown method is -32601')

	const paramsErr = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 6, method: 'tools/call', params: {}}), ctx(), 'full')
	assert(JSON.parse(paramsErr.body).error.code === -32602, 'tools/call without a name is -32602')

	const noMethod = await handleJsonRpc(JSON.stringify({jsonrpc: '2.0', id: 7}), ctx(), 'full')
	assert(JSON.parse(noMethod.body).error.code === -32600,
		'a request with no method is -32600, not a crash on startsWith')

	const numericMethod = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 8, method: 42}), ctx(), 'full')
	assert(JSON.parse(numericMethod.body).error.code === -32600, 'a non-string method is -32600')

	testName = 'notifications are accepted with no body'
	const note = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', method: 'notifications/initialized'}), ctx(), 'full')
	assert(note.statusCode === 204, `notification status ${note.statusCode}`)
	assert(note.body === '', 'a notification has no response body')

	testName = 'a notification becomes a 204 with no message'
	const noteResult = mcpJsonResult(note)
	assert(noteResult.statusCode === 204, `route status ${noteResult.statusCode}`)
	assert(!('message' in noteResult),
		'a 204 must carry no message — an empty one makes the webserver write "[object Object]"')

	testName = 'an ordinary response carries the JSON body and content type'
	const listResult = mcpJsonResult(list)
	assert(listResult.statusCode === 200, `route status ${listResult.statusCode}`)
	assert(listResult.message === list.body, 'the JSON-RPC body is the response body')
	assert((listResult.headers ?? []).some(h => h[0] === 'Content-Type' && h[1] === 'application/json'),
		'the response declares application/json')

	testName = 'off is a 404 from the route, not an empty tool list'
	const offResult = mcpOffResult()
	assert(offResult.statusCode === 404, `off status ${offResult.statusCode}`)
	assert((offResult.message ?? '').length > 0, 'the 404 explains itself')

	testName = 'resolveMode clamps what the bot reports to the deployed ceiling'
	assert(resolveMode('readOnly', 'full').mode === 'readOnly',
		'a bot reporting a higher mode than this process deployed is clamped down')
	assert(resolveMode('full', 'readOnly').mode === 'readOnly',
		'a bot reporting a lower mode is honoured')
	assert(resolveMode('off', 'full').mode === 'off', 'a deployed off cannot be raised by the bot')
	assert(resolveMode('full', 'off').mode === 'off', 'a live off is honoured')

	testName = 'an unreadable live mode falls back to the deployed value and warns'
	const unreadable = resolveMode('readOnly', null)
	assert(unreadable.mode === 'readOnly', 'the deployed value is the fallback')
	assert(!!unreadable.warning, 'the fallback is warned about, not silent')
	assert(!resolveMode('full', 'full').warning, 'an ordinary resolution does not warn')

	testName = 'the RoboArgs accessor clamps to its own boot value'
	RoboArgs.Init({...makeModeArgs(), mcpMode: 'readOnly'})
	RoboArgs.setOverride('mcpMode', 'full')
	assert(RoboArgs.mcpMode === 'readOnly',
		'an override above the boot value must not take effect even when set directly')
	RoboArgs.clearOverride('mcpMode')
	RoboArgs.Init({...makeModeArgs(), mcpMode: 'full'})

	testName = 'the boot value fails closed on a value it cannot parse'
	assert(parseBootMode('off') === 'off', 'a recognised value is honoured')
	assert(parseBootMode('READONLY') === 'readOnly', 'parsing is case-insensitive')
	assert(parseBootMode(undefined) === 'full', 'an unset value gets the default')
	for (const typo of ['none', 'false', 'disabled', '0', 'read-only']) {
		assert(parseBootMode(typo) === 'off',
			`"${typo}" is a stated intent we did not understand, so it must fail closed`)
	}

	testName = 'readOnly withholds the write tools from tools/list'
	const roList = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 7, method: 'tools/list', params: {}}), ctx(), 'readOnly')
	const roNames: string[] = JSON.parse(roList.body).result.tools.map((t: any) => t.name)
	assert(roNames.length === 13, `readOnly listed ${roNames.length} tools, expected 13`)
	for (const write of writeTools) {
		assert(!roNames.includes(write), `readOnly must not advertise ${write}`)
	}
	// The point of splitting the pairs: containing an abusive client must still leave
	// an operator able to diagnose a conflict, just not to resolve it destructively.
	for (const read of ['verify_backout', 'verify_stomp', 'verify_unlock']) {
		assert(roNames.includes(read), `${read} is a read and must survive readOnly`)
	}
	for (const read of ['list_log_sources', 'get_logs']) {
		assert(roNames.includes(read), `${read} is a read and must survive readOnly`)
	}

	testName = 'readOnly refuses an unadvertised write call'
	lastCall = null
	const roCall = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 8, method: 'tools/call',
			params: {name: 'execute_backout', arguments: {cl: 42}}}), ctx(), 'readOnly')
	const roCallBody = JSON.parse(roCall.body)
	assert(roCallBody.result.isError === true, 'a write under readOnly is an error result')
	assert(lastCall === null, 'a refused write must not reach IPC')

	const roShelf = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 8, method: 'tools/call',
			params: {name: 'submit_shelf', arguments: {bot: 'UE5', node: 'Main', edge: 'Dev', cl: 7, shelfCl: 9}}}), ctx(), 'readOnly')
	assert(JSON.parse(roShelf.body).result.isError === true && lastCall === null, 'submit_shelf is only served in full mode')
	const roShelfAs = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 8, method: 'tools/call',
			params: {name: 'submit_shelf_as', arguments: {shelfCl: 9, user: 'some.user'}}}), ctx(), 'readOnly')
	assert(JSON.parse(roShelfAs.body).result.isError === true && lastCall === null, 'submit_shelf_as is only served in full mode')

	testName = 'readOnly still serves reads'
	const roRead = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 9, method: 'tools/call',
			params: {name: 'get_branches', arguments: {}}}), ctx(), 'readOnly')
	assert(JSON.parse(roRead.body).result.isError !== true, 'reads are unaffected by readOnly')

	testName = 'off serves nothing'
	const offList = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 10, method: 'tools/list', params: {}}), ctx(), 'off')
	assert(JSON.parse(offList.body).result.tools.length === 0, 'off advertises no tools')
	lastCall = null
	const offCall = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 11, method: 'tools/call',
			params: {name: 'get_branches', arguments: {}}}), ctx(), 'off')
	assert(JSON.parse(offCall.body).result.isError === true, 'off refuses every call')
	assert(lastCall === null, 'off must not reach IPC')

	testName = '/mcp is registered as a secure POST route'
	assert(__mcpRouteForTest.verb === 'POST', `/mcp verb is ${__mcpRouteForTest.verb}`)
	assert(__mcpRouteForTest.route.test('/mcp'), '/mcp route must match the path')
	assert(__mcpRouteForTest.secure === true,
		'/mcp MUST be a SecureHandler — a plain Handler would expose every tool anonymously')

	testName = 'the route gates: mode, content type, and body'
	const json = 'application/json'
	const listReq = JSON.stringify({jsonrpc: '2.0', id: 1, method: 'tools/list', params: {}})
	const offRoute = await serveMcpRequest('off', json, listReq, ctx())
	assert(offRoute.statusCode === 404, `off route status ${offRoute.statusCode}`)
	assert(!offRoute.headers, 'the 404 carries no json content type')

	assert((await serveMcpRequest('full', 'text/plain', listReq, ctx())).statusCode === 415,
		'text/plain is refused')
	assert((await serveMcpRequest('full', 'application/x-www-form-urlencoded', listReq, ctx())).statusCode === 415,
		'urlencoded is refused')
	assert((await serveMcpRequest('full', '', listReq, ctx())).statusCode === 415,
		'a missing content type is refused')
	assert((await serveMcpRequest('full', 'application/json; charset=utf-8', listReq, ctx())).statusCode === 200,
		'a charset parameter is still json')
	// The gate is what stops a cross-origin form POST, so it has to match the prefix
	// rather than look for 'json' anywhere: a form can send text/json, not application/json.
	assert((await serveMcpRequest('full', 'text/json', listReq, ctx())).statusCode === 415,
		'text/json is refused — only application/json is unforgeable from a form')
	assert((await serveMcpRequest('off', 'text/plain', listReq, ctx())).statusCode === 404,
		'an opted-out instance answers 404 before inspecting the content type')

	const served = await serveMcpRequest('full', json, listReq, ctx())
	assert(JSON.parse(served.message!).result.tools.length === 21, 'the body is parsed and dispatched')
	assert(JSON.parse((await serveMcpRequest('full', json, '', ctx())).message!).error.code === -32700,
		'an empty body is a parse error')

	testName = 'a method other than a notification requires an id'
	lastCall = null
	const noId = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', method: 'tools/call',
			params: {name: 'execute_backout', arguments: {cl: 123}}}), ctx(), 'full')
	assert(JSON.parse(noId.body).error.code === -32600,
		`a write without an id must be refused, saw ${noId.body}`)
	assert(lastCall === null, 'a refused write must not reach IPC')
	assert((await handleJsonRpc(JSON.stringify({jsonrpc: '2.0', method: 'notifications/initialized'}),
		ctx(), 'full')).statusCode === 204, 'a real notification is still accepted')

	testName = 'batches are refused'
	assert(JSON.parse((await handleJsonRpc('[{"jsonrpc":"2.0","id":1,"method":"tools/list"}]',
		ctx(), 'full')).body).error.code === -32600, 'a batch is an invalid request')

	testName = 'initialize answers the server version, not the requested one'
	const oldProto = await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 1, method: 'initialize', params: {protocolVersion: '2024-11-05'}}),
		ctx(), 'full')
	assert(JSON.parse(oldProto.body).result.protocolVersion === '2025-11-25',
		'the answer is the literal server version')

	testName = 'tools/list advertises annotations'
	const listed = JSON.parse((await handleJsonRpc(listReq, ctx(), 'full')).body)
	assert(listed.result.tools.every((t: any) => t.annotations && typeof t.annotations.readOnlyHint === 'boolean'),
		'every listed tool carries readOnlyHint, which clients gate confirmation on')

	testName = 'a successful tools/call returns the operation data, not its message'
	const called = JSON.parse((await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 1, method: 'tools/call',
			params: {name: 'is_running', arguments: {bot: 'UE5'}}}), ctx(), 'full')).body)
	assert(called.result.content[0].text.includes('ok'),
		`the payload is the data, saw ${called.result.content[0].text}`)

	testName = 'an unknown tool through the envelope is an error result'
	assert(JSON.parse((await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 1, method: 'tools/call', params: {name: 'nope', arguments: {}}}),
		ctx(), 'full')).body).result.isError === true, 'an unknown tool is an isError result')

	testName = 'a dead bot process is an error result, not a crash'
	const deadCtx: MCPContext = {...ctxFor(['fte']), sendMessage: async () => null}
	assert(JSON.parse((await handleJsonRpc(
		JSON.stringify({jsonrpc: '2.0', id: 1, method: 'tools/call',
			params: {name: 'is_running', arguments: {bot: 'UE5'}}}), deadCtx, 'full')).body).result.isError === true,
		'a null IPC result is an error result')

	testName = 'write operations forward their operation-specific arguments'
	await dispatch('node_op', {bot: 'UE5', node: 'Main', operation: 'reconsider', cl: 12345}, ctx())
	assert(lastCall!.args[3].cl === '12345', 'reconsider forwards cl, or doOperation throws on undefined')
	await dispatch('node_op', {bot: 'UE5', node: 'Main', operation: 'acknowledge', cl: 7}, ctx())
	assert(lastCall!.args[3].cl === '7', 'acknowledge forwards cl')
	await dispatch('edge_op',
		{bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'set_last_cl', cl: 9, reason: 'because'}, ctx())
	assert(lastCall!.args[4].reason === 'because', 'set_last_cl forwards reason')
	assert(lastCall!.args[4].tags === 'fte', 'write queries carry the caller tags')
	for (const operation of ['acknowledge', 'unacknowledge', 'reconsider']) {
		await dispatch('edge_op', {bot: 'UE5', node: 'Main', edge: 'Dev', operation, cl: 11}, ctx())
		assert(lastCall!.msg === 'doEdgeOp' && lastCall!.args[2] === 'Dev' && lastCall!.args[3] === operation
			&& lastCall!.args[4].cl === '11', `edge ${operation} reaches the edge with its cl`)
	}
	await dispatch('edge_op',
		{bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'skip', cl: 12, reason: 'r', skipReasonCode: 'willredo'}, ctx())
	assert(lastCall!.args[3] === 'skip' && lastCall!.args[4].cl === '12' && lastCall!.args[4].reason === 'r'
		&& lastCall!.args[4].skipReasonCode === 'willredo', 'edge skip forwards cl, reason and reason code')
	assert((await dispatch('edge_op', {bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'skip', cl: 12}, ctx())).statusCode === 400,
		'a skip without a reason is refused')
	assert((await dispatch('edge_op', {bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'skip', cl: 12, reason: 'r',
		skipReasonCode: 'bogus'}, ctx())).statusCode === 400, 'an unknown skip reason code is refused')
	assert((await dispatch('edge_op', {bot: 'UE5', node: 'Main', edge: 'Dev', operation: 'set_last_cl', cl: 12, reason: 'r',
		skipReasonCode: 'willredo'}, ctx())).statusCode === 400, 'only a skip carries a reason code')

	testName = 'string arguments are bounded'
	assert((await dispatch('node_op',
		{bot: 'UE5', node: 'Main', operation: 'pause', msg: 'x'.repeat(2000)}, ctx())).statusCode === 400,
		'an oversized msg is refused')
	assert((await dispatch('node_op',
		{bot: 'UE5', node: 'Main', operation: 'pause', msg: ''}, ctx())).statusCode === 400,
		'an empty required string is refused')

	testName = 'a fractional changelist is refused'
	assert((await dispatch('track_change', {cl: 1.5}, ctx())).statusCode === 400,
		'a fractional cl is not an integer')

	testName = 'every mutating tool is annotated as a write'
	// doNodeOp carries both kinds: verifystomp and verifyunlock only read. Every other
	// operation reaching it mutates, so a tool claiming readOnlyHint has to be named here.
	const readOnlyNodeOps = ['verifystomp', 'verifyunlock']
	const mutatingOps = ['doNodeOp', 'doEdgeOp', 'executeBackout', 'submitShelfAs']
	for (const tool of MCP_TOOLS) {
		lastCall = null
		const probe: {[k: string]: any} = {}
		for (const name of tool.inputSchema.required ?? []) {
			const prop = tool.inputSchema.properties[name]
			probe[name] = prop.type === 'integer' ? 1 : (prop.enum ? prop.enum[0] : 'x')
		}
		if (tool.name === 'node_op' || tool.name === 'edge_op') {
			probe.msg = 'x'
		}
		await dispatch(tool.name, probe, ctx())
		if (lastCall && mutatingOps.includes(lastCall.msg)) {
			const operation = lastCall.msg === 'doEdgeOp' ? lastCall.args[3] : lastCall.args[2]
			const readsOnly = lastCall.msg === 'doNodeOp' && readOnlyNodeOps.includes(operation)
			assert(tool.annotations.readOnlyHint === readsOnly,
				`"${tool.name}" reaches ${lastCall.msg} ${operation ?? ''}, so readOnlyHint should be ${readsOnly}`)
		}
	}

	testName = 'a caller permitted no branches is told so, not given an empty list'
	const filteredOutCtx: MCPContext = {
		...ctxFor([]),
		sendMessage: async (msg: string) => msg === 'getBranches'
			? {statusCode: 200, message: 'OK', data: {
				startTime: 0, version: 'test', botStates: [],
				allBranches: [{bot: 'HIDDEN', name: 'Main', def: {visibility: 'none'}}]}}
			: {statusCode: 200, message: 'OK', data: {ok: true}}
	}
	const permittedNone = await dispatch('get_branches', {}, filteredOutCtx)
	assert(permittedNone.statusCode === 400,
		`a caller permitted nothing must not get a success, saw ${permittedNone.statusCode}`)
	assert(/permitted/.test(permittedNone.message), `the message says why, saw "${permittedNone.message}"`)

	testName = 'a mode lowered at runtime survives a bot respawn'
	// The override lives in the bot process and RoboArgs.Init clears it on respawn,
	// so the web process retains the last lowered value: a crash caused by the
	// abuse the operator was containing must not re-open the endpoint.
	const lowered = resolveMode('full', 'readOnly')
	assert(lowered.mode === 'readOnly' && lowered.lastLowered === 'readOnly', 'a downgrade is retained')

	const afterRespawn = resolveMode('full', 'full', 'readOnly')
	assert(afterRespawn.mode === 'readOnly',
		`a respawned bot reporting the deployed value must not raise it, saw ${afterRespawn.mode}`)
	assert(afterRespawn.lastLowered === 'readOnly', 'and the downgrade is still retained')

	const repeated = resolveMode('full', 'full', afterRespawn.lastLowered)
	assert(repeated.mode === 'readOnly' && repeated.lastLowered === 'readOnly',
		'and repeated respawns do not wear it down')

	const deeper = resolveMode('full', 'off', 'readOnly')
	assert(deeper.mode === 'off' && deeper.lastLowered === 'off', 'a further downgrade replaces the retained value')

	const stale = resolveMode('readOnly', 'readOnly', 'readOnly')
	assert(stale.mode === 'readOnly' && stale.lastLowered === undefined,
		'a retention no lower than the ceiling is dropped')

	testName = 'only an admin setting the tweakable can restore a lowered mode'
	// A bot reporting the deployed value cannot clear the retention, because a respawn
	// looks exactly like a reset from the web process. retainedMode reads the admin's
	// own request instead, which is the one signal that tells the two apart.
	assert(retainedMode('readOnly', 'full') === 'readOnly', 'asking for less than the ceiling is retained')
	assert(retainedMode('off', 'full') === 'off', 'so is asking for off')
	assert(retainedMode('full', 'full') === undefined, 'asking for the ceiling is the reset, and drops it')
	assert(retainedMode('full', 'readOnly') === undefined, 'so does asking above the ceiling')
	assert(retainedMode('nonsense', 'full') === undefined, 'a value we cannot parse retains nothing')
	assert(retainedMode(undefined, 'full') === undefined, 'nor does a missing one')

	const afterReset = resolveMode('full', 'full', retainedMode('full', 'full'))
	assert(afterReset.mode === 'full',
		`a reset must restore service, saw ${afterReset.mode}`)

	const afterLowering = resolveMode('full', 'readOnly', retainedMode('readOnly', 'full'))
	assert(afterLowering.mode === 'readOnly', 'and lowering it again takes effect')

	const botDown = resolveMode('full', null, 'off')
	assert(botDown.mode === 'off', 'an unreadable live mode keeps the retained downgrade, not the ceiling')
	assert(!!botDown.warning && botDown.lastLowered === 'off', 'and warns without dropping it')

	const noRetention = resolveMode('full', null)
	assert(noRetention.mode === 'full' && !!noRetention.warning,
		'with nothing retained an unreadable mode falls back to the deployed value')

	// ---- default Perforce accounts for log viewers: config, token, and the query that leaves the web server
	testName = 'log viewer default accounts'
	Session.initCookieKey(logger)
	const groupConfig = (extra: any[]) => ({
		'server-config': {},
		'bot-groups': [
			{ group: 'GA', tags: ['fte'], p4Protections: { default: { user: 'acctA' }, ServerB: { group: 'grpB' }, 'bad name': { user: 'x' },
				C: { user: 'a b' }, D: { user: 7 }, E: 'acctE', F: { user: 'u', group: 'g' }, G: { owner: 'x' } } },
			{ group: 'GB', tags: ['fte'], p4Protections: { default: { user: 'acctB2' } } },
			{ group: 'GC', tags: ['fte'] },
			{ group: 'GD', tags: ['fte'], p4Protections: 'oops' },
			{ group: 'GE', tags: ['fte'], p4Protections: {} },
			...extra
		]
	})
	Session.__setLdapConfigForTest(groupConfig([]), logger)

	assert(Session.p4GroupsOf(['GA', 'GC', 'GX', 'GA']).join() === 'GA,GC', 'the configured groups are kept once each, with or without stand-ins')
	assert(Session.groupsToP4Users(['GA']).slice().sort().join() === 'ServerB=group:grpB,default=user:acctA',
		'a group gives its stand-ins per server, and drops bad server names, bad names and anything but one user or group')
	assert(Session.groupsToP4Users(['GC']).length === 0, 'a group sharing a tag but with no accounts gives none')
	assert(Session.groupsToP4Users(['GD', 'GE']).length === 0, 'a malformed or empty p4Protections gives none')
	assert(Session.groupsToP4Users(['GA', 'GB']).slice().sort().join() === 'ServerB=group:grpB,default=user:acctA,default=user:acctB2',
		'a viewer in two groups gets the accounts of both')
	assert(Session.groupsToP4Users(['NotAGroup']).length === 0, 'an unknown group gives none')

	const base = { user: 'ann', displayName: 'Ann', tags: new Set(['fte']) }
	const roundTrip = Session.tokenToAuthData(Session.authDataToToken({ ...base, p4Groups: ['GA'] }, 'okta'))
	assert(!!roundTrip && roundTrip.p4Groups!.join() === 'GA', 'the group names survive the signed token')
	const oldToken = Session.tokenToAuthData(Session.authDataToToken(base, 'okta'))
	assert(!!oldToken && Array.isArray(oldToken.p4Groups) && oldToken.p4Groups.length === 0, 'a token without them decodes to none')

	const sent: any[] = []
	const stub = (reply: any) => (msg: string, args?: any[]) => { sent.push({ msg, query: args![0] }); return reply }
	const hostile = 'https://robomerge.test/api/logs?p4Users=default%3Dadmin&who=root&tags=admin'

	const signedIn = { ...base, p4Groups: ['GA'] }
	const ok = await __logAppForTest(signedIn, hostile, stub({ statusCode: 200, data: { lines: [1] } })).getLogs()
	assert(sent[0].msg === 'getLogs' && sent[0].query.p4Users.split(',').sort().join() === 'ServerB=group:grpB,default=user:acctA',
		`the query carries the session's accounts, not the client's: ${sent[0].query.p4Users}`)
	assert(sent[0].query.who === 'ann' && sent[0].query.tags === 'fte', 'and who and tags are the session\'s')
	assert(JSON.stringify(ok) === '{"lines":[1]}', 'a success is returned as its bare data, not wrapped')

	Session.__setLdapConfigForTest({ 'server-config': {}, 'bot-groups': [{ group: 'GA', tags: ['fte'], p4Protections: { default: { user: 'acctA2' } } }] }, logger)
	await __logAppForTest(signedIn, hostile, stub({ statusCode: 200, data: {} })).getLogSources()
	assert(sent[1].msg === 'getLogSources' && sent[1].query.p4Users === 'default=user:acctA2', 'a changed account applies to a signed-in viewer at once')

	Session.__setLdapConfigForTest({ 'server-config': {}, 'bot-groups': [{ group: 'GA', tags: ['fte'] }] }, logger)
	await __logAppForTest(signedIn, hostile, stub({ statusCode: 200, data: {} })).getLogs()
	assert(sent[2].query.p4Users === '', 'a removed account applies at once, and nothing client-supplied stands in')

	await __logAppForTest(base, hostile, stub({ statusCode: 200, data: {} })).getLogs()
	assert(sent[3].query.p4Users === '', 'an old session with no group names gets no accounts')

	const other = __logAppForTest(signedIn, hostile, stub(null))
	assert(other.getQueryFromSecure().p4Users === '', 'other handlers never carry accounts, whatever the client sent')

	const down: any = await other.getLogs()
	assert(down.statusCode === 503 && JSON.stringify(down.headers) === '[["Cache-Control","no-store"]]', 'an absent bot process is a 503 marked no-store')

	const tasks = await __logAppForTest(signedIn, hostile, stub({ statusCode: 200, data: [{ cmd: 'p4 x' }] })).getP4Tasks()
	const taskQuery = sent[sent.length - 1]
	assert(taskQuery.msg === 'getp4tasks' && taskQuery.query.who === 'ann' && taskQuery.query.tags === 'fte',
		'p4 tasks carry the session\'s identity')
	assert(JSON.stringify(tasks) === '[{"cmd":"p4 x"}]', 'p4 tasks are returned as bare data')
	const page: any = await __logAppForTest(signedIn, hostile, stub({ statusCode: 200, data: [] }), { accept: 'text/html' }).getP4Tasks()
	assert(page.statusCode === 200 && page.headers.some((h: string[]) => h[0] === 'Cache-Control' && h[1] === 'no-store'),
		'the p4 tasks page is marked no-store too')
	const tasksDown: any = await other.getP4Tasks()
	assert(tasksDown.statusCode === 503 && JSON.stringify(tasksDown.headers) === '[["Cache-Control","no-store"]]', 'and so is its 503')
	assert(__p4TasksRouteForTest.secure && !__p4TasksRouteForTest.opts?.requiredTags,
		'p4 tasks needs a signed-in user but no particular tag')

	testName = 'a bad ldap.cfg.json changes nothing'
	{
		const good = { 'server-config': {}, 'bot-groups': [{ group: 'GA', tags: ['fte'], p4Protections: { default: { user: 'acctA' } } }] }
		const tryApply = (config: any) => {
			Session.__setLdapConfigForTest(good, logger)
			try {
				Session.__setLdapConfigForTest(config, logger)
			}
			catch {
			}
			return Session.groupsToP4Users(['GA']).join()
		}
		assert(tryApply({ 'bot-groups': { group: 'GA' } }) === 'default=user:acctA', 'bot-groups that is not a list is refused whole')
		assert(tryApply(null) === 'default=user:acctA', 'a file that is not an object is refused whole')
		assert(tryApply({ 'server-config': {}, 'bot-groups': [null, { group: 'GA', tags: ['fte'], p4Protections: { default: { user: 'acctN' } } }] }) === 'default=user:acctN',
			'a null entry is skipped, the rest applies')
		Session.__setLdapConfigForTest({ 'server-config': {}, 'bot-groups': [{ group: 'GT', tags: 5 }, { group: 'GS', tags: 'admin' }, { group: 'GO', tags: ['fte'] }] }, logger)
		assert(Session.groupsToTags(['GT', 'GS']).size === 0 && Session.groupsToTags(['GO']).has('fte'), 'tags that are not a list of names give nothing, without breaking sign-in')
		Session.__setLdapConfigForTest(good, logger)
	}

	testName = 'sign-in expiry and renewal'
	{
		const DAY = 24 * 60 * 60
		const now = Date.now()
		const nowSec = Math.floor(now / 1000)
		const who = { user: 'ann', displayName: 'Ann', tags: new Set(['fte', 'admin']), p4Groups: ['GA'] }
		const okta = (daysAgo: number) => Session.authDataToToken(who, 'okta', now - daysAgo * DAY * 1000)
		const ldap = (daysAgo: number) => Session.authDataToToken(who, 'ldap', now - daysAgo * DAY * 1000)
		const payloadOf = (token: string) => JSON.parse(Buffer.from(token.split(':')[0].replace(/-/g, '+').replace(/_/g, '/'), 'base64').toString('utf8'))
		const encode = (payload: any) => Buffer.from(JSON.stringify(payload)).toString('base64').replace(/\+/g, '-').replace(/\//g, '_')

		assert(!!Session.tokenToAuthData(okta(0)) && !!Session.tokenToAuthData(ldap(0)), 'a fresh token is accepted')
		assert(!!Session.tokenToAuthData(okta(13.9)) && !Session.tokenToAuthData(okta(14.01)), 'an Okta sign-in lasts 14 days')
		assert(!!Session.tokenToAuthData(ldap(6.9)) && !Session.tokenToAuthData(ldap(7.01)), 'an LDAP sign-in lasts 7 days')
		assert(!Session.tokenToAuthData(okta(-0.01)), 'a token issued in the future is rejected')

		const fresh = payloadOf(okta(0))
		assert(!!Session.tokenToAuthData(Session.__signForTest(fresh)), 'a re-signed copy of a fresh token is accepted')
		assert(!Session.tokenToAuthData(Session.__signForTest({ ...fresh, version: 0.6 })), 'an older token version is rejected')
		assert(!Session.tokenToAuthData(Session.__signForTest({ user: 'ann', displayName: 'Ann', tags: ['fte'], version: 0.6 })),
			'a token from before expiry existed is rejected')
		for (const missing of ['signIn', 'iat', 'exp']) {
			const payload = { ...fresh }
			delete payload[missing]
			assert(!Session.tokenToAuthData(Session.__signForTest(payload)), `a token without ${missing} is rejected`)
		}
		assert(!Session.tokenToAuthData(Session.__signForTest({ ...fresh, signIn: 'toString' })), 'an unknown sign-in kind is rejected')

		const stale = okta(15)
		const tampered = `${encode({ ...payloadOf(stale), exp: nowSec + DAY })}:${stale.split(':')[1]}`
		assert(!Session.tokenToAuthData(tampered), 'an expiry changed without the key is rejected')

		assert(Session.renewToken(okta(6.9), now) === null, 'an Okta token under half its life is not renewed')
		const renewed = Session.renewToken(okta(7.1), now)
		const renewedData = renewed && Session.tokenToAuthData(renewed)
		assert(!!renewedData && renewedData.user === 'ann' && renewedData.displayName === 'Ann' &&
			[...renewedData.tags].sort().join() === 'admin,fte' && renewedData.p4Groups!.join() === 'GA', 'renewal keeps the same user, tags and groups')
		const renewedPayload = renewed ? payloadOf(renewed) : {}
		assert(renewedPayload.signIn === 'okta' && renewedPayload.iat === nowSec && renewedPayload.exp === nowSec + 14 * DAY, 'a renewed Okta token gets a fresh 14 days')
		assert(!!renewed && Session.renewToken(renewed, now) === null, 'a renewed token is not renewed again straight away')
		const renewedLdap = Session.renewToken(ldap(3.6), now)
		const renewedLdapPayload = renewedLdap ? payloadOf(renewedLdap) : {}
		assert(Session.renewToken(ldap(3.4), now) === null && renewedLdapPayload.signIn === 'ldap' && renewedLdapPayload.exp === nowSec + 7 * DAY,
			'an LDAP token renews after half of 7 days, as LDAP with a fresh 7 days')
		assert(Session.renewToken(okta(15), now) === null, 'an expired token is not renewed')

		const seconds = (s: number) => s / DAY
		assert(!!Session.tokenToAuthData(okta(14 + seconds(30))) && !Session.tokenToAuthData(okta(14 + seconds(90))), 'expiry allows 60 seconds of clock difference')
		assert(!!Session.tokenToAuthData(okta(-seconds(30))) && !Session.tokenToAuthData(okta(-seconds(90))), 'issue time allows 60 seconds of clock difference')
		assert(Session.renewToken(okta(14 + seconds(30)), now) === null, 'a token inside the tolerance after expiry is not renewed')

		const cookies = await __cookieAuthForTest('')
		const oktaToken = okta(0)
		assert(cookies.authCookie(oktaToken) === `auth=${oktaToken}; Path=/; HttpOnly; SameSite=Lax; Secure`, 'an Okta cookie is a browser-session cookie')
		const ldapToken = ldap(0)
		const ldapCookie = cookies.authCookie(ldapToken)
		const maxAgeOf = (cookie: string) => Number((cookie.match(/; Max-Age=(\d+);/) || [])[1])
		const freshAge = maxAgeOf(ldapCookie)
		const olderAge = maxAgeOf(cookies.authCookie(ldap(3)))
		assert(ldapCookie === `auth=${ldapToken}; Path=/; Max-Age=${freshAge}; HttpOnly; SameSite=Lax; Secure` && Math.abs(freshAge - 7 * DAY) <= 5,
			`an LDAP cookie persists for 7 days, got Max-Age ${freshAge}`)
		assert(Math.abs(olderAge - 4 * DAY) <= 5, `an LDAP cookie persists for the rest of its lifetime, got Max-Age ${olderAge}`)
		assert(Session.cookieMaxAgeSeconds(ldap(3), now) === 4 * DAY && Session.cookieMaxAgeSeconds(okta(3), now) === null, 'Max-Age is the exact remaining LDAP lifetime')

		const signIn = (token: string) => __cookieAuthForTest(`other=1; auth=${token}`)
		const recent = await signIn(okta(1))
		assert(!recent.result && !!recent.authData && recent.authData.user === 'ann' && recent.extraResponseHeaders().length === 0,
			'a recent cookie signs in and sends no new cookie')
		const old = await signIn(okta(8))
		const extra = old.extraResponseHeaders()
		const setCookie = (extra.find(([key]) => key === 'Set-Cookie') || ['', ''])[1]
		const reissued = setCookie.slice('auth='.length, setCookie.indexOf(';'))
		const reissuedData = Session.tokenToAuthData(reissued)
		assert(!old.result && setCookie.startsWith('auth=') && extra.some(([key, value]) => key === 'Cache-Control' && value === 'no-store') &&
			!!reissuedData && reissuedData.user === 'ann' && Session.renewToken(reissued) === null, 'an old cookie signs in and is reissued on the response')
		const expired = await signIn(okta(15))
		const none = await __cookieAuthForTest('')
		assert(!expired.authData && expired.extraResponseHeaders().length === 0 && !!expired.result && expired.result.statusCode === 302 &&
			JSON.stringify(expired.result) === JSON.stringify(none.result), 'an expired cookie gets the same sign-in redirect as no cookie')

		const server: any = new WebServer(logger)
		const written: any[] = []
		const response = { writeHead: (code: number, headers: any) => written.push({ code, headers }), write: () => {}, end: () => {} }
		const request = { url: new URL('https://robomerge.test/'), cookies: '' }
		const withExtra = (headers: [string, string][]) => ({ extraResponseHeaders: () => headers })
		await server.handleCustomRequest(withExtra([['Set-Cookie', 'renewed'], ['Cache-Control', 'no-store']]), response, request,
			async () => ({ statusCode: 200, data: 1 }), ['/'])
		await server.handleCustomRequest(withExtra([['Set-Cookie', 'renewed'], ['Cache-Control', 'no-store']]), response, request,
			async () => ({ statusCode: 200, message: 'ok', headers: [['set-cookie', 'mine']] }), ['/'])
		assert(written[0].headers['Set-Cookie'] === 'renewed' && written[0].headers['Cache-Control'] === 'no-store', 'the web server adds the app headers')
		assert(written[1].headers['set-cookie'] === 'mine' && !('Set-Cookie' in written[1].headers) && written[1].headers['Cache-Control'] === 'no-store',
			"a header the handler set wins over the app's")
	}

	testName = 'read-only access'
	{
		Session.initCookieKey(logger)
		Session.__setLdapConfigForTest({ 'server-config': {}, 'bot-groups': [
			{ group: 'GR', tags: ['fte'], readOnly: true },
			{ group: 'GW', tags: ['fte'] },
			{ group: 'GF', tags: ['fte'], readOnly: false },
			{ group: 'GBad', tags: ['fte'], readOnly: 'yes' },
			{ group: 'GC', tags: ['fn'] },
			{ group: 'GDup', tags: ['fte'] },
			{ group: 'GDup', tags: ['fte'], readOnly: true }
		] }, logger)
		assert(Session.isReadOnly(['GR']) && Session.isReadOnly(['GR', 'NotAGroup']), 'a caller whose configured groups are all readOnly is read-only')
		assert(!Session.isReadOnly(['GR', 'GW']) && !Session.isReadOnly(['GR', 'GF']), 'a writable group wins')
		assert(!Session.isReadOnly([]) && !Session.isReadOnly(['NotAGroup']), 'no configured groups is not read-only')
		assert(Session.isReadOnly(['GBad']), 'a readOnly that is not true or false is read-only')
		assert(Session.isReadOnly(['GDup']), 'a repeated group takes the last entry\'s readOnly')
		const signedInTags = new Set(['fn', 'fte'])
		assert([...Session.writeTags(['GC', 'GR'], signedInTags)].join() === 'fn', 'a readOnly group\'s tags never count for writes')
		assert(Session.writeTags(['GC', 'GW'], signedInTags) === signedInTags, 'with no readOnly group the signed-in tags are kept')

		const roCtx: MCPContext = { ...ctx(), readOnly: true }
		const roList = JSON.parse((await handleJsonRpc(
			JSON.stringify({jsonrpc: '2.0', id: 1, method: 'tools/list', params: {}}), roCtx, 'full')).body)
		assert(roList.result.tools.length > 0 && roList.result.tools.every((t: any) => t.annotations.readOnlyHint),
			'a read-only caller is listed only the read tools on a full instance')
		lastCall = null
		const roWrite = JSON.parse((await handleJsonRpc(
			JSON.stringify({jsonrpc: '2.0', id: 2, method: 'tools/call', params: {name: 'execute_backout', arguments: {cl: 42}}}), roCtx, 'full')).body)
		assert(roWrite.result.isError === true && /read-only/.test(roWrite.result.content[0].text) && lastCall === null,
			'a read-only caller\'s write is refused before IPC')
		const roRead = JSON.parse((await handleJsonRpc(
			JSON.stringify({jsonrpc: '2.0', id: 3, method: 'tools/call', params: {name: 'get_branches', arguments: {}}}), roCtx, 'full')).body)
		assert(roRead.result.isError !== true, 'a read-only caller can still read')
		assert(__mcpRouteForTest.opts?.allowReadOnly === true, 'POST /mcp does its own read-only check')
		const mcpWho = JSON.parse((await handleJsonRpc(
			JSON.stringify({jsonrpc: '2.0', id: 4, method: 'tools/call', params: {name: 'whoami', arguments: {}}}), roCtx, 'full')).body)
		assert(JSON.parse(mcpWho.result.content[0].text).readOnly === true, 'the MCP whoami says read-only')

		const cookieFor = (groups: string[], tags = ['fte']) =>
			`auth=${Session.authDataToToken({ user: 'ann', displayName: 'Ann', tags: new Set(tags), p4Groups: groups }, 'okta')}`
		const ops: {msg: string, args: any[]}[] = []
		const stub = (msg: string, args?: any[]) => {
			ops.push({ msg, args: args || [] })
			return msg === 'getMcpMode' ? { statusCode: 200, data: 'full' } : msg === 'getBranches' ? null : { statusCode: 200, message: 'ok', data: {} }
		}
		const opsSent = () => ops.filter(op => op.msg !== 'getMcpMode')
		const refused = await __secureAppForTest(cookieFor(['GR']), stub).nodeOp()
		assert(refused.statusCode === 403 && opsSent().length === 0, 'a read-only caller gets 403 on a write route, before IPC')
		await __secureAppForTest(cookieFor(['GR', 'GW']), stub).nodeOp()
		assert(opsSent().map(op => op.msg).join() === 'doNodeOp', 'a caller with a writable group reaches the write route')
		const who = await __secureAppForTest(cookieFor(['GR']), stub).whoami()
		assert(who.readOnly === true, 'a read-only caller can call GET routes, and whoami says read-only')
		assert((await __secureAppForTest(cookieFor(['GW']), stub).whoami()).readOnly === false, 'whoami says writable')

		// A contractor who is also in a readOnly group: sees with both groups' tags, writes with their own.
		const mixed = cookieFor(['GC', 'GR'], ['fn', 'fte'])
		ops.length = 0
		await __secureAppForTest(mixed, stub, 'https://robomerge.test/api/op?writeTags=admin&readOnly=').nodeOp()
		assert(ops.length === 1 && ops[0].args[3].tags === 'fn' && ops[0].args[3].writeTags === undefined,
			`a write carries only the writable groups' tags, and a client-sent writeTags is dropped: ${JSON.stringify(ops[0] && ops[0].args[3])}`)
		assert(ops[0].args[3].readOnly === undefined,
			`a client-sent readOnly is dropped: ${JSON.stringify(ops[0] && ops[0].args[3])}`)
		const restart = await __secureAppForTest(mixed, stub).restartBot()
		assert(restart.statusCode === 403 && ops.length === 1, 'a write route\'s required tag must come from a writable group')
		ops.length = 0
		await __secureAppForTest(mixed, stub).getBranches()
		const branchQuery = ops.find(op => op.msg === 'getBranches')!.args[0]
		assert(branchQuery.tags.split(',').sort().join() === 'fn,fte' && branchQuery.writeTags === 'fn',
			'reads carry every tag, and the tags cached for Slack actions are the write tags')

		const mcpCall = async (cookie: string, method: string, params: any) => {
			const body = JSON.stringify({jsonrpc: '2.0', id: 1, method, params})
			const route = await __secureAppForTest(cookie, stub, 'https://robomerge.test/mcp', body).mcp()
			assert(route.statusCode === 200, `POST /mcp answered ${route.statusCode}: ${route.message}`)
			return JSON.parse(route.message).result
		}
		ops.length = 0
		const routeList = await mcpCall(cookieFor(['GR']), 'tools/list', {})
		assert(routeList && routeList.tools.every((t: any) => t.annotations.readOnlyHint), 'POST /mcp lists a read-only caller only the read tools')
		const routeWrite = await mcpCall(cookieFor(['GR']), 'tools/call', {name: 'node_op', arguments: {bot: 'b', node: 'n', operation: 'pause', msg: 'm'}})
		assert(routeWrite && routeWrite.isError === true && opsSent().length === 0, 'POST /mcp refuses a read-only caller\'s write')
		await mcpCall(mixed, 'tools/call', {name: 'node_op', arguments: {bot: 'b', node: 'n', operation: 'pause', msg: 'm'}})
		const mcpWrite = opsSent().find(op => op.msg === 'doNodeOp')
		assert(!!mcpWrite && mcpWrite.args[3].tags === 'fn', 'an MCP write carries only the writable groups\' tags')
		await mcpCall(mixed, 'tools/call', {name: 'get_branches', arguments: {}})
		const mcpRead = opsSent().find(op => op.msg === 'getBranches')
		assert(!!mcpRead && mcpRead.args[0].tags.split(',').sort().join() === 'fn,fte' && mcpRead.args[0].writeTags === 'fn',
			'an MCP read carries every tag, and the tags cached for Slack actions are the write tags')

		Session.__setLdapConfigForTest({ 'server-config': {}, 'bot-groups': [{ group: 'GA', tags: ['fte'], p4Protections: { default: { user: 'acctA' } } }] }, logger)
	}

	if (fails === 0) {
		logger.info(`MCP tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`MCP tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
