// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Unit tests for the cross-bot state move: applyBotMigration (what moves), planFromBranchGraph
// (what a branch graph claims), pendingBotMigrations (the reload dry run), claimsOn
// (claims another bot's branchmap makes) and previousBot validation. Graphs are built from
// real branchmap text so aliases and edge properties behave as in production.

import { ContextualLogger } from '../common/logger'
import {
	applyBotMigration, BotMigrationPlan, claimsOn, EdgeMove, FAILED_MOVE_PAUSE_OWNER, MigrationBot, NodeMove,
	pendingBotMigrations, planFromBranchGraph, runStartupMovesInMemory, unloadedSourcesOf
} from './bot-migration'
import { BranchDefs } from './branchdefs'
import { BranchGraph } from './branchgraph'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

function edgeMove(sourceBot: string, node: string, target: string,
	nodeCandidates?: string[], targetCandidates?: string[]): EdgeMove {
	return { sourceBot, node, target, nodeCandidates: nodeCandidates || [node], targetCandidates: targetCandidates || [target] }
}

function nodeMove(sourceBot: string, node: string, nodeCandidates?: string[]): NodeMove {
	return { sourceBot, node, nodeCandidates: nodeCandidates || [node] }
}

function plan(destBot: string, nodeMoves: NodeMove[], edgeMoves: EdgeMove[]): BotMigrationPlan {
	return { destBot, nodeMoves, edgeMoves }
}

type TestNode = {
	name: string
	flowsTo?: string[]
	previousBot?: any
	previousNames?: string[]
	aliases?: string[]
}

type Extra = { aliases?: string[], edges?: any[], previousBot?: string }

/** Parse branchmap text built from `nodes` the way the service does. */
async function parse(logger: ContextualLogger, nodes: TestNode[], extra: Extra = {}) {
	return BranchDefs.parseAndValidate(logger, branchmapText(nodes, extra))
}

function branchmapText(nodes: TestNode[], extra: Extra = {}) {
	return JSON.stringify({
		previousBot: extra.previousBot,
		aliases: extra.aliases || [],
		branches: nodes.map(node => ({ rootPath: `//Test/${node.name}/...`, ...node })),
		edges: extra.edges || []
	})
}

async function realGraph(logger: ContextualLogger, botname: string, nodes: TestNode[], extra: Extra = {}) {
	const parsed = await parse(logger, nodes, extra)
	if (!parsed.branchGraphDef) {
		throw new Error(`test branchmap for ${botname} did not validate: ${parsed.validationErrors.join('; ')}`)
	}
	const graph = new BranchGraph(botname)
	graph.config = parsed.config
	graph._initFromBranchDefInternal(parsed.branchGraphDef)
	return graph
}

function migrationBot(graph: BranchGraph, object: any): MigrationBot {
	return { settings: { object } as any, branchGraph: graph }
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('BotMigration')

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

	// ---- the common case: one edge hands over, node stays in both bots ----
	testName = 'edge moves with its conflicts'
	{
		const source: any = { MAIN: { lastCl: 200, edges: { FOO: { lastCl: 150 }, BAR: { lastCl: 190 } },
			conflicts: [
				{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 151, sourceCl: 140, kind: 'Merge conflict' },
				{ blockedBranchName: 'MAIN', targetBranchName: 'BAR', cl: 191, sourceCl: 191, kind: 'Merge conflict' }
			] } }
		const dest: any = {}
		const outcome = applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', source]]))
		assert(dest.MAIN.edges.FOO.lastCl === 150, 'edge state lands in the destination')
		assert(source.MAIN.edges.FOO === undefined && source.MAIN.edges.BAR.lastCl === 190,
			'it is gone from the source, and the edge that stays is untouched')
		assert(dest.MAIN.conflicts.length === 1 && dest.MAIN.conflicts[0].targetBranchName === 'FOO'
			&& source.MAIN.conflicts.length === 1, 'only the moved edge\'s conflict moves')
		const slack = outcome.slackMoves
		assert(slack.length === 1 && slack[0].oldBranchName === 'FOO' && slack[0].cls.join() === '151',
			'Slack messages are keyed by the conflict cl, not sourceCl')
		assert(dest.MAIN.lastCl === undefined, 'no node lastCl is invented')
		assert(outcome.changes.length === 1 && outcome.changedSourceNodes.get('BOTA')![0] === 'MAIN',
			'the move is listed, and the old record is re-saved')
	}

	testName = 'node move takes the node record and its node-level conflicts'
	{
		const source: any = { FOO: { lastCl: 500, deferredCl: 7, edges: { BAR: { lastCl: 480 } }, conflicts: [
			{ blockedBranchName: 'FOO', cl: 501, kind: 'Syntax error' },
			{ blockedBranchName: 'FOO', targetBranchName: 'BAR', cl: 502, kind: 'Merge conflict' }] } }
		const dest: any = {}
		const outcome = applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'FOO')], []), dest, new Map([['BOTA', source]]))
		assert(dest.FOO.lastCl === 500 && dest.FOO.deferredCl === 7, 'node fields move')
		assert(dest.FOO.conflicts.length === 1 && dest.FOO.conflicts[0].cl === 501, 'only the node-level conflict moves')
		assert(dest.FOO.edges === undefined && source.FOO.edges.BAR.lastCl === 480, 'edges move only by their own claims')
		assert(source.FOO.conflicts.length === 1 && source.FOO.conflicts[0].cl === 502, 'the node-level conflict left the old bot')
		assert(outcome.slackMoves.length === 1 && outcome.slackMoves[0].oldBranchName === 'SYNTAX ERROR',
			'node-level Slack messages are keyed by failure kind')
	}

	testName = 'nothing is taken that the destination already has'
	{
		const source: any = { MAIN: { lastCl: 100, edges: { FOO: { lastCl: 450 } } } }
		const dest: any = { MAIN: { lastCl: 400, edges: { FOO: { lastCl: 420 } } } }
		const outcome = applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'MAIN')], [edgeMove('BOTA', 'MAIN', 'FOO')]),
			dest, new Map([['BOTA', source]]))
		assert(dest.MAIN.lastCl === 400 && dest.MAIN.edges.FOO.lastCl === 420, 'live destination state is kept')
		assert(source.MAIN.lastCl === 100 && source.MAIN.edges.FOO.lastCl === 450,
			'and the source is left alone, including an edge copy that has moved on past the destination\'s')
		assert(outcome.changes.length === 0 && outcome.tidied.length === 0 && outcome.changedDestNodes.length === 0,
			'so running it again changes nothing')
	}

	testName = 'an interrupted move\'s leftover edge copy is removed from the old bot'
	{
		// the crash came after the new bot's records were written, before the old bot's were trimmed
		const source: any = { MAIN: { lastCl: 300, edges: { FOO: { lastCl: 150 }, BAR: { lastCl: 190 } }, conflicts: [
			{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 151, kind: 'Merge conflict' },
			{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 160, kind: 'Merge conflict' },
			{ blockedBranchName: 'MAIN', targetBranchName: 'BAR', cl: 191, kind: 'Merge conflict' }] } }
		const dest: any = { MAIN: { edges: { NEWFOO: { lastCl: 150 } }, conflicts: [
			{ blockedBranchName: 'MAIN', targetBranchName: 'NEWFOO', cl: 151, kind: 'Merge conflict' }] } }
		const outcome = applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'NEWFOO', ['MAIN'], ['NEWFOO', 'FOO'])]),
			dest, new Map([['BOTA', source]]))
		assert(source.MAIN.edges.FOO === undefined && source.MAIN.edges.BAR.lastCl === 190, 'the copy goes, the other edge stays')
		assert(source.MAIN.conflicts.map((c: any) => c.cl).join() === '160,191',
			'conflicts the new bot has go; one it does not have is not dropped')
		assert(dest.MAIN.edges.NEWFOO.lastCl === 150 && dest.MAIN.conflicts.length === 1, 'the new bot is untouched')
		assert(outcome.slackMoves.length === 1 && outcome.slackMoves[0].oldBranchName === 'FOO'
			&& outcome.slackMoves[0].newBranchName === 'NEWFOO' && outcome.slackMoves[0].cls.join() === '151',
			'its Slack thread is re-pointed')
		assert(outcome.changes.length === 0 && outcome.tidied.length === 1 && outcome.changedDestNodes.length === 0
			&& outcome.changedSourceNodes.get('BOTA')![0] === 'MAIN', 'listed as tidying, not as a move a reload waits for')
	}

	testName = 'a source edge holding only a pause moves'
	{
		const pause = { manual_pause: { type: 'manual-lock', owner: 'someone', startedAt: new Date(0), message: 'hold' } }
		const source: any = { MAIN: { lastCl: 200, edges: { FOO: { pause } } } }
		const dest: any = {}
		applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', source]]))
		assert(dest.MAIN.edges.FOO.pause.manual_pause.owner === 'someone' && dest.MAIN.edges.FOO.lastCl === 200,
			'the pause is kept, and the edge starts from the old node\'s lastCl')
	}

	testName = 'a failed move\'s placeholder is overwritten by the retry'
	{
		const placeholder = () => ({ lastCl: 9999, pause: { manual_pause: { type: 'manual-lock', owner: FAILED_MOVE_PAUSE_OWNER,
			startedAt: new Date(0), message: 'm' } } })
		const source: any = { FOO: { lastCl: 500, edges: { BAR: { lastCl: 480 } } } }
		const dest: any = { FOO: { ...placeholder(), edges: { BAR: placeholder() } } }
		const outcome = applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'FOO')], [edgeMove('BOTA', 'FOO', 'BAR')]),
			dest, new Map([['BOTA', source]]))
		assert(dest.FOO.lastCl === 500 && dest.FOO.pause === undefined, 'the node gets the old state, without the pause')
		assert(dest.FOO.edges.BAR.lastCl === 480 && dest.FOO.edges.BAR.pause === undefined, 'so does the edge')
		assert(outcome.changes.length === 2, 'both listed')

		const unpaused: any = { FOO: { lastCl: 9999, edges: { BAR: { lastCl: 9999 } } } }
		const again = applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'FOO')], [edgeMove('BOTA', 'FOO', 'BAR')]),
			unpaused, new Map([['BOTA', { FOO: { lastCl: 500, edges: { BAR: { lastCl: 480 } } } }]]))
		assert(again.changes.length === 0 && unpaused.FOO.lastCl === 9999, 'once unpaused, it is the new bot\'s own state')
	}

	testName = 'the retry lifts a failed move\'s pause when the old bot has nothing for it'
	{
		const placeholder = () => ({ lastCl: 9999, pause: { manual_pause: { type: 'manual-lock', owner: FAILED_MOVE_PAUSE_OWNER,
			startedAt: new Date(0), message: 'm' } } })
		const dest: any = { NEW: { ...placeholder(), edges: { MAIN: placeholder() } } }
		const outcome = applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'NEW')], [edgeMove('BOTA', 'NEW', 'MAIN')]),
			dest, new Map([['BOTA', { OTHER: { lastCl: 1 } }]]))
		assert(!dest.NEW.pause.manual_pause && dest.NEW.lastCl === 9999 && !dest.NEW.edges.MAIN.pause.manual_pause,
			'a brand-new node and edge start like any new one')
		assert(outcome.changes.length === 0 && outcome.tidied.length === 2 && outcome.changedDestNodes.join() === 'NEW',
			'written, but not a move a reload waits for')
		const unreadable: any = { NEW: placeholder() }
		applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'NEW')], []), unreadable, new Map([['BOTA', null]]))
		assert(!!unreadable.NEW.pause, 'kept while the old bot cannot be read')
	}

	testName = 'an unpaused failed-move edge is the new bot\'s own'
	{
		// unpausing leaves just an empty pause record if the edge has processed nothing since
		const dest: any = { MAIN: { lastCl: 50, edges: { FOO: { pause: { manual_pause: null, blockage: null } } } } }
		const outcome = applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest,
			new Map([['BOTA', { MAIN: { lastCl: 10, edges: { FOO: { lastCl: 9 } } } }]]))
		assert(outcome.changes.length === 0 && dest.MAIN.edges.FOO.lastCl === undefined, 'nothing is moved over it')
	}

	testName = 'a node move leaves queued items to the edge moves, which rename them'
	{
		const source: any = { FOO: { lastCl: 500, edges: { OLDBAR: { lastCl: 480 } },
			queuedCls: [{ cl: 3, who: 'a', timestamp: 0, targetBranchName: 'OLDBAR' }], edgesQueuedToUnblock: ['OLDBAR'] } }
		const dest: any = {}
		applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'FOO')], [edgeMove('BOTA', 'FOO', 'BAR', ['FOO'], ['BAR', 'OLDBAR'])]),
			dest, new Map([['BOTA', source]]))
		assert(dest.FOO.queuedCls.length === 1 && dest.FOO.queuedCls[0].targetBranchName === 'BAR'
			&& dest.FOO.edgesQueuedToUnblock.join() === 'BAR', 'named for the new bot\'s target')
		assert(source.FOO === undefined, 'nothing left behind')
	}

	testName = 'an interrupted move\'s copy of an edge that never had a lastCl is tidied too'
	{
		const pause = { manual_pause: { type: 'manual-lock', owner: 'someone', startedAt: new Date(0), message: 'hold' } }
		const original = () => ({ MAIN: { lastCl: 300, edges: { FOO: { pause } },
			conflicts: [{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 151 }] } })
		const dest: any = {}
		applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', original()]]))
		// the crash: the new bot's record was written, the old one never trimmed
		const leftover: any = original()
		const outcome = applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', leftover]]))
		assert(outcome.tidied.length === 1 && leftover.MAIN.edges.FOO === undefined && leftover.MAIN.conflicts.length === 0,
			'it goes by its node\'s lastCl')
	}

	testName = 'conflicts raised on a failed move\'s placeholder edge go when it is moved over'
	{
		const placeholderEdge = { lastCl: 9999, pause: { manual_pause: { type: 'manual-lock', owner: FAILED_MOVE_PAUSE_OWNER,
			startedAt: new Date(0), message: 'm' } } }
		const dest: any = { MAIN: { lastCl: 400, edges: { FOO: placeholderEdge },
			conflicts: [{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 9000 }, { blockedBranchName: 'MAIN', targetBranchName: 'BAR', cl: 9001 }] } }
		applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', { MAIN: { lastCl: 300,
			edges: { FOO: { lastCl: 290 } }, conflicts: [{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 291 }] } }]]))
		assert(dest.MAIN.conflicts.map((c: any) => c.cl).join() === '9001,291', 'the moved conflicts replace them; other edges keep theirs')
	}

	testName = 'a whole-node reconsider moves with the node'
	{
		const source: any = { FOO: { lastCl: 500, queuedCls: [{ cl: 4, who: 'a', timestamp: 0 }, { cl: 5, who: 'b', timestamp: 0, targetBranchName: 'KEEP' }] } }
		const dest: any = {}
		applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'FOO')], []), dest, new Map([['BOTA', source]]))
		assert(dest.FOO.queuedCls.map((q: any) => q.cl).join() === '4', 'the untargeted one goes')
		assert(source.FOO.queuedCls.map((q: any) => q.cl).join() === '5', 'one for an edge not moving stays')
	}

	testName = 'moving over a placeholder node lets its placeholder edges start from the moved lastCl'
	{
		const mark = () => ({ manual_pause: { type: 'manual-lock', owner: FAILED_MOVE_PAUSE_OWNER, startedAt: new Date(0), message: 'm' } })
		// the failed startup: the node had no lastCl, so its edges started from head
		const dest: any = { FOO: { lastCl: 9999, pause: mark(), edges: { NEWT: { lastCl: 9999, pause: mark() } } } }
		applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'FOO')], [edgeMove('BOTA', 'FOO', 'NEWT')]), dest,
			new Map([['BOTA', { FOO: { lastCl: 500 } }]]))
		assert(dest.FOO.lastCl === 500 && dest.FOO.edges.NEWT.lastCl === undefined && !dest.FOO.edges.NEWT.pause.manual_pause,
			'the edge the old bot never had starts from the node, as on a clean move')
	}

	testName = 'lifting a failed move\'s pause keeps a blockage raised meanwhile'
	{
		const blockage = { change: { cl: 9000 }, failure: { kind: 'Merge conflict' } }
		const dest: any = { MAIN: { lastCl: 400, edges: { FOO: { lastCl: 390, pause: { blockage, manual_pause: { type: 'manual-lock',
			owner: FAILED_MOVE_PAUSE_OWNER, startedAt: new Date(0), message: 'm' } } } } } }
		applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', {}]]))
		assert(dest.MAIN.edges.FOO.pause.blockage === blockage && !dest.MAIN.edges.FOO.pause.manual_pause, 'only the pause goes')
	}

	testName = 'an edge whose target the new bot renamed takes the new name everywhere'
	{
		const source: any = { MAIN: { lastCl: 200, edges: { FOO: { lastCl: 150 } },
			conflicts: [{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 151, kind: 'Merge conflict' }] } }
		const dest: any = {}
		const outcome = applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'NEWFOO', ['MAIN'], ['NEWFOO', 'FOO'])]),
			dest, new Map([['BOTA', source]]))
		assert(dest.MAIN.edges.NEWFOO.lastCl === 150 && dest.MAIN.conflicts[0].targetBranchName === 'NEWFOO'
			&& dest.MAIN.conflicts[0].blockedBranchName === 'MAIN', 'record and conflict')
		assert(outcome.slackMoves.length === 1 && outcome.slackMoves[0].oldBranchName === 'FOO'
			&& outcome.slackMoves[0].newBranchName === 'NEWFOO', 'and its Slack thread')
	}

	testName = 'an edge with no lastCl starts from its old node\'s'
	{
		const source: any = { MAIN: { lastCl: 300, edges: { FOO: { gate: { current: 1 } } } } }
		const dest: any = {}
		applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', source]]))
		assert(dest.MAIN.edges.FOO.lastCl === 300, 'not from head, which would skip changes')
	}

	testName = 'queued reconsiders and unblocks go with their edge'
	{
		const source: any = { MAIN: { lastCl: 300, edges: { FOO: { lastCl: 290 }, BAR: { lastCl: 295 } },
			queuedCls: [{ cl: 1, who: 'a', timestamp: 0, targetBranchName: 'Foo' }, { cl: 2, who: 'b', timestamp: 0, targetBranchName: 'BAR' }],
			edgesQueuedToUnblock: ['FOO', 'BAR'] } }
		const dest: any = {}
		applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), dest, new Map([['BOTA', source]]))
		assert(dest.MAIN.queuedCls.length === 1 && dest.MAIN.queuedCls[0].cl === 1 && dest.MAIN.queuedCls[0].targetBranchName === 'FOO',
			'the reconsider for the moved edge moves, named for the destination')
		assert(source.MAIN.queuedCls.length === 1 && source.MAIN.queuedCls[0].cl === 2, 'the other stays')
		assert(dest.MAIN.edgesQueuedToUnblock.join() === 'FOO' && source.MAIN.edgesQueuedToUnblock.join() === 'BAR',
			'queued unblocks split the same way')
	}

	testName = 'an emptied source record is removed'
	{
		const source: any = { MAIN: { edges: { FOO: { lastCl: 150 } }, conflicts: [] } }
		const outcome = applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), {}, new Map([['BOTA', source]]))
		assert(source.MAIN === undefined && outcome.removedSourceNodes.get('BOTA')![0] === 'MAIN', 'dropped and reported')
	}

	testName = 'a renamed node is found under its old name, and its conflicts take the new name'
	{
		const source: any = { OLDFOO: { lastCl: 500, conflicts: [{ blockedBranchName: 'OLDFOO', cl: 501, kind: 'Syntax error' }] } }
		const dest: any = {}
		applyBotMigration(plan('BOTB', [nodeMove('BOTA', 'FOO', ['FOO', 'OLDFOO'])], []), dest, new Map([['BOTA', source]]))
		assert(dest.FOO.lastCl === 500 && dest.FOO.conflicts[0].blockedBranchName === 'FOO', 'moved and renamed')
	}

	testName = 'an unreadable source moves nothing and says so'
	{
		const outcome = applyBotMigration(plan('BOTB', [], [edgeMove('BOTA', 'MAIN', 'FOO')]), {}, new Map([['BOTA', null]]))
		assert(outcome.unreadable.join() === 'BOTA' && outcome.changes.length === 0, 'reported, not guessed')
	}

	// ---- what a branch graph claims ----
	testName = 'node-level previousBot claims the node and every edge touching it'
	{
		const graph = await realGraph(logger, 'NEWBOT', [
			{ name: 'Main', flowsTo: ['Leaf'] }, { name: 'Leaf', flowsTo: ['Main'], previousBot: 'OldBot' }])
		const claimed = planFromBranchGraph(graph)
		assert(claimed.nodeMoves.map(move => move.node).join() === 'LEAF', 'the node')
		assert(claimed.edgeMoves.map(move => `${move.node}->${move.target}`).sort().join() === 'LEAF->MAIN,MAIN->LEAF',
			'and its edges in both directions')
	}

	testName = 'an edge between two nodes both bots keep needs its own previousBot'
	{
		const graph = await realGraph(logger, 'NEWBOT', [{ name: 'Main', flowsTo: ['Rel'] }, { name: 'Rel' }],
			{ edges: [{ from: 'Main', to: 'Rel', previousBot: 'OldBot' }] })
		const claimed = planFromBranchGraph(graph)
		assert(claimed.nodeMoves.length === 0 && claimed.edgeMoves.length === 1 && claimed.edgeMoves[0].sourceBot === 'OLDBOT',
			'just the edge')
	}

	testName = 'an edge goes by its own previousBot, else its source node\'s, else its target\'s'
	{
		const graph = await realGraph(logger, 'NEWBOT', [
			{ name: 'A', flowsTo: ['B', 'C'], previousBot: 'BotOne' }, { name: 'B', previousBot: 'BotTwo' }, { name: 'C', flowsTo: ['B'] }],
			{ edges: [{ from: 'A', to: 'C', previousBot: 'BotThree' }] })
		const from = (node: string, target: string) =>
			planFromBranchGraph(graph).edgeMoves.find(move => move.node === node && move.target === target)?.sourceBot
		assert(from('A', 'C') === 'BOTTHREE', 'edge-level first')
		assert(from('A', 'B') === 'BOTONE', 'then the source node')
		assert(from('C', 'B') === 'BOTTWO', 'then the target node')
	}

	testName = 'bot-level previousBot is every node\'s default'
	{
		const graph = await realGraph(logger, 'NEWBOT', [{ name: 'Main', flowsTo: ['Leaf'] }, { name: 'Leaf', previousBot: 'Other' }],
			{ previousBot: 'OldBot' })
		const claimed = planFromBranchGraph(graph)
		assert(claimed.nodeMoves.find(move => move.node === 'MAIN')?.sourceBot === 'OLDBOT', 'nodes inherit it')
		assert(claimed.nodeMoves.find(move => move.node === 'LEAF')?.sourceBot === 'OTHER', 'a node\'s own wins')
	}

	testName = 'a node\'s own previousBot beats the bot level, for edges into it too'
	{
		const graph = await realGraph(logger, 'NEWBOT', [{ name: 'Main', flowsTo: ['X'] }, { name: 'X', previousBot: 'ThirdBot' }],
			{ previousBot: 'OldBot' })
		const claimed = planFromBranchGraph(graph)
		assert(claimed.edgeMoves.find(move => move.node === 'MAIN' && move.target === 'X')?.sourceBot === 'THIRDBOT',
			'the edge into X comes from where X comes from')
		assert(claimed.nodeMoves.find(move => move.node === 'MAIN')?.sourceBot === 'OLDBOT', 'Main still takes the bot level')
	}

	testName = 'a rename can keep the old name as an alias'
	{
		const graph = await realGraph(logger, 'NEWBOT', [{ name: 'Main' }], { previousBot: 'OldBot', aliases: ['OldBot'] })
		assert(planFromBranchGraph(graph).nodeMoves[0]?.sourceBot === 'OLDBOT', 'the bot-level previousBot still names the old bot')
		const self = await realGraph(logger, 'NEWBOT', [{ name: 'Main', previousBot: 'Me' }], { aliases: ['Me'] })
		assert(planFromBranchGraph(self).nodeMoves.length === 0, 'a node-level claim on this bot itself is ignored')
	}

	testName = 'a rename that keeps the old name as an alias reads the old bot\'s records'
	{
		const renamed = migrationBot(await realGraph(logger, 'NEWBOT', [{ name: 'Main', flowsTo: ['Rel'] }, { name: 'Rel' }],
			{ previousBot: 'OldBot', aliases: ['OldBot'] }), {})
		assert([...unloadedSourcesOf([renamed], [renamed])].join() === 'OLDBOT', 'the old bot is read from the database')
		const oldRecords: any = { MAIN: { lastCl: 70, edges: { REL: { lastCl: 65 } } } }
		const outcomes = runStartupMovesInMemory([renamed], new Map([['OLDBOT', { object: oldRecords } as any]]))
		assert(renamed.settings.object.MAIN?.lastCl === 70 && renamed.settings.object.MAIN.edges.REL.lastCl === 65,
			'and its state moves')
		assert(outcomes.get('NEWBOT')!.unreadable.length === 0 && oldRecords.MAIN === undefined, 'leaving nothing behind')
	}

	testName = 'a bot naming itself as previousBot claims nothing'
	{
		const graph = await realGraph(logger, 'NEWBOT', [{ name: 'Main', flowsTo: ['X'] }, { name: 'X' }], { previousBot: 'NewBot' })
		const claimed = planFromBranchGraph(graph)
		assert(claimed.nodeMoves.length === 0 && claimed.edgeMoves.length === 0, 'no claims on itself')
	}

	testName = 'one bot split into two in one startup'
	{
		const old = migrationBot(await realGraph(logger, 'OLDBOT', [{ name: 'Main' }]), {
			MAIN: { lastCl: 100, edges: { X: { lastCl: 90 }, Y: { lastCl: 95 } }, conflicts: [
				{ blockedBranchName: 'MAIN', targetBranchName: 'X', cl: 91 }, { blockedBranchName: 'MAIN', targetBranchName: 'Y', cl: 96 }] } })
		const toX = migrationBot(await realGraph(logger, 'XBOT', [{ name: 'Main', flowsTo: ['X'] }, { name: 'X' }],
			{ edges: [{ from: 'Main', to: 'X', previousBot: 'OldBot' }] }), {})
		const toY = migrationBot(await realGraph(logger, 'YBOT', [{ name: 'Main', flowsTo: ['Y'] }, { name: 'Y' }],
			{ edges: [{ from: 'Main', to: 'Y', previousBot: 'OldBot' }] }), {})
		runStartupMovesInMemory([old, toX, toY], new Map())
		const oldMain = old.settings.object.MAIN
		assert(toX.settings.object.MAIN.edges.X.lastCl === 90 && toY.settings.object.MAIN.edges.Y.lastCl === 95, 'each took its edge')
		assert(!oldMain.edges.X && !oldMain.edges.Y && oldMain.conflicts.length === 0 && oldMain.lastCl === 100,
			'the old bot keeps neither, nor their conflicts, and keeps its node')
		const again = runStartupMovesInMemory([old, toX, toY], new Map())
		assert([...again.values()].every(outcome => outcome.changes.length === 0), 'a further restart changes nothing')
	}

	testName = 'the old record is found under the old bot\'s own name for the node'
	{
		const old = migrationBot(await realGraph(logger, 'OLDBOT', [{ name: 'Release', aliases: ['Rel'] }]),
			{ RELEASE: { lastCl: 77 } })
		const dest = migrationBot(await realGraph(logger, 'NEWBOT', [{ name: 'Rel', previousBot: 'OldBot' }]), {})
		assert(pendingBotMigrations(dest, [old]).length === 1, 'a reload would wait for it')
		runStartupMovesInMemory([old, dest], new Map())
		assert(dest.settings.object.REL?.lastCl === 77 && old.settings.object.RELEASE === undefined, 'and a restart moves it')
	}

	// ---- the reload dry run ----
	testName = 'reload dry run'
	{
		const oldBot = migrationBot(await realGraph(logger, 'OLDBOT', [{ name: 'Main' }]),
			{ LEAF: { lastCl: 50, edges: { MAIN: { lastCl: 45 } } } })
		const destObject: any = {}
		const dest = migrationBot(await realGraph(logger, 'NEWBOT', [
			{ name: 'Main' }, { name: 'Leaf', flowsTo: ['Main'], previousBot: 'OldBot' }]), destObject)
		const before = pendingBotMigrations(dest, [oldBot])
		assert(before.length === 2, `a restart would move the node and its edge, got: ${before.join(' | ')}`)
		assert(destObject.LEAF === undefined && oldBot.settings.object.LEAF.lastCl === 50, 'and nothing is changed by asking')

		const unloaded = pendingBotMigrations(dest, [], new Map([['OLDBOT', { object: { LEAF: { lastCl: 50 } } } as any]]))
		assert(unloaded.length === 1, 'an old bot that is not loaded is read from its records')
		const unreadable = pendingBotMigrations(dest, [], new Map([['OLDBOT', null]]))
		assert(unreadable.length === 0, 'one that cannot be read is left to the caller (it retries the check)')

		destObject.LEAF = { lastCl: 60, edges: { MAIN: { lastCl: 55 } } }
		assert(pendingBotMigrations(dest, [oldBot]).length === 0, 'once moved, leaving previousBot in place lets reloads through')
	}

	// ---- claims another bot's branchmap makes on this one ----
	testName = 'claims another branchmap makes'
	{
		const names = new Set(['OLDBOT', 'OLDALIAS'])
		const claims = claimsOn(await realGraph(logger, 'NEWBOT', [
			{ name: 'Main', flowsTo: ['Leaf', 'Rel'] }, { name: 'Leaf', aliases: ['L'], previousBot: 'oldalias' }, { name: 'Rel' }],
			{ edges: [{ from: 'Main', to: 'Rel', previousBot: 'OldBot' }] }), names)
		assert(claims.claimsNode(['L']) && claims.claimsNode(['MAIN']) && !claims.claimsNode(['REL']),
			'nodes by any of their names, a node with a claimed edge included')
		assert(claims.claimsEdge(['MAIN'], ['LEAF']) && claims.claimsEdge(['MAIN'], ['REL']), 'edges, implied or explicit')
		assert(!claims.claimsEdge(['REL'], ['MAIN']), 'nothing else')
		const all = claimsOn(await realGraph(logger, 'NEWBOT', [{ name: 'Main', flowsTo: ['X'] }, { name: 'X' }],
			{ previousBot: 'OldBot', aliases: ['OldBot'] }), names)
		assert(all.claimsNode(['X']) && all.claimsEdge(['MAIN'], ['X']), 'a bot-level previousBot claims everything, alias kept or not')
		const done = claimsOn(await realGraph(logger, 'NEWBOT', [{ name: 'Main', flowsTo: ['X'] }, { name: 'X' }], { previousBot: 'OldBot' }),
			names, { X: { lastCl: 5 }, MAIN: { lastCl: 6, edges: { X: { lastCl: 6 } } } })
		assert(!done.claimsNode(['X']) && !done.claimsEdge(['MAIN'], ['X']), 'a claim the other bot has already taken is done')
	}

	// ---- validation ----
	testName = 'previousBot validation'
	{
		const errorsFor = async (nodes: TestNode[], extra: Extra = {}) => (await parse(logger, nodes, extra)).validationErrors
		assert((await errorsFor([{ name: 'Main', previousBot: ['OldBot'] }])).some(e => e.indexOf('previousBot') >= 0),
			'a non-string previousBot is a validation error, not a crash')
		assert((await errorsFor([{ name: 'Main', previousBot: 'bad name!' }])).some(e => e.indexOf('previousBot') >= 0),
			'so are characters a bot name cannot have')
		assert((await errorsFor([{ name: 'Main' }], { previousBot: 'OldBot', aliases: ['OldBot'] })).length === 0,
			'a bot-level previousBot kept as an alias is fine')
	}

	if (fails === 0) {
		logger.info(`BotMigration tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`BotMigration tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
