// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Branch visibility is applied in the IPC layer, so these tests drive
// IPC.handle rather than Status.restrictToUser directly. That distinction is the
// point: a test of the helper alone would still pass if someone removed the call
// to it from getBranches, which is exactly the defect this change fixes —
// the rule used to live in the web process, where a caller could simply not
// apply it.

import { ContextualLogger } from '../common/logger'
import { IPCControls } from './bot-interfaces'
import { BranchDefs } from './branchdefs'
import { BranchGraph } from './branchgraph'
import { IPC, OperationReturnType } from './ipc'
import { EDGE_OP_REQUIRES, NODE_OP_REQUIRES } from './mcp-tools'
import { RoboArgs } from './roboargs'
import { Session } from './session'
import { dispatchSlackInteractivePayload } from './slack-actions'
import { Status } from './status'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

// Enough of a Branch for Status.addBranch: makeBranchDef copies every truthy
// property, addBranch reads parent.botname, and a null `bot` takes the
// no-running-bot path that sets display_name.
function fakeBranch(botname: string, name: string, visibility: string | string[]) {
	return {
		parent: {botname},
		name,
		displayName: name,
		visibility,
		isMonitored: true,
		bot: null
	}
}

// Enough of a GraphBot for getBranches: it reports its own bot state and
// exposes a branch list.
function fakeGraphBot(botname: string, branches: any[]) {
	return {
		applyStatus: (status: Status) => status.reportBotState(botname, {} as any),
		branchGraph: {
			branches,
			getBranch: (name: string) => branches.find(b => b.name.toUpperCase() === name.toUpperCase())
		}
	}
}

function fakeRobo() {
	const bots = new Map<string, any>([
		['PUBLIC', fakeGraphBot('PUBLIC', [fakeBranch('PUBLIC', 'Main', 'all')])],
		['RESTRICTED', fakeGraphBot('RESTRICTED', [fakeBranch('RESTRICTED', 'Main', ['fte'])])],
		['HIDDEN', fakeGraphBot('HIDDEN', [fakeBranch('HIDDEN', 'Main', 'none')])],
		// Two branches under one bot, one visible to everyone and one not. Without
		// this, "keep the bot when any branch survives" and "drop the bot when any
		// branch is hidden" produce identical results and the pruning criterion is
		// untestable.
		['MIXED', fakeGraphBot('MIXED', [
			fakeBranch('MIXED', 'Open', 'all'),
			fakeBranch('MIXED', 'Closed', ['fte'])
		])],
		// No visibility at all. Must fail closed rather than read as unrestricted.
		['UNSET', fakeGraphBot('UNSET', [fakeBranch('UNSET', 'Main', undefined as any)])]
	])
	return {graphBots: bots, VERSION_STRING: 'test'} as any
}

// A Status crosses the process boundary as JSON (watchdog.ts fork/child.send), so
// anything the web process reads off it must be an own enumerable property.
// Asserting against the live in-process object instead would pass even if the
// field became non-enumerable, private, or a getter — which is the one property
// this whole mechanism depends on.
function overIPC(result: any) {
	return JSON.parse(JSON.stringify(result))
}


// doOperation needs a branch with a live bot attached, which the read fixtures
// deliberately lack. pausedNodes records what actually reached the bot, so a
// refused operation can be told apart from one that was allowed through and
// happened to fail.
const pausedNodes: string[] = []
const acknowledgedNodes: string[] = []

function fakeOpBranch(botname: string, name: string, visibility: string | string[]) {
	// Typed as IPCControls so that adding an operation to the MCP tools without a
	// stub here is a compile error rather than a TypeError mid-suite. doOperation
	// reaches node and edge targets through this one interface.
	const ok = {success: true, message: 'OK'}
	const controls: IPCControls & {isAvailable: boolean} = {
		block: (_info: any) => {},
		unblock: (_reason: string) => {},
		pause: (_message: string, _owner: string) => { pausedNodes.push(`${botname}:${name}`) },
		unpause: (_requester: string) => {},
		reconsider: (_who: string, _cl: number, _args?: any) => {},
		acknowledge: (_who: string, _cl: number) => {
			acknowledgedNodes.push(`${botname}:${name}`)
			return ok
		},
		unacknowledge: (_cl: number) => ok,
		forceSetLastClWithContext: (_value: number, ..._rest: any[]) => 1,
		setGateCl: async (_value: number, ..._rest: any[]) => 1,
		setTemporaryGate: async (_value: number, ..._rest: any[]) => 1,
		clearTemporaryGate: (..._rest: any[]) => {},
		isAvailable: true
	}
	const bot: any = {
		...controls,
		isRunning: true,
		reparseOutstandingSyntaxErrorsForRetry: async () => {},
		checkSkip: (_cl: number, _target: string) => ok,
		getIPCControls: () => controls,
		getImmediateEdge: (_edge: string) => ({getIPCControls: () => controls})
	}
	return {
		parent: {botname},
		name,
		displayName: name,
		visibility,
		isMonitored: true,
		bot
	}
}

function fakeRoboForOps() {
	const graphs = new Map<string, any>()
	// OPCHECK exists so the 'advertised but not implemented' sweep can run every
	// operation without its side effects landing on a bot other assertions read.
	for (const [botname, visibility] of
		[['RESTRICTED', ['fte']], ['HIDDEN', 'none'], ['OPCHECK', 'all']] as [string, any][]) {
		const branches = [fakeOpBranch(botname, 'Main', visibility)]
		graphs.set(botname, {branches, getBranch: (n: string) => branches.find(b => b.name.toUpperCase() === n.toUpperCase())})
	}
	return {
		getBranchGraph: (name: string) => graphs.get(name.toUpperCase()) || null,
		graphBots: new Map(),
		VERSION_STRING: 'test'
	} as any
}


// getPersistence reads settings.object, which is keyed by node name, plus a
// version marker that is not a node.
function fakeRoboForPersistence() {
	const branchesFor: {[bot: string]: any[]} = {
		MIXED: [fakeBranch('MIXED', 'Open', 'all'), fakeBranch('MIXED', 'Closed', ['fte'])],
		HIDDEN: [fakeBranch('HIDDEN', 'Main', 'none')]
	}
	const dumps: {[bot: string]: any} = {
		MIXED: {version: '3.3.0', Open: {queuedCls: [1]}, Closed: {queuedCls: [2]}},
		HIDDEN: {version: '3.3.0', Main: {queuedCls: [3]}}
	}
	return {
		dumpSettingsForBot: (name: string) => dumps[name.toUpperCase()],
		getBranchGraph: (name: string) => {
			const branches = branchesFor[name.toUpperCase()]
			return branches
				? {branches, getBranch: (n: string) => branches.find(b => b.name.toUpperCase() === n.toUpperCase())}
				: null
		},
		graphBots: new Map(),
		VERSION_STRING: 'test'
	} as any
}

function fakeRoboForRunning() {
	const branchesFor: {[bot: string]: any[]} = {
		PUBLIC: [fakeBranch('PUBLIC', 'Main', 'all')],
		HIDDEN: [fakeBranch('HIDDEN', 'Main', 'none')],
		// One bot, one visible branch and one not. With a single branch per bot,
		// "any branch is visible" and "every branch is visible" agree, so the
		// criterion cannot be told from its opposite.
		MIXED: [fakeBranch('MIXED', 'Open', 'all'), fakeBranch('MIXED', 'Closed', 'none')]
	}
	const bots = new Map<string, any>()
	for (const name of Object.keys(branchesFor)) {
		bots.set(name, {isRunningBots: () => true})
	}
	return {
		graphBots: bots,
		getBranchGraph: (name: string) => {
			const branches = branchesFor[name.toUpperCase()]
			return branches ? {branches, getBranch: (n: string) => branches.find(b => b.name === n)} : null
		},
		roboMergeLogger: undefined,
		VERSION_STRING: 'test'
	} as any
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('IPCVisibility')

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

	const ipc = new IPC(fakeRobo())
	const queryFor = (tags: string) => ({who: 'test.user', tags})
	// Deliberately not tolerant of a missing payload: `(x || [])` would make every
	// "sees nothing" assertion pass when the operation returned an error or nothing
	// at all, which is how a broken endpoint looks identical to a filtered one.
	const branchesIn = (result: any) => {
		const data = overIPC(result).data
		assert(!!data && Array.isArray(data.allBranches), 'result carries an allBranches array')
		return data.allBranches
	}
	const botsIn = (result: any) => branchesIn(result).map((b: any) => b.bot).sort()

	testName = 'getBranches filters by the caller tags'
	const tagless = await ipc.handle({name: 'getBranches', args: [queryFor('')]})
	assert(tagless.statusCode === 200, `status ${tagless.statusCode}`)
	assert(botsIn(tagless).join(',') === 'MIXED,PUBLIC',
		`a caller with no tags sees only visibility:'all', saw [${botsIn(tagless)}]`)

	const fte = await ipc.handle({name: 'getBranches', args: [queryFor('fte')]})
	assert(botsIn(fte).join(',') === 'MIXED,MIXED,PUBLIC,RESTRICTED',
		`an fte caller sees 'all' and ['fte'] but never 'none', saw [${botsIn(fte)}]`)

	const other = await ipc.handle({name: 'getBranches', args: [queryFor('wex,eos')]})
	assert(botsIn(other).join(',') === 'MIXED,PUBLIC',
		`unrelated tags grant nothing extra, saw [${botsIn(other)}]`)

	testName = 'a caller with no identity is refused, not quietly filtered'
	// Refusing beats returning the least-privileged subset: a caller that forgets
	// the query gets a visible error instead of a plausible-looking partial graph.
	const noQuery = await ipc.handle({name: 'getBranches', args: []})
	assert(noQuery.statusCode === 400, `no query status ${noQuery.statusCode}`)
	assert(!noQuery.data, 'a refused call carries no branch data')
	const emptyTags = await ipc.handle({name: 'getBranches', args: [{who: 'test.user'}]})
	assert(emptyTags.statusCode === 400, 'a query without tags is refused')
	// An empty tag string is a real tagless user, not a missing identity.
	assert((await ipc.handle({name: 'getBranches', args: [queryFor('')]})).statusCode === 200,
		'an empty tags string is an identity, and is served')

	testName = 'bot states are pruned to the visible bots'
	const states = (result: any) => overIPC(result).data.botStates.map((s: any[]) => s[0]).sort()
	assert(states(tagless).join(',') === 'MIXED,PUBLIC',
		`a hidden bot's state must not survive, saw [${states(tagless)}]`)
	assert(states(fte).join(',') === 'MIXED,PUBLIC,RESTRICTED', `fte bot states [${states(fte)}]`)

	testName = 'getBranch filters the single branch it returns'
	const hidden = await ipc.handle({name: 'getBranch', args: ['HIDDEN', 'Main', queryFor('fte')]})
	assert(botsIn(hidden).length === 0, `a hidden branch must not be returned, saw [${botsIn(hidden)}]`)

	const restricted = await ipc.handle({name: 'getBranch', args: ['RESTRICTED', 'Main', queryFor('')]})
	assert(botsIn(restricted).length === 0, 'a restricted branch is withheld from a tagless caller')

	const permitted = await ipc.handle({name: 'getBranch', args: ['RESTRICTED', 'Main', queryFor('fte')]})
	assert(botsIn(permitted).join(',') === 'RESTRICTED', 'a permitted branch is returned')

	const publicBranch = await ipc.handle({name: 'getBranch', args: ['PUBLIC', 'Main', queryFor('')]})
	assert(botsIn(publicBranch).join(',') === 'PUBLIC', "a visibility:'all' branch needs no tags")

	testName = 'getBranch with no identity is refused'
	const noQueryBranch = await ipc.handle({name: 'getBranch', args: ['RESTRICTED', 'Main']})
	assert(noQueryBranch.statusCode === 400, `no-query getBranch status ${noQueryBranch.statusCode}`)
	assert(!noQueryBranch.data, 'a refused getBranch carries no branch data')

	// The filter moved out of getForUser, so the signal it derived from the
	// unfiltered list has to survive the move — otherwise the dashboard cannot
	// tell "you may see nothing" from "there is nothing".
	testName = 'insufficientPrivelege survives filtering in the bot process'
	const taglessView = Status.fromIPC(overIPC(tagless), logger)
		.getForUser({user: 'test.user', displayName: 'Test User', tags: new Set<string>()})
	assert(taglessView.branches.map(b => b.bot).sort().join(',') === 'MIXED,PUBLIC',
		`the tagless view keeps the 'all' branches, saw [${taglessView.branches.map(b => b.bot)}]`)
	assert(taglessView.insufficientPrivelege !== true,
		'a caller who can see a branch is not insufficiently privileged')

	const nothingVisible = await ipc.handle({name: 'getBranch', args: ['HIDDEN', 'Main', queryFor('fte')]})
	const nothingView = Status.fromIPC(overIPC(nothingVisible), logger)
		.getForUser({user: 'test.user', displayName: 'Test User', tags: new Set(['fte'])})
	assert(nothingView.branches.length === 0, 'nothing survived the filter')
	assert(nothingView.insufficientPrivelege === true,
		'a caller filtered down to nothing must still be reported as insufficiently privileged')

	testName = 'a mixed bot keeps its state when only some branches are visible'
	// The criterion is "keep the bot if any branch survives", not "drop the bot if
	// any branch is hidden". Only a bot with two differently-visible branches can
	// tell those apart.
	const mixedVisible = branchesIn(tagless).filter((b: any) => b.bot === 'MIXED')
	assert(mixedVisible.length === 1, `MIXED contributes one visible branch, saw ${mixedVisible.length}`)
	assert(mixedVisible[0].def.name === 'Open', `the visible one is Open, saw ${mixedVisible[0].def.name}`)
	assert(states(tagless).includes('MIXED'),
		'a bot with one visible branch keeps its state - dropping it loses aliases and lastError')

	testName = 'a branch with no visibility set is withheld'
	assert(!botsIn(tagless).includes('UNSET'), 'unset visibility must not read as unrestricted')
	assert(!botsIn(fte).includes('UNSET'), 'unset visibility is not granted by holding a tag either')

	testName = 'an empty graph is not mistaken for a filtered one'
	// Without the second half of the flag's guard, an empty instance reports the
	// caller as insufficiently privileged and the dashboard claims bots are running.
	const emptyIpc = new IPC({graphBots: new Map(), VERSION_STRING: 'test'} as any)
	const empty = await emptyIpc.handle({name: 'getBranches', args: [queryFor('fte')]})
	assert(overIPC(empty).data.filteredToNothing === false, 'an empty graph must not set the flag')
	const emptyView = Status.fromIPC(overIPC(empty), logger)
		.getForUser({user: 'test.user', displayName: 'Test User', tags: new Set(['fte'])})
	assert(emptyView.insufficientPrivelege !== true,
		'nothing running is not the same as nothing permitted')

	testName = 'a getBranches caller permitted none of several branches'
	// The only path that surfaces insufficientPrivelege to a real user.
	const restrictedOnly = new IPC({
		graphBots: new Map<string, any>([
			['RESTRICTED', fakeGraphBot('RESTRICTED', [fakeBranch('RESTRICTED', 'Main', ['fte'])])],
			['HIDDEN', fakeGraphBot('HIDDEN', [fakeBranch('HIDDEN', 'Main', 'none')])]
		]),
		VERSION_STRING: 'test'
	} as any)
	const allHidden = await restrictedOnly.handle({name: 'getBranches', args: [queryFor('')]})
	assert(branchesIn(allHidden).length === 0, 'the caller sees no branches')
	assert(overIPC(allHidden).data.filteredToNothing === true, 'filteredToNothing is set')
	const allHiddenView = Status.fromIPC(overIPC(allHidden), logger)
		.getForUser({user: 'test.user', displayName: 'Test User', tags: new Set<string>()})
	assert(allHiddenView.insufficientPrivelege === true,
		'a caller permitted none of several branches must be told so')

	// Writes are governed by the same rule. A caller who cannot see a branch must
	// not be able to pause it, retry it, or force its last CL.
	testName = 'node operations are refused on a branch the caller cannot see'
	const opIpc = new IPC(fakeRoboForOps())
	const pauseHidden = await opIpc.handle({name: 'doNodeOp',
		args: ['HIDDEN', 'Main', 'pause', {...queryFor('fte'), msg: 'stop'}]})
	assert(pauseHidden.statusCode === 404, `pausing a hidden bot returned ${pauseHidden.statusCode}`)
	assert(!pausedNodes.includes('HIDDEN:Main'), 'a refused pause must not reach the bot')

	const pauseRestricted = await opIpc.handle({name: 'doNodeOp',
		args: ['RESTRICTED', 'Main', 'pause', {...queryFor(''), msg: 'stop'}]})
	assert(pauseRestricted.statusCode === 404, 'a tagless caller cannot pause a restricted bot')
	assert(!pausedNodes.includes('RESTRICTED:Main'), 'a refused pause must not reach the bot')

	testName = 'the refusal does not confirm the bot exists'
	const unknownBot = await opIpc.handle({name: 'doNodeOp',
		args: ['NOSUCHBOT', 'Main', 'pause', {...queryFor('fte'), msg: 'stop'}]})
	// The messages differ only by the name the caller supplied, so the property is
	// that the hidden case uses the unknown-BOT wording rather than the
	// unknown-NODE wording: nothing in the reply reveals that HIDDEN exists.
	assert(unknownBot.statusCode === pauseHidden.statusCode, 'same status for hidden and absent')
	assert(pauseHidden.message === 'Could not find bot HIDDEN',
		`a hidden bot must answer as an absent bot, saw "${pauseHidden.message}"`)
	assert(!pauseHidden.message.includes('node'),
		'the refusal must not mention the node, which would confirm the bot resolved')

	// Probing a node name inside a bot the caller cannot see must not answer
	// 'Could not find node', which would confirm the bot itself resolved.
	const probeHidden = await opIpc.handle({name: 'doNodeOp',
		args: ['HIDDEN', 'NoSuchNode', 'pause', {...queryFor('fte'), msg: 'stop'}]})
	assert(probeHidden.message === 'Could not find bot HIDDEN',
		`probing a node inside a hidden bot must answer as an absent bot, saw "${probeHidden.message}"`)

	// A visible bot still says which half of the name was wrong.
	const probeVisible = await opIpc.handle({name: 'doNodeOp',
		args: ['RESTRICTED', 'NoSuchNode', 'pause', {...queryFor('fte'), msg: 'stop'}]})
	assert(probeVisible.message === 'Could not find node NoSuchNode',
		`a caller who can see the bot gets the useful error, saw "${probeVisible.message}"`)

	testName = 'permitted node operations still reach the bot'
	const pausePermitted = await opIpc.handle({name: 'doNodeOp',
		args: ['RESTRICTED', 'Main', 'pause', {...queryFor('fte'), msg: 'stop'}]})
	assert(pausePermitted.statusCode !== 404, `a permitted pause returned ${pausePermitted.statusCode}`)
	assert(pausedNodes.includes('RESTRICTED:Main'), 'a permitted pause reaches the bot')

	testName = 'edge operations are refused on a branch the caller cannot see'
	const edgeHidden = await opIpc.handle({name: 'doEdgeOp',
		args: ['HIDDEN', 'Main', 'Dev', 'pause', {...queryFor('fte'), msg: 'stop'}]})
	assert(edgeHidden.statusCode === 404, `an edge op on a hidden bot returned ${edgeHidden.statusCode}`)

	// Slack has no session and so sends 'who' with no tags. Filtering on the tags
	// in the query alone refuses every interactive Slack button on a branch with
	// the default ['fte'] visibility, so the tags are resolved from the cache the
	// approver filter already populates.
	testName = 'a Slack operation is filtered by cached tags, not refused outright'
	Session.cacheUserTags('slack.fte', new Set(['fte']))
	Session.cacheUserTags('slack.notfte', new Set(['wex']))

	const slackPermitted = await opIpc.handle({name: 'doNodeOp',
		args: ['RESTRICTED', 'Main', 'pause', {who: 'slack.fte', msg: 'stop'}]})
	assert(slackPermitted.statusCode !== 404,
		`a cached fte must keep its Slack buttons, saw ${slackPermitted.statusCode} ${slackPermitted.message}`)

	const slackRefused = await opIpc.handle({name: 'doNodeOp',
		args: ['RESTRICTED', 'Main', 'pause', {who: 'slack.notfte', msg: 'stop'}]})
	assert(slackRefused.statusCode === 404,
		`cached tags that do not grant the branch are refused, saw ${slackRefused.statusCode}`)

	const slackUncached = await opIpc.handle({name: 'doNodeOp',
		args: ['RESTRICTED', 'Main', 'pause', {who: 'slack.unknown', msg: 'stop'}]})
	assert(slackUncached.statusCode !== 404,
		'a user with no cached tags is not denied for never having loaded the web page')

	// The assertion above tests the query shape Slack happens to send today. This one
	// drives a real block_actions payload through the Slack dispatcher into IPC.handle,
	// so the next authorization rule added to doOperation cannot pass review while
	// silently breaking every button in the conflict notifications.
	testName = 'a Slack block_actions payload reaches the bot end to end'
	const slackCalls: OperationReturnType[] = []
	const slackContext: any = {
		sendMessage: async (msg: string, args?: any[]) => {
			const result = await opIpc.handle({name: msg, args})
			slackCalls.push(result)
			return result
		},
		botToken: undefined,
		slackDomain: 'test',
		logger
	}
	await dispatchSlackInteractivePayload({
		type: 'block_actions',
		user: {id: 'U123', name: 'slack.fte'},
		actions: [{
			action_id: 'acknowledge',
			value: JSON.stringify({bot: 'RESTRICTED', branch: 'Main', cl: 12345})
		}]
	} as any, slackContext)
	assert(slackCalls.length === 1, `the payload reached IPC once, saw ${slackCalls.length} call(s)`)
	assert(slackCalls.length === 1 && slackCalls[0].statusCode === 200,
		`a Slack acknowledge must succeed, saw ${slackCalls.length && slackCalls[0].statusCode} ` +
		`${slackCalls.length && slackCalls[0].message}`)
	assert(acknowledgedNodes.includes('RESTRICTED:Main'), 'and the acknowledge reaches the bot')

	// The persisted state is keyed by node, so it is filtered per node rather than
	// refused wholesale: a caller may legitimately see some of a bot's nodes.
	testName = 'persisted state is filtered per node'
	const persistIpc = new IPC(fakeRoboForPersistence())
	const mixedDump = await persistIpc.handle({name: 'getPersistence', args: ['MIXED', queryFor('')]})
	assert(mixedDump.statusCode === 200, `persistence status ${mixedDump.statusCode}`)
	assert(Object.keys(mixedDump.data).sort().join(',') === 'Open,version',
		`a tagless caller sees only the open node, saw [${Object.keys(mixedDump.data).sort()}]`)

	const mixedForFte = await persistIpc.handle({name: 'getPersistence', args: ['MIXED', queryFor('fte')]})
	assert(Object.keys(mixedForFte.data).sort().join(',') === 'Closed,Open,version',
		`an fte caller sees both nodes, saw [${Object.keys(mixedForFte.data).sort()}]`)

	testName = 'persisted state of a wholly hidden bot reads as an unknown bot'
	const hiddenDump = await persistIpc.handle({name: 'getPersistence', args: ['HIDDEN', queryFor('fte')]})
	assert(!hiddenDump.data, 'no data for a bot the caller cannot see')
	const absentDump = await persistIpc.handle({name: 'getPersistence', args: ['NOSUCHBOT', queryFor('fte')]})
	assert(hiddenDump.statusCode === absentDump.statusCode
		&& hiddenDump.message === `Unknown bot 'HIDDEN'`
		&& absentDump.message === `Unknown bot 'NOSUCHBOT'`,
		'a hidden bot and an absent bot answer with the same wording')

	testName = 'persistence requires an identity'
	const noIdDump = await persistIpc.handle({name: 'getPersistence', args: ['MIXED']})
	assert(noIdDump.statusCode === 400 && !noIdDump.data, 'no identity, no persisted state')

	testName = 'the second pass in the web layer changes nothing'
	// getForUser still runs on the REST path. Over an already-filtered status it
	// must be a no-op, or the two layers disagree.
	const fteView = Status.fromIPC(overIPC(fte), logger)
		.getForUser({user: 'test.user', displayName: 'Test User', tags: new Set(['fte'])})
	assert(fteView.branches.map(b => b.bot).sort().join(',') === 'MIXED,MIXED,PUBLIC,RESTRICTED',
		`the second pass must preserve the set, saw [${fteView.branches.map(b => b.bot)}]`)

	// The MCP tool advertises an operation list; doOperation implements one. Nothing
	// in either file references the other, so every advertised operation is driven
	// through IPC here: offering one the bot cannot run is a 404 the caller only
	// discovers at the moment they try it.
	testName = 'every operation the MCP tools offer is implemented by doOperation'
	for (const [table, message] of [[NODE_OP_REQUIRES, 'doNodeOp'], [EDGE_OP_REQUIRES, 'doEdgeOp']] as
		[{[op: string]: string[]}, string][]) {
		for (const operation of Object.keys(table)) {
			const query: {[key: string]: string} = {...queryFor('fte'), msg: 'why', reason: 'why', cl: '1'}
			const args = message === 'doNodeOp'
				? ['OPCHECK', 'Main', operation, query]
				: ['OPCHECK', 'Main', 'Dev', operation, query]
			let result: OperationReturnType
			try {
				result = await opIpc.handle({name: message, args})
			}
			catch (err) {
				// A throw here is this fixture missing a stub, not a defect in
				// doOperation. Reported rather than rethrown, or one missing stub
				// aborts every suite that runs after this one.
				assert(false, `${message} "${operation}" needs a stub in fakeOpBranch: ${err}`)
				continue
			}
			assert(!/Unrecognized node op/.test(result.message),
				`${message} "${operation}" is advertised but not implemented: ${result.message}`)
		}
	}

	testName = 'is_running does not confirm a bot the caller cannot see'
	const runIpc = new IPC(fakeRoboForRunning())
	const runHidden = await runIpc.handle({name: 'getIsRunning', args: ['HIDDEN', queryFor('fte')]})
	const runAbsent = await runIpc.handle({name: 'getIsRunning', args: ['NOSUCHBOT', queryFor('fte')]})
	assert(runHidden.statusCode === runAbsent.statusCode,
		`hidden and absent must share a status, saw ${runHidden.statusCode} vs ${runAbsent.statusCode}`)
	assert(!runHidden.data, 'a hidden bot reports no running state')
	const runVisible = await runIpc.handle({name: 'getIsRunning', args: ['PUBLIC', queryFor('')]})
	assert(runVisible.statusCode === 200 && runVisible.data === true, 'a visible bot reports its state')

	testName = 'is_running needs only one visible branch to answer'
	const runMixed = await runIpc.handle({name: 'getIsRunning', args: ['MIXED', queryFor('')]})
	assert(runMixed.statusCode === 200 && runMixed.data === true,
		`one visible branch is enough, saw ${runMixed.statusCode} ${runMixed.message}`)

	testName = 'is_running accepts a lowercase bot name'
	const runLower = await runIpc.handle({name: 'getIsRunning', args: ['public', queryFor('')]})
	assert(runLower.statusCode === 200,
		`a lowercase bot name must resolve, saw ${runLower.statusCode} ${runLower.message}`)

	testName = 'getWorkspaces refuses an unknown server rather than throwing'
	const badServer = await runIpc.handle({name: 'getWorkspaces', args: ['test.user', 'no-such-server']})
	assert(badServer.statusCode === 400, `an unknown serverId is a 400, saw ${badServer.statusCode}`)
	assert(/Invalid server/.test(badServer.message), `the message names the problem, saw "${badServer.message}"`)

	testName = 'getMcpMode answers over IPC'
	const savedArgs = RoboArgs.args
	try {
		RoboArgs.Init({vault: '/nonexistent-vault-for-tests', mcpMode: 'readOnly'} as any)
		const modeReply = await runIpc.handle({name: 'getMcpMode'})
		assert(modeReply.statusCode === 200, `getMcpMode status ${modeReply.statusCode}`)
		assert(modeReply.data === 'readOnly', `the live mode crosses IPC, saw ${modeReply.data}`)

		RoboArgs.Init({vault: '/nonexistent-vault-for-tests', mcpMode: 'full'} as any)
		assert((await runIpc.handle({name: 'getMcpMode'})).data === 'full', 'and tracks the deployed value')

		// An instance whose mcpMode never made it into args must serve nothing, not everything.
		RoboArgs.Init({vault: '/nonexistent-vault-for-tests'} as any)
		assert((await runIpc.handle({name: 'getMcpMode'})).data === 'off',
			'a missing mcpMode reads as off, not full')
	}
	finally {
		RoboArgs.Init(savedArgs)
	}

	// ---------------- visibility is bot-level only ----------------
	// The bot is the unit of access control. A node-level visibility used to override the
	// bot's, which let a node be MORE visible than its bot: the dashboard and node/edge
	// operations test branch.visibility, while trackchange and the graph page test the
	// bot's, so a widened node was operable through one and invisible through the other.
	// Rejected rather than clamped to the bot's value: an ignored setting reads as working.
	{
		// Deliberately NOT ['fte'], the schema default -- otherwise 'took the bot's value'
		// and 'hardcoded the default' produce the same answer and no test can tell them apart.
		const BOT_VIS = ['wex']

		const branchmap = (firstNode?: object, secondNode?: object) => JSON.stringify({
			visibility: BOT_VIS,
			branches: [
				{name: 'Main', rootPath: '//Test/Main/...', ...(firstNode || {})},
				{name: 'Release', rootPath: '//Test/Release/...', ...(secondNode || {})}
			]
		})

		const buildGraph = async (text: string) => {
			const parsed = await BranchDefs.parseAndValidate(logger, text)
			const graph = new BranchGraph('TESTBOT')
			graph.config = parsed.config
			graph._initFromBranchDefInternal(parsed.branchGraphDef)
			return {parsed, graph}
		}

		testName = 'visibility: setting it on a node is a validation error'
		// It is just an unknown node property now -- no special-cased message. Arrays as well
		// as keywords: ['fte'] is the spelling the README shows, so it is the likeliest thing
		// for someone to try to re-permit.
		for (const attempted of ['all', 'none', 'fte', ['fte'], ['wex'], []] as (string | string[])[]) {
			const parsed = await BranchDefs.parseAndValidate(logger, branchmap({visibility: attempted}))
			assert(parsed.validationErrors.some(e => e.includes("Unknown property 'visibility'") && e.includes('Main')),
				`visibility:${JSON.stringify(attempted)} on a node must be rejected, got ${JSON.stringify(parsed.validationErrors)}`)
			// A validationError is what stops the load; a warning would be silent, since only
			// the preview page reads validationWarnings.
			assert(!parsed.branchGraphDef,
				`visibility:${JSON.stringify(attempted)} must stop the branchmap loading`)
		}

		testName = 'visibility: a node after the first is checked too'
		const later = await BranchDefs.parseAndValidate(logger, branchmap(undefined, {visibility: 'all'}))
		assert(later.validationErrors.some(e => e.includes("Unknown property 'visibility'") && e.includes('Release')),
			`a later node must be checked, got ${JSON.stringify(later.validationErrors)}`)

		testName = 'visibility: a node that does not set it inherits the bot'
		const clean = await buildGraph(branchmap())
		assert(clean.parsed.validationErrors.length === 0,
			`a clean node must not error: ${clean.parsed.validationErrors.join('; ')}`)
		assert(clean.graph.branches.length === 2, `expected 2 branches, got ${clean.graph.branches.length}`)
		for (const branch of clean.graph.branches) {
			assert(JSON.stringify(branch.visibility) === JSON.stringify(BOT_VIS),
				`${branch.name} expected the bot value, got ${JSON.stringify(branch.visibility)}`)
		}

		testName = 'visibility: a bot that omits it gets the fail-closed default'
		// The bot value is now the only knob, so its default is the last line of defence.
		const noBotVis = await BranchDefs.parseAndValidate(logger,
			JSON.stringify({branches: [{name: 'Main', rootPath: '//Test/Main/...'}]}))
		const defaulted = new BranchGraph('TESTBOT')
		defaulted.config = noBotVis.config
		defaulted._initFromBranchDefInternal(noBotVis.branchGraphDef)
		assert(JSON.stringify(defaulted.branches[0].visibility) === JSON.stringify(['fte']),
			`expected the ['fte'] default, got ${JSON.stringify(defaulted.branches[0].visibility)}`)
		assert(!Status.includeBranch(defaulted.branches[0].visibility, new Set(), logger),
			'the default must not admit a caller with no tags')

		testName = 'visibility: branchgraph ignores a node value even if one reaches it'
		// Defence in depth. Config can no longer express this, so without building the def
		// directly nothing would cover the branchgraph half of the clamp.
		const sneaked = new BranchGraph('TESTBOT')
		sneaked.config = clean.parsed.config
		sneaked._initFromBranchDefInternal({
			branches: [{name: 'Main', rootPath: '//Test/Main/...', visibility: 'all'} as any]
		} as any)
		assert(JSON.stringify(sneaked.branches[0].visibility) === JSON.stringify(BOT_VIS),
			`branchgraph must use the bot value, got ${JSON.stringify(sneaked.branches[0].visibility)}`)
		assert(!Status.includeBranch(sneaked.branches[0].visibility, new Set(['fte']), logger),
			"a caller outside the bot's visibility must not reach a node that asked for 'all'")
	}

	// A Slack button or op link made before its conflict moved to another bot at a restart
	// (previousBot) still names the old bot, node and edge. It acts where the conflict is now.
	testName = 'a button for a conflict that moved bots acts where the conflict is now'
	{
		const calls: string[] = []
		const movedBot = (botname: string, visibility: string | string[], conflicts: any[], previousBot?: string) => {
			const node = (name: string, flowsTo: string[], previousNames: string[] = []) => {
				const branch: any = { ...fakeOpBranch(botname, name, visibility), upperName: name.toUpperCase(), flowsTo, aliases: [],
					config: { previousNames }, edgeProperties: new Map() }
				const controls = branch.bot.getIPCControls()
				controls.forceSetLastClWithContext = (cl: number) => { calls.push(`${botname}:${name} set_last_cl ${cl}`); return 1 }
				branch.bot.getImmediateEdge = (edge: string) => {
					calls.push(`${botname}:${name} edge ${edge.toUpperCase()}`)
					return { getIPCControls: () => controls }
				}
				return branch
			}
			const branches = [node('Main', ['FOO', 'REL']), node('Foo', []), node('Rel', [], ['OLDREL'])]
			const branchGraph = { botname, branches, config: { aliases: [], previousBot },
				getBranch: (n: string) => branches.find(b => b.upperName === n.toUpperCase()) }
			return { branchGraph, settings: { object: { version: '1', MAIN: { lastCl: 1, conflicts } } } }
		}
		const conflict = (cl: number, targetBranchName = 'FOO') => ({ cl, targetBranchName, kind: 'Merge conflict' })
		const bots = new Map<string, any>([
			['NEWBOT', movedBot('NEWBOT', ['fte'], [conflict(151), conflict(170), conflict(190, 'REL')], 'OldBot')],
			['SECRETBOT', movedBot('SECRETBOT', 'none', [conflict(152), conflict(170)], 'OldBot')],
			['KEPTBOT', movedBot('KEPTBOT', ['fte'], [conflict(153)])],
			['TWINA', movedBot('TWINA', ['fte'], [conflict(180)], 'OldBot')],
			['TWINB', movedBot('TWINB', ['fte'], [conflict(180)], 'OldBot')],
			// shares a cl with a moved conflict but declares no move: never a match
			['STRANGER', movedBot('STRANGER', ['fte'], [conflict(155)])],
			// old bots still loaded: OLDA kept Main but gave its edge to FOO away (and kept a
			// leftover copy of the conflict), OLDB gave Main away, HIDDENOLD the caller cannot see
			['OLDA', movedBot('OLDA', ['fte'], [conflict(161)])],
			['NEWA', movedBot('NEWA', ['fte'], [conflict(161)], 'OLDA')],
			['OLDB', movedBot('OLDB', ['fte'], [])],
			['NEWB', movedBot('NEWB', ['fte'], [conflict(162)], 'OLDB')],
			['HIDDENOLD', movedBot('HIDDENOLD', 'none', [conflict(163)])],
			['NEWH', movedBot('NEWH', ['fte'], [conflict(163)], 'HIDDENOLD')],
			['HIDDENKEEPS', movedBot('HIDDENKEEPS', 'none', [conflict(164)])],
		])
		bots.get('OLDA').branchGraph.branches[0].flowsTo = ['REL']
		bots.get('OLDB').branchGraph.branches.splice(0, 1)
		bots.get('STRANGER').settings.object.MAIN.conflicts.push(conflict(164))
		const movedIpc = new IPC({
			getBranchGraph: (name: string) => bots.get(name.toUpperCase())?.branchGraph || null,
			graphBots: bots,
			VERSION_STRING: 'test'
		} as any)
		const ack = (bot: string, cl: number, target = 'Foo') => movedIpc.handle({name: 'doNodeOp',
			args: [bot, 'Main', 'acknowledge', {...queryFor('fte'), cl: String(cl), target}]})

		acknowledgedNodes.length = 0
		const moved = await ack('OLDBOT', 151)
		assert(moved.statusCode !== 404 && acknowledgedNodes.includes('NEWBOT:Main'),
			`the old bot is gone, so the button reaches the conflict in NEWBOT (got ${moved.statusCode} ${moved.message})`)

		acknowledgedNodes.length = 0
		const hidden = await ack('OLDBOT', 152)
		assert(hidden.statusCode === 404 && hidden.message === 'Could not find bot OLDBOT' && acknowledgedNodes.length === 0,
			'a conflict now in a bot the caller cannot see answers as an unknown bot')

		acknowledgedNodes.length = 0
		await ack('OLDBOT', 170)
		assert(acknowledgedNodes.join() === 'NEWBOT:Main', 'a match the caller cannot see does not count against the one it can')

		acknowledgedNodes.length = 0
		const twins = await ack('OLDBOT', 180)
		assert(twins.statusCode === 404 && acknowledgedNodes.length === 0, 'two visible matches: no guess')

		acknowledgedNodes.length = 0
		const stranger = await ack('OLDBOT', 155)
		assert(stranger.statusCode === 404 && acknowledgedNodes.length === 0,
			'a conflict that only shares the cl, in a bot that took nothing from the old one, is not this one')

		acknowledgedNodes.length = 0
		await ack('KEPTBOT', 151)
		assert(acknowledgedNodes.join() === 'KEPTBOT:Main', 'a node that has the named edge is never sent elsewhere')

		acknowledgedNodes.length = 0
		await ack('OLDA', 161)
		assert(acknowledgedNodes.join() === 'NEWA:Main',
			'an old bot still loaded whose node lost the edge sends it on, its own leftover copy aside')

		acknowledgedNodes.length = 0
		await movedIpc.handle({name: 'doNodeOp', args: ['OLDB', 'Main', 'acknowledge', {...queryFor('fte'), cl: '162'}]})
		assert(acknowledgedNodes.join() === 'NEWB:Main', 'so does one that lost the node')

		acknowledgedNodes.length = 0
		await ack('HIDDENOLD', 163)
		assert(acknowledgedNodes.join() === 'NEWH:Main',
			'a loaded bot the caller cannot see is treated like one that is not there, so it cannot be probed')

		acknowledgedNodes.length = 0
		const keeps = await movedIpc.handle({name: 'doNodeOp', args: ['HIDDENKEEPS', 'Main', 'acknowledge', {...queryFor('fte'), cl: '164'}]})
		assert(keeps.statusCode === 404 && acknowledgedNodes.length === 0,
			'a hidden bot\'s button never lands on a visible bot that merely has a conflict at the same cl')

		acknowledgedNodes.length = 0
		const resolved = await ack('OLDBOT', 999)
		assert(resolved.statusCode === 404 && acknowledgedNodes.length === 0, 'a conflict that is nowhere is not found')

		calls.length = 0
		await movedIpc.handle({name: 'doEdgeOp', args: ['OLDBOT', 'Main', 'OldRel', 'set_last_cl',
			{...queryFor('fte'), cl: '190', isSkip: 'true', reason: 'skip'}]})
		assert(calls.join() === 'NEWBOT:Main edge REL,NEWBOT:Main set_last_cl 190',
			`a skip reaches the moved edge under its new name, got ${calls.join()}`)

		calls.length = 0
		const notSkip = await movedIpc.handle({name: 'doEdgeOp', args: ['OLDBOT', 'Main', 'Foo', 'set_last_cl',
			{...queryFor('fte'), cl: '151', reason: 'move'}]})
		assert(notSkip.statusCode === 404 && calls.length === 0, 'a plain set_last_cl is not a conflict operation: never redirected')

		calls.length = 0
		await movedIpc.handle({name: 'doEdgeOp', args: ['KEPTBOT', 'Main', 'Foo', 'set_last_cl',
			{...queryFor('fte'), cl: '151', isSkip: 'true', reason: 'skip'}]})
		assert(calls.join() === 'KEPTBOT:Main edge FOO,KEPTBOT:Main set_last_cl 151',
			'a skip on an edge that exists stays there, even if another bot has a conflict at that cl')
	}
	if (fails === 0) {
		logger.info(`IPC visibility tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`IPC visibility tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
