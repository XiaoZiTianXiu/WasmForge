// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// The four kinds of move between bots (rename a bot, fold a bot into an existing one, carve a
// new bot out of an existing one, move a node between existing bots), each followed by each
// kind again on the bot now holding the moved state. Between moves the first move's
// previousBot lines are deleted, as the procedure says. Every startup runs in memory against
// one shared "database" (bot name -> records).

import { ContextualLogger } from '../common/logger'
import { BotMigrationOutcome, MigrationBot, runStartupMovesInMemory, unloadedSourcesOf } from './bot-migration'
import { BranchDefs } from './branchdefs'
import { BranchGraph } from './branchgraph'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

type NodeSpec = { name: string, flowsTo?: string[], previousBot?: string }
type BotSpec = { name: string, previousBot?: string, nodes: NodeSpec[] }
type Db = Map<string, any>

async function graphFor(logger: ContextualLogger, spec: BotSpec) {
	const text = JSON.stringify({
		previousBot: spec.previousBot,
		branches: spec.nodes.map(node => ({ rootPath: `//Test/${node.name}/...`, ...node }))
	})
	const parsed = await BranchDefs.parseAndValidate(logger, text)
	if (!parsed.branchGraphDef) {
		throw new Error(`test branchmap for ${spec.name} did not validate: ${parsed.validationErrors.join('; ')}`)
	}
	const graph = new BranchGraph(spec.name)
	graph.config = parsed.config
	graph._initFromBranchDefInternal(parsed.branchGraphDef)
	return graph
}

/** One restart loading `loaded`; every other bot's records stand in for the database. */
async function startup(logger: ContextualLogger, db: Db, loaded: BotSpec[]) {
	const bots: MigrationBot[] = []
	for (const spec of loaded) {
		const key = spec.name.toUpperCase()
		if (!db.has(key)) {
			db.set(key, { version: '1' })
		}
		bots.push({ settings: { object: db.get(key), botname: spec.name.toLowerCase() } as any, branchGraph: await graphFor(logger, spec) })
	}
	const unloaded = new Map<string, any>()
	for (const name of unloadedSourcesOf(bots, bots)) {
		// a bot with no records reads back as an empty object, as from the database
		unloaded.set(name, { object: db.get(name) || { version: '1' }, botname: name.toLowerCase() })
	}
	return runStartupMovesInMemory(bots, unloaded)
}

function freshDb(): Db {
	return new Map<string, any>([
		['A', { version: '1',
			MAIN: { lastCl: 100, edges: { X: { lastCl: 90 }, Y: { lastCl: 95 } },
				conflicts: [{ blockedBranchName: 'MAIN', targetBranchName: 'X', cl: 91, kind: 'Merge conflict' }] },
			X: { lastCl: 80, edges: { MAIN: { lastCl: 85 } }, conflicts: [{ blockedBranchName: 'X', cl: 81, kind: 'Syntax error' }] },
			Y: { lastCl: 70, edges: { MAIN: { lastCl: 75 } } } }],
		['E', { version: '1',
			MAIN: { lastCl: 200, edges: { Z: { lastCl: 190 } } },
			Z: { lastCl: 180, edges: { MAIN: { lastCl: 185 } } } }],
		['G', { version: '1',
			MAIN: { lastCl: 300, edges: { W: { lastCl: 290 } } },
			W: { lastCl: 280, edges: { MAIN: { lastCl: 285 } } } }]
	])
}

const A_FULL: BotSpec = { name: 'A', nodes: [
	{ name: 'Main', flowsTo: ['X', 'Y'] }, { name: 'X', flowsTo: ['Main'] }, { name: 'Y', flowsTo: ['Main'] }] }
const E_BASE: BotSpec = { name: 'E', nodes: [{ name: 'Main', flowsTo: ['Z'] }, { name: 'Z', flowsTo: ['Main'] }] }
const G_BASE: BotSpec = { name: 'G', nodes: [{ name: 'Main', flowsTo: ['W'] }, { name: 'W', flowsTo: ['Main'] }] }

const clone = <T>(value: T): T => JSON.parse(JSON.stringify(value))

/** `spec` without node X and the edges into it. */
function withoutX(spec: BotSpec): BotSpec {
	const copy = clone(spec)
	copy.nodes = copy.nodes.filter(node => node.name !== 'X')
	for (const node of copy.nodes) {
		node.flowsTo = (node.flowsTo || []).filter(target => target !== 'X')
	}
	return copy
}

/** `spec` with its previousBot lines deleted, as done after the restart that applies them. */
function settled(spec: BotSpec): BotSpec {
	const copy = clone(spec)
	delete copy.previousBot
	copy.nodes.forEach(node => delete node.previousBot)
	return copy
}

/** `into` with every node of `from` added (Main merged). */
function merged(into: BotSpec, from: BotSpec, previousBot?: string): BotSpec {
	const copy = clone(into)
	copy.previousBot = previousBot
	const main = copy.nodes.find(node => node.name === 'Main')!
	for (const node of clone(from.nodes)) {
		if (node.name === 'Main') {
			main.flowsTo = [...new Set([...(main.flowsTo || []), ...(node.flowsTo || [])])]
		}
		else {
			copy.nodes.push(node)
		}
	}
	return copy
}

/** With X moved in from `from`: X claims it, and Main flows to X. */
function withX(spec: BotSpec, from: string): BotSpec {
	const copy = clone(spec)
	copy.nodes.find(node => node.name === 'Main')!.flowsTo!.push('X')
	copy.nodes.push({ name: 'X', flowsTo: ['Main'], previousBot: from })
	return copy
}

type Step = { holder: BotSpec, loaded: BotSpec[] }

/** The four first moves of X (and its edges) out of A. */
const FIRST: { [kind: string]: () => Step } = {
	rename: () => {
		const holder: BotSpec = { ...clone(A_FULL), name: 'B', previousBot: 'A' }
		return { holder, loaded: [holder, E_BASE, G_BASE] }
	},
	fold: () => {
		const holder = merged(E_BASE, A_FULL, 'A')
		return { holder, loaded: [holder, G_BASE] }
	},
	carve: () => {
		const holder: BotSpec = { name: 'B', nodes: [{ name: 'Main', flowsTo: ['X'] }, { name: 'X', flowsTo: ['Main'], previousBot: 'A' }] }
		return { holder, loaded: [withoutX(A_FULL), holder, E_BASE, G_BASE] }
	},
	move: () => {
		const holder = withX(E_BASE, 'A')
		return { holder, loaded: [withoutX(A_FULL), holder, G_BASE] }
	}
}

/** The four second moves of X, out of whichever bot holds it after the first. */
const SECOND: { [kind: string]: (first: Step) => Step } = {
	rename: first => {
		const holder: BotSpec = { ...settled(first.holder), name: first.holder.name + '2', previousBot: first.holder.name }
		return { holder, loaded: [...settledOthers(first), holder] }
	},
	fold: first => {
		const holder = merged(G_BASE, settled(first.holder), first.holder.name)
		return { holder, loaded: [...settledOthers(first).filter(spec => spec.name !== 'G'), holder] }
	},
	carve: first => {
		const holder: BotSpec = { name: 'K', nodes: [{ name: 'Main', flowsTo: ['X'] }, { name: 'X', flowsTo: ['Main'], previousBot: first.holder.name }] }
		return { holder, loaded: [...settledOthers(first), withoutX(settled(first.holder)), holder] }
	},
	move: first => {
		const holder = withX(G_BASE, first.holder.name)
		return { holder, loaded: [...settledOthers(first).filter(spec => spec.name !== 'G'), withoutX(settled(first.holder)), holder] }
	}
}

/** Everything loaded in the first step except the holder, with previousBot lines deleted. */
function settledOthers(first: Step) {
	return first.loaded.filter(spec => spec !== first.holder).map(settled)
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('BotMigrationChains')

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

	const allRead = (outcomes: Map<string, BotMigrationOutcome>, when: string) => {
		const unreadable = [...outcomes.values()].flatMap(outcome => outcome.unreadable)
		assert(unreadable.length === 0, `${when}: every claimed bot should be readable, got: ${unreadable.join(', ')}`)
	}

	/** X's state, as A had it, is in `bot` and nowhere else. */
	const xIsIn = (db: Db, bot: string, when: string) => {
		const records = db.get(bot) || {}
		assert(records.X?.lastCl === 80, `${when}: ${bot} should have X's lastCl 80, got ${records.X?.lastCl}`)
		assert(records.X?.edges?.MAIN?.lastCl === 85, `${when}: ${bot} should have X -> MAIN at 85`)
		assert(records.MAIN?.edges?.X?.lastCl === 90, `${when}: ${bot} should have MAIN -> X at 90`)
		assert((records.MAIN?.conflicts || []).some((c: any) => c.cl === 91 && c.targetBranchName === 'X'),
			`${when}: the MAIN -> X conflict should be in ${bot}`)
		assert((records.X?.conflicts || []).some((c: any) => c.cl === 81), `${when}: X's own node-level conflict should be in ${bot}`)
		for (const [other, object] of db) {
			if (other !== bot) {
				assert(!object.X || object.X.lastCl === undefined, `${when}: ${other} should no longer have X's node state`)
				assert(!object.MAIN?.edges?.X && !object.X?.edges?.MAIN, `${when}: ${other} should no longer have X's edges`)
				assert(!Object.values(object).some((record: any) => (record?.conflicts || []).some((c: any) => c.cl === 91 || c.cl === 81)),
					`${when}: ${other} should no longer have X's conflicts`)
			}
		}
	}

	for (const first of Object.keys(FIRST)) {
		for (const second of Object.keys(SECOND)) {
			testName = `${first} then ${second}`
			try {
				const db = freshDb()
				const step1 = FIRST[first]()
				allRead(await startup(logger, db, step1.loaded), 'first move')
				xIsIn(db, step1.holder.name.toUpperCase(), 'after the first move')

				const step2 = SECOND[second](step1)
				allRead(await startup(logger, db, step2.loaded), 'second move')
				xIsIn(db, step2.holder.name.toUpperCase(), 'after the second move')

				const again = await startup(logger, db, step2.loaded)
				const changes = [...again.values()].flatMap(outcome => outcome.changes)
				assert(changes.length === 0, `a further restart should change nothing, got: ${changes.join(' | ')}`)
				xIsIn(db, step2.holder.name.toUpperCase(), 'after a further restart')
			}
			catch (err) {
				assert(false, `threw: ${err}`)
			}
		}
	}

	testName = 'a bot folded into one that has the same stream keeps its own view of it'
	try {
		const db = freshDb()
		await startup(logger, db, FIRST.fold().loaded)
		assert(db.get('E').MAIN.lastCl === 200, 'E keeps its own Main node state')
		assert(db.get('A').MAIN?.lastCl === 100, 'A\'s Main node state stays in A\'s records, untouched')
		assert(db.get('E').MAIN.edges.Z.lastCl === 190 && db.get('E').MAIN.edges.Y.lastCl === 95, 'E has both bots\' edges')
	}
	catch (err) {
		assert(false, `threw: ${err}`)
	}

	testName = 'moving state back to the bot it came from'
	try {
		const db = freshDb()
		const step1 = FIRST.carve()
		await startup(logger, db, step1.loaded)
		const aBack = clone(A_FULL)
		aBack.nodes.find(node => node.name === 'X')!.previousBot = 'B'
		allRead(await startup(logger, db, [aBack, withoutX(settled(step1.holder)), E_BASE, G_BASE]), 'move back')
		xIsIn(db, 'A', 'after moving back')
	}
	catch (err) {
		assert(false, `threw: ${err}`)
	}

	if (fails === 0) {
		logger.info(colors.info(`Bot migration chain tests passed (${assertions} assertions)`))
	}
	else {
		logger.error(`Bot migration chain tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
