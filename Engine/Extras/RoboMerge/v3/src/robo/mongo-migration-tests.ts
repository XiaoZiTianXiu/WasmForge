// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Integration tests for the persistence migrations against a REAL Mongo: node renames
// (previousNames) and cross-bot state moves (previousBot). Unlike node-rename-tests.ts
// and bot-migration-tests.ts (which unit-test the pure movers), this drives the actual
// Settings.CreateAsync + migrateRenamedNodes + migrateBetweenBots paths so the
// verified-write / delete / read-back / slackmessages update code is exercised
// against a live database.
//
// Requires a Mongo reachable at ROBO_TEST_MONGO_URI (default localhost). The
// companion run-mongo-migration-test.sh spins one up in Docker. Not part of the
// pure unit-tests.js run (that one needs no services).

import { ContextualLogger } from '../common/logger'
import { VersionReader } from '../common/version'
import * as fs from 'fs'
import * as os from 'os'
import * as path from 'path'
import { AutoBranchUpdater } from './autobranchupdater'
import { FAILED_MOVE_PAUSE_OWNER, migrateBetweenBots, pendingBotMigrations } from './bot-migration'
import { moveBranchMessagesToBot } from './persistedmessages'
import { BranchDefs } from './branchdefs'
import { BranchGraph } from './branchgraph'
import { GraphBot } from './graphbot'
import { RoboArgs } from './roboargs'
import { Settings } from './settings'

const mongoose = require('mongoose')
const BotModel = require('./models/bot')
const SlackMessagesModel = require('./models/slackmessages')

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

const BOTNAME = 'renamemigrationtest'   // Settings lowercases botname; records use this
const SRCBOT = 'crossbotsourcetest'
const DESTBOT = 'crossbotdesttest'
const LEGACYBOT = 'crossbotlegacytest'
const MONGO_URI = process.env['ROBO_TEST_MONGO_URI'] || 'mongodb://127.0.0.1:27017/robomerge_migration_test'

type TestNode = {
	name: string
	flowsTo?: string[]
	previousBot?: string
	previousNames?: string[]
	edgeProperties?: { [target: string]: any }
}

type Extra = { aliases?: string[], visibility?: string[] }

/** Branchmap text for `nodes`, as checked in. */
function branchmapText(nodes: TestNode[], previousBot?: string, extra: Extra = {}) {
	return JSON.stringify({
		previousBot,
		aliases: extra.aliases,
		visibility: extra.visibility,
		slackChannel: 'C1',   // the channel the seeded Slack records use
		branches: nodes.map(({ edgeProperties, ...node }) => ({ rootPath: `//Test/${node.name}/...`, ...node })),
		edges: nodes.flatMap(node => Object.entries(node.edgeProperties || {})
			.map(([to, props]) => ({ from: node.name, to, ...props })))
	})
}

/** A real BranchGraph built from branchmap text, as the service builds it. */
async function realGraph(botname: string, nodes: TestNode[], previousBot?: string, extra: Extra = {}) {
	const parsed = await BranchDefs.parseAndValidate(new ContextualLogger('MongoMigration'), branchmapText(nodes, previousBot, extra))
	if (!parsed.branchGraphDef) {
		throw new Error(`test branchmap for ${botname} did not validate: ${parsed.validationErrors.join('; ')}`)
	}
	const graph = new BranchGraph(botname)
	graph.config = parsed.config
	graph._initFromBranchDefInternal(parsed.branchGraphDef)
	return graph
}

/** A GraphBot with just what a reload check reads: its graph and its records. */
function fakeGraphBot(logger: ContextualLogger, botname: string, branchGraph: BranchGraph, settings: any): GraphBot {
	const graphBot: any = Object.create(GraphBot.prototype)
	Object.assign(graphBot, { branchGraph, _settings: settings, botLogger: logger, crossBotLogger: logger, filename: `${botname}.branchmap.json`,
		branchmapLoadFailed: false })
	return graphBot
}
function makeArgs(): any {
	return {
		vault: '/nonexistent-vault-for-tests',
		mongoDB_URI: MONGO_URI,
		alwaysPersistToFile: false,
		persistenceBackupFrequency: 0,
		persistenceDir: '.',
		maxStompFileCount: 20000,
		devMode: true,   // keeps the refusal alert off Slack
	}
}

async function clearTestData() {
	for (const botname of [BOTNAME, SRCBOT, DESTBOT, LEGACYBOT]) {
		await BotModel.collection.deleteMany({ botname })
		await SlackMessagesModel.collection.deleteMany({ botname })
	}
}

async function seed() {
	await BotModel.collection.insertMany([
		{ botname: BOTNAME, nodename: 'OLDNODE', details: {
			lastCl: 42, edges: {},
			conflicts: [{ blockedBranchName: 'OLDNODE', targetBranchName: 'DOWNSTREAM', cl: 1 }],
			version: '0.0.0' } },
		{ botname: BOTNAME, nodename: 'SIBLING', details: {
			lastCl: 7, edges: { OLDNODE: { lastCl: 99 }, OTHER: { lastCl: 5 } },
			conflicts: [{ blockedBranchName: 'SIBLING', targetBranchName: 'OLDNODE', cl: 2 }],
			version: '0.0.0' } },
		{ botname: BOTNAME, nodename: 'DOWNSTREAM', details: {
			lastCl: 3, edges: {}, version: '0.0.0' } },
	])
	await SlackMessagesModel.collection.insertMany([
		{ botname: BOTNAME, cl: 100, branchName: 'OLDNODE', channel: 'C1', timestamp: '100.1', message: {} },
		{ botname: BOTNAME, cl: 101, branchName: 'SIBLING', channel: 'C1', timestamp: '101.1', message: {} },
	])
}

async function run() {
	const logger = new ContextualLogger('MongoMigration')
	RoboArgs.Init(makeArgs())

	let fails = 0
	let assertions = 0
	let testName = 'setup'
	const assert = (cond: boolean, msg: string) => {
		if (!cond) {
			logger.error(`"${testName}" failed: ${colors.error(msg)}`)
			++fails
		}
		++assertions
	}

	try {
		await mongoose.connect(MONGO_URI, { serverSelectionTimeoutMS: 8000 })
	}
	catch (err) {
		logger.error(`Could not connect to Mongo at ${MONGO_URI}: ${err}`)
		process.exitCode = 1
		return
	}

	try {
		await clearTestData()
		await seed()

		// Drive the real startup + migration path.
		testName = 'migration run'
		await Settings.CreateAsync(BOTNAME, logger, {} as any,
			[{ newName: 'NEWNODE', previousNames: ['OLDNODE'] }])

		const bot = async (nodename: string) => BotModel.collection.findOne({ botname: BOTNAME, nodename })

		// ---- node record moved OLD -> NEW with state intact ----
		testName = 'node record moved'
		const newRec = await bot('NEWNODE')
		const oldRec = await bot('OLDNODE')
		assert(!!newRec, 'NEWNODE record should exist')
		assert(newRec && newRec.details.lastCl === 42, 'NEWNODE should carry OLD lastCl (42)')
		assert(oldRec === null, 'OLDNODE record should be deleted after verified move')

		// ---- own conflict names rewritten, unrelated target left alone ----
		testName = 'conflict names on moved record'
		assert(newRec.details.conflicts[0].blockedBranchName === 'NEWNODE', 'blockedBranchName -> NEWNODE')
		assert(newRec.details.conflicts[0].targetBranchName === 'DOWNSTREAM', 'unrelated target untouched')

		// ---- sibling edge + conflict remapped ----
		testName = 'sibling remap'
		const sib = await bot('SIBLING')
		assert(sib.details.edges.NEWNODE && sib.details.edges.NEWNODE.lastCl === 99, 'sibling edge rekeyed to NEWNODE')
		assert(sib.details.edges.OLDNODE === undefined, 'stale sibling edge key removed')
		assert(sib.details.edges.OTHER && sib.details.edges.OTHER.lastCl === 5, 'unrelated sibling edge intact')
		assert(sib.details.conflicts[0].targetBranchName === 'NEWNODE', 'sibling conflict target -> NEWNODE')

		// ---- slackmessages branchName remapped ----
		testName = 'slackmessages remap'
		const oldSlack = await SlackMessagesModel.collection.findOne({ botname: BOTNAME, branchName: 'OLDNODE' })
		const movedSlack = await SlackMessagesModel.collection.findOne({ botname: BOTNAME, cl: 100 })
		const sibSlack = await SlackMessagesModel.collection.findOne({ botname: BOTNAME, cl: 101 })
		assert(oldSlack === null, 'no slack message should remain under OLDNODE')
		assert(movedSlack && movedSlack.branchName === 'NEWNODE', 'slack message branchName -> NEWNODE')
		assert(sibSlack && sibSlack.branchName === 'SIBLING', 'unrelated slack message untouched')

		// ---- safe re-run: running again is a no-op and does not clobber ----
		testName = 'safe re-run'
		await Settings.CreateAsync(BOTNAME, logger, {} as any,
			[{ newName: 'NEWNODE', previousNames: ['OLDNODE'] }])
		const newRec2 = await bot('NEWNODE')
		assert(newRec2 && newRec2.details.lastCl === 42, 're-run keeps NEWNODE state')
		assert((await bot('OLDNODE')) === null, 're-run leaves no OLDNODE record')

		// ---- cross-bot edge move: MAIN -> FOO hands over from SRCBOT to DESTBOT ----
		// SRCBOT keeps node MAIN and its MAIN -> BAR edge, which is the normal boundary
		// case: the node lives in both bots, only the edge changes owner.
		testName = 'cross-bot edge move'
		// current version: a single record below 3.3.0 is read as a legacy whole-bot object
		await BotModel.collection.insertOne({
			botname: SRCBOT, nodename: 'MAIN', details: {
				lastCl: 200,
				edges: { FOO: { lastCl: 150 }, BAR: { lastCl: 190,
					pause: { manual_pause: { type: 'manual-lock', owner: 'someone', message: 'held', startedAt: new Date(1000) } } } },
				conflicts: [
					{ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 151, sourceCl: 151, time: new Date(2000) },
					{ blockedBranchName: 'MAIN', targetBranchName: 'BAR', cl: 191, sourceCl: 191 }
				],
				version: VersionReader.getPackageVersionString()
			}
		})
		await SlackMessagesModel.collection.insertMany([
			{ botname: SRCBOT, cl: 151, branchName: 'FOO', channel: 'C1', timestamp: '151.1', message: {} },
			{ botname: SRCBOT, cl: 151, branchName: 'FOO', channel: 'D0OWNER', timestamp: '151.2', message: {} },
			{ botname: SRCBOT, cl: 191, branchName: 'BAR', channel: 'C1', timestamp: '191.1', message: {} },
		])

		const sourceBot = {
			settings: await Settings.CreateAsync(SRCBOT, logger, {} as any),
			branchGraph: await realGraph(SRCBOT, [{ name: 'MAIN', flowsTo: ['BAR'] }, { name: 'BAR' }])
		}
		const destBot = {
			settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
			branchGraph: await realGraph(DESTBOT, [
				{ name: 'MAIN', flowsTo: ['FOO'], edgeProperties: { FOO: { previousBot: SRCBOT } } },
				{ name: 'FOO' }
			])
		}

		assert(pendingBotMigrations(destBot, [sourceBot]).length === 1,
			'before the move, a reload would have to wait for it')
		await migrateBetweenBots([destBot, sourceBot], logger)
		assert(pendingBotMigrations(destBot, [sourceBot]).length === 0,
			'after the move, nothing is pending, so reloads go through')

		const record = async (botname: string, nodename: string) =>
			BotModel.collection.findOne({ botname, nodename })

		const destMain = await record(DESTBOT, 'MAIN')
		const srcMain = await record(SRCBOT, 'MAIN')
		assert(!!destMain && destMain.details.edges.FOO.lastCl === 150, 'edge state persisted under the new bot')
		assert(!!destMain && destMain.details.lastCl === undefined,
			'no node lastCl invented: NodeBot scans from the lowest edge lastCl itself')
		assert(!!srcMain && srcMain.details.edges.FOO === undefined, 'edge state gone from the old bot')
		assert(!!srcMain && srcMain.details.edges.BAR.lastCl === 190, 'the edge that stayed is untouched')
		assert(!!srcMain && srcMain.details.lastCl === 200, 'the old node keeps its own lastCl')
		assert(!!destMain && destMain.details.conflicts.length === 1
			&& destMain.details.conflicts[0].targetBranchName === 'FOO', 'only the moved edge conflict moved')
		assert(!!srcMain && srcMain.details.conflicts.length === 1
			&& srcMain.details.conflicts[0].targetBranchName === 'BAR', 'the other conflict stayed')
		assert(!!srcMain && srcMain.details.edges.BAR.pause.manual_pause.startedAt instanceof Date,
			're-saving the old bot\'s record keeps its Dates as Dates')
		assert(!!destMain && destMain.details.conflicts[0].time instanceof Date, 'a moved conflict keeps its Date')

		testName = 'cross-bot Slack message re-point'
		const movedMsg = await SlackMessagesModel.collection.findOne({ cl: 151, channel: 'C1' })
		const movedDm = await SlackMessagesModel.collection.findOne({ cl: 151, channel: 'D0OWNER' })
		assert(!!movedDm && movedDm.botname === DESTBOT, 'so does the direct message to its owner')
		const stayedMsg = await SlackMessagesModel.collection.findOne({ cl: 191 })
		assert(!!movedMsg && movedMsg.botname === DESTBOT, 'the moved conflict\'s Slack message follows the edge')
		assert(!!stayedMsg && stayedMsg.botname === SRCBOT, 'the other Slack message stays with the old bot')

		// ---- safe to re-run: leaving previousBot in the branchmap forever is harmless ----
		// The old bot gets a copy again, one that has moved on past the new bot's, so the run
		// has something it could wrongly take.
		testName = 'cross-bot move re-run'
		destBot.settings.object.MAIN.edges.FOO.lastCl = 500
		await destBot.settings.saveNodeRecordVerified('MAIN', destBot.settings.object.MAIN)
		sourceBot.settings.object.MAIN.edges.FOO = { lastCl: 600 }
		await sourceBot.settings.saveNodeRecordVerified('MAIN', sourceBot.settings.object.MAIN)

		await migrateBetweenBots([destBot, sourceBot], logger)
		const destMain2 = await record(DESTBOT, 'MAIN')
		assert(!!destMain2 && destMain2.details.edges.FOO.lastCl === 500, 're-run must not rewind live state')
		assert((await record(SRCBOT, 'MAIN')).details.edges.FOO.lastCl === 600, 'nor touch a copy that has moved on')

		// ---- a move interrupted after the new bot's write: the next startup removes the copy ----
		testName = 'interrupted move finished'
		sourceBot.settings.object.MAIN.edges.FOO = { lastCl: 150 }
		sourceBot.settings.object.MAIN.conflicts.push({ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 161 })
		await sourceBot.settings.saveNodeRecordVerified('MAIN', sourceBot.settings.object.MAIN)
		destBot.settings.object.MAIN.conflicts.push({ blockedBranchName: 'MAIN', targetBranchName: 'FOO', cl: 161 })
		await destBot.settings.saveNodeRecordVerified('MAIN', destBot.settings.object.MAIN)
		await SlackMessagesModel.collection.insertOne({ botname: SRCBOT, cl: 161, branchName: 'FOO', channel: 'C1', timestamp: '161.1', message: {} })

		await migrateBetweenBots([destBot, sourceBot], logger)
		const srcMain3 = await record(SRCBOT, 'MAIN')
		assert(srcMain3.details.edges.FOO === undefined && srcMain3.details.edges.BAR.lastCl === 190, 'the old copy of the edge is gone')
		assert(srcMain3.details.conflicts.map((c: any) => c.cl).join() === '191', 'and so is the conflict the new bot has')
		assert((await record(DESTBOT, 'MAIN')).details.edges.FOO.lastCl === 500, 'the new bot is untouched')
		assert((await SlackMessagesModel.collection.findOne({ cl: 161 })).botname === DESTBOT, 'its Slack thread follows')
		assert(pendingBotMigrations(destBot, [sourceBot]).length === 0, 'tidying never held up a reload')

		// ---- node-level previousBot: the node left SRCBOT, and its edges follow it ----
		// SRCBOT still has MAIN; LEAF has gone to DESTBOT. LEAF -> MAIN follows LEAF without
		// an edge entry of its own, and LEAF's record in SRCBOT is removed once emptied.
		testName = 'cross-bot node move with implied edge'
		await BotModel.collection.insertOne({
			botname: SRCBOT, nodename: 'LEAF', details: {
				lastCl: 300, edges: { MAIN: { lastCl: 290 } }, version: VersionReader.getPackageVersionString()
			}
		})
		const sourceBot2 = {
			settings: await Settings.CreateAsync(SRCBOT, logger, {} as any),
			branchGraph: sourceBot.branchGraph
		}
		const destBot2 = {
			settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
			branchGraph: await realGraph(DESTBOT, [
				{ name: 'MAIN', flowsTo: ['FOO'], edgeProperties: { FOO: { previousBot: SRCBOT } } },
				{ name: 'FOO' },
				{ name: 'LEAF', previousBot: SRCBOT, flowsTo: ['MAIN'] }
			])
		}
		assert(pendingBotMigrations(destBot2, [sourceBot2]).length === 2, 'node and implied edge pending')
		await migrateBetweenBots([destBot2, sourceBot2], logger)

		const destLeaf = await record(DESTBOT, 'LEAF')
		assert(!!destLeaf && destLeaf.details.lastCl === 300, 'node state persisted under the new bot')
		assert(!!destLeaf && destLeaf.details.edges.MAIN.lastCl === 290, 'the implied edge came with it')
		assert((await record(SRCBOT, 'LEAF')) === null, 'the emptied old record is deleted')
		assert(pendingBotMigrations(destBot2, [sourceBot2]).length === 0, 'nothing left pending')

		// ---- the old bot is not loaded (a rename): its records are read straight from Mongo ----
		testName = 'move from a bot that is not loaded'
		await BotModel.collection.insertOne({
			botname: SRCBOT, nodename: 'BUSY', details: { lastCl: 400, version: VersionReader.getPackageVersionString(),
				conflicts: [{ blockedBranchName: 'BUSY', cl: 401, kind: 'Syntax error' }] }
		})
		await SlackMessagesModel.collection.insertMany([
			{ botname: SRCBOT, cl: 401, branchName: 'SYNTAX ERROR', channel: 'C1', timestamp: '401.1', message: {} },
			{ botname: SRCBOT, cl: 401, branchName: 'SYNTAX ERROR', channel: 'C_ELSEWHERE', timestamp: '401.2', message: {} },
		])
		const destBot3 = {
			settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
			branchGraph: await realGraph(DESTBOT, [{ name: 'BUSY' }], SRCBOT)
		}
		await migrateBetweenBots([destBot3], logger)
		const destBusy = await record(DESTBOT, 'BUSY')
		assert(!!destBusy && destBusy.details.lastCl === 400 && destBusy.details.conflicts[0].cl === 401,
			'the state moved from the records of a bot nobody runs')
		assert((await record(SRCBOT, 'BUSY')) === null, 'and its emptied record is deleted')
		assert((await SlackMessagesModel.collection.findOne({ cl: 401, channel: 'C1' })).botname === DESTBOT,
			'its Slack thread in the new bot\'s channel follows')
		assert((await SlackMessagesModel.collection.findOne({ cl: 401, channel: 'C_ELSEWHERE' })).botname === SRCBOT,
			'one in a channel the new bot does not post to stays')

		// ---- a rename that keeps the old name as an alias, through the startup path ----
		testName = 'rename keeping the old name as an alias'
		await BotModel.collection.insertOne({
			botname: SRCBOT, nodename: 'KEEP', details: { lastCl: 700, edges: { BUSY: { lastCl: 690 } },
				version: VersionReader.getPackageVersionString() }
		})
		const renamed = {
			settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
			branchGraph: await realGraph(DESTBOT, [{ name: 'KEEP', flowsTo: ['BUSY'] }, { name: 'BUSY' }], SRCBOT, { aliases: [SRCBOT] })
		}
		await migrateBetweenBots([renamed], logger)
		const keep = await record(DESTBOT, 'KEEP')
		assert(!!keep && keep.details.lastCl === 700 && keep.details.edges.BUSY.lastCl === 690 && !keep.details.pause,
			'the old bot\'s records are read and moved, not mistaken for the bot itself')
		assert((await record(SRCBOT, 'KEEP')) === null, 'nothing is left behind')

		// ---- a failed move pauses what it claims; the next startup moves it after all ----
		testName = 'failed move, then a restart retries it'
		await BotModel.collection.insertMany([
			{ botname: SRCBOT, nodename: 'STURDY', details: { lastCl: 810, version: VersionReader.getPackageVersionString() } },
			{ botname: SRCBOT, nodename: 'FRAGILE', details: { lastCl: 800, edges: { STURDY: { lastCl: 790 } },
				conflicts: [{ blockedBranchName: 'FRAGILE', targetBranchName: 'STURDY', cl: 801 }],
				version: VersionReader.getPackageVersionString() } },
		])
		await SlackMessagesModel.collection.insertOne({ botname: SRCBOT, cl: 801, branchName: 'STURDY', channel: 'C1', timestamp: '801.1', message: {} })
		const fragileGraph = await realGraph(DESTBOT, [{ name: 'STURDY' }, { name: 'FRAGILE', flowsTo: ['STURDY'] }], SRCBOT)
		const failing = { settings: await Settings.CreateAsync(DESTBOT, logger, {} as any), branchGraph: fragileGraph }
		const realSave = failing.settings.saveNodeRecordVerified.bind(failing.settings)
		failing.settings.saveNodeRecordVerified = async (node: string, value: any) => node === 'FRAGILE' ? false : realSave(node, value)
		await migrateBetweenBots([failing], logger)

		const live = failing.settings.object
		assert(live.STURDY.lastCl === 810 && !live.STURDY.pause, 'a record written before the failure is kept live, not paused')
		assert(live.FRAGILE.pause?.manual_pause?.owner === FAILED_MOVE_PAUSE_OWNER
			&& live.FRAGILE.edges.STURDY.pause?.manual_pause?.owner === FAILED_MOVE_PAUSE_OWNER, 'what failed is paused')
		const fragileSrc = await record(SRCBOT, 'FRAGILE')
		assert(!!fragileSrc && fragileSrc.details.lastCl === 800 && fragileSrc.details.edges.STURDY.lastCl === 790
			&& fragileSrc.details.conflicts.length === 1, 'the old bot\'s record is untouched')
		assert((await SlackMessagesModel.collection.findOne({ cl: 801 })).botname === SRCBOT, 'and so is its Slack thread')

		// what NodeBot.start and EdgeBot.start then persist: a head lastCl beside the pause
		live.FRAGILE.lastCl = 99999
		live.FRAGILE.edges.STURDY.lastCl = 99999
		await realSave('FRAGILE', live.FRAGILE)

		const retry = { settings: await Settings.CreateAsync(DESTBOT, logger, {} as any), branchGraph: fragileGraph }
		await migrateBetweenBots([retry], logger)
		const fragile = await record(DESTBOT, 'FRAGILE')
		assert(!!fragile && fragile.details.lastCl === 800 && !fragile.details.pause, 'the retry moves the node over the placeholder')
		assert(!!fragile && fragile.details.edges.STURDY.lastCl === 790 && !fragile.details.edges.STURDY.pause
			&& fragile.details.conflicts[0].cl === 801, 'and its edge and conflict')
		assert((await record(SRCBOT, 'FRAGILE')) === null, 'the old record is gone')
		assert((await SlackMessagesModel.collection.findOne({ cl: 801 })).botname === DESTBOT, 'the Slack thread follows')

		// ---- a live reload that drops what another branchmap claims waits for the restart ----
		testName = 'reload refused while another branchmap claims a dropped node'
		{
			const nodesBefore = [{ name: 'DROPME' }, { name: 'STAY', flowsTo: ['GONE'] }, { name: 'GONE' }]
			const nodesAfter = [{ name: 'STAY' }]
			const reloader = fakeGraphBot(logger, SRCBOT, await realGraph(SRCBOT, nodesBefore),
				{ object: { DROPME: { lastCl: 5 }, STAY: { lastCl: 6, conflicts: [{ targetBranchName: 'GONE', cl: 7 }] } } })
			const after = await BranchDefs.parseAndValidate(logger, branchmapText(nodesAfter))
			const claimer = (nodes: TestNode[], visibility?: string[]) =>
				new Map([[`${DESTBOT}.branchmap.json`, branchmapText(nodes, undefined, { visibility })]])

			const claimsNode = await reloader.pendingMigrationsIn(after.config, after.branchGraphDef!,
				async () => claimer([{ name: 'DROPME', previousBot: SRCBOT }]))
			assert(claimsNode.refuse.length === 1 && claimsNode.refuse[0].startsWith(`Node DROPME: bot ${DESTBOT.toUpperCase()} claims`),
				`a claimed node is refused, naming the bot, got: ${claimsNode.refuse.join(' | ')}`)

			const hiddenClaim = await reloader.pendingMigrationsIn(after.config, after.branchGraphDef!,
				async () => claimer([{ name: 'DROPME', previousBot: SRCBOT }], ['some-other-group']))
			assert(hiddenClaim.refuse.length === 1 && hiddenClaim.refuse[0].indexOf('another bot claims') > 0 && hiddenClaim.refuse[0].indexOf(DESTBOT.toUpperCase()) < 0,
				'a claiming bot this one\'s audience cannot see is not named')

			const conflictOnly = await reloader.pendingMigrationsIn(after.config, after.branchGraphDef!,
				async () => claimer([{ name: 'STAY', flowsTo: ['GONE'] }, { name: 'GONE', previousBot: SRCBOT }]))
			assert(conflictOnly.refuse.some(line => line.startsWith('Edge STAY -> GONE')),
				`an edge with only a conflict has state too, got: ${conflictOnly.refuse.join(' | ')}`)

			assert((await reloader.pendingMigrationsIn(after.config, after.branchGraphDef!,
				async () => claimer([{ name: 'ELSEWHERE', previousBot: SRCBOT }]))).refuse.length === 0, 'an unclaimed drop goes through')

			const unreadable = await reloader.pendingMigrationsIn(after.config, after.branchGraphDef!,
				async () => { throw new Error('p4 is down') })
			assert(unreadable.refuse.length === 0 && unreadable.retry.length === 1 && unreadable.retry[0].indexOf('could not be read') >= 0,
				'unreadable branchmaps mean checking again, not refusing')

			const failedBot = fakeGraphBot(logger, SRCBOT, new BranchGraph(SRCBOT), { object: { DROPME: { lastCl: 5 } } })
			failedBot.branchmapLoadFailed = true
			failedBot.branchGraph.config = after.config
			failedBot.branchGraph._initFromBranchDefInternal(null)
			assert((await failedBot.pendingMigrationsIn(after.config, after.branchGraphDef!,
				async () => claimer([{ name: 'DROPME', previousBot: SRCBOT }]))).refuse.length === 1,
				'a bot whose branchmap failed to load is checked against its records')

			// only the edge goes; both its nodes stay
			const edgeOnly = fakeGraphBot(logger, SRCBOT, await realGraph(SRCBOT, [{ name: 'STAY', flowsTo: ['KEPT'] }, { name: 'KEPT' }]),
				{ object: { STAY: { lastCl: 6, edges: { KEPT: { lastCl: 6 } } } } })
			const unlinked = await BranchDefs.parseAndValidate(logger, branchmapText([{ name: 'STAY' }, { name: 'KEPT' }]))
			const edgeDrop = await edgeOnly.pendingMigrationsIn(unlinked.config, unlinked.branchGraphDef!,
				async () => claimer([{ name: 'STAY', flowsTo: ['KEPT'] }, { name: 'KEPT' }]))
			assert(edgeDrop.refuse.length === 0, 'an unclaimed edge drop goes through')
			const claimedEdge = await edgeOnly.pendingMigrationsIn(unlinked.config, unlinked.branchGraphDef!,
				async () => claimer([{ name: 'STAY', flowsTo: ['KEPT'], edgeProperties: { KEPT: { previousBot: SRCBOT } } }, { name: 'KEPT' }]))
			assert(claimedEdge.refuse.length === 1 && claimedEdge.refuse[0].startsWith('Edge STAY -> KEPT'),
				`a claimed edge dropped while both nodes stay is refused, got: ${claimedEdge.refuse.join(' | ')}`)
		}

		testName = 'the updater does not reload while a claim is pending'
		{
			const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'robo-migration-'))
			try {
				const reloader = fakeGraphBot(logger, SRCBOT, await realGraph(SRCBOT, [{ name: 'DROPME' }, { name: 'STAY' }]),
					{ object: { DROPME: { lastCl: 5 } } })
				let reloads = 0
				reloader.ensureStopping = () => { reloads++; return true }   // counts the reload, then stops before it
				fs.writeFileSync(path.join(dir, `${SRCBOT}.branchmap.json`), branchmapText([{ name: 'STAY' }]))
				const claim = (claimed: boolean) => fs.writeFileSync(path.join(dir, `${DESTBOT}.branchmap.json`),
					branchmapText([{ name: claimed ? 'DROPME' : 'OTHER', previousBot: SRCBOT }]))
				AutoBranchUpdater.config = { rootPath: '', workspace: { directory: dir, name: 'test' }, devMode: true }
				const updater: any = Object.create(AutoBranchUpdater.prototype)
				Object.assign(updater, { graphBot: reloader, workspace: { directory: dir }, abuLogger: logger,
					lastCl: 2, prevLastCl: 1, filePath: `//x/${SRCBOT}.branchmap.json` })

				claim(true)
				await updater._tryReloadBranchDefs()
				assert(reloads === 0, 'refused while another branchmap claims a dropped node')
				claim(false)
				await updater._tryReloadBranchDefs()
				assert(reloads === 1, 'reloaded once the claim is gone')

				// a read that fails is checked again next tick, not taken as a refusal
				claim(true)
				updater.readOtherBranchmaps = async () => { throw new Error('p4 is down') }
				Object.assign(updater, { lastCl: 3, prevLastCl: 2 })
				await updater._tryReloadBranchDefs()
				assert(reloads === 1 && updater.lastCl === 2, 'not reloaded, and the change is picked up again next tick')
			}
			finally {
				fs.rmSync(dir, { recursive: true, force: true })
			}
		}

		// ---- a reload of the bot taking state waits for the restart, the old bot loaded or not ----
		testName = 'reload refused while this bot would take state'
		{
			await BotModel.collection.insertOne({ botname: SRCBOT, nodename: 'PENDING',
				details: { lastCl: 900, version: VersionReader.getPackageVersionString() } })
			const srcFake = fakeGraphBot(logger, SRCBOT, await realGraph(SRCBOT, [{ name: 'PENDING' }]),
				await Settings.CreateAsync(SRCBOT, logger, {} as any))
			const destFake = fakeGraphBot(logger, DESTBOT, await realGraph(DESTBOT, [{ name: 'HOME' }]), { object: { HOME: { lastCl: 3 } } })
			const taking = await BranchDefs.parseAndValidate(logger, branchmapText([{ name: 'HOME' }, { name: 'PENDING', previousBot: SRCBOT }]))
			const noOthers = async () => new Map<string, string>()
			const savedAllBots = GraphBot.allBots
			try {
				GraphBot.allBots = () => [srcFake, destFake]
				const loaded = await destFake.pendingMigrationsIn(taking.config, taking.branchGraphDef!, noOthers)
				assert(loaded.refuse.length === 1 && loaded.refuse[0].startsWith('Node PENDING: state moves from'),
					`the old bot loaded, got: ${loaded.refuse.join(' | ')}`)
				GraphBot.allBots = () => [destFake]
				const unloaded = await destFake.pendingMigrationsIn(taking.config, taking.branchGraphDef!, noOthers)
				assert(unloaded.refuse.length === 1 && unloaded.refuse[0].startsWith('Node PENDING: state moves from'),
					`the old bot read from the database, got: ${unloaded.refuse.join(' | ')}`)

				const renaming = await BranchDefs.parseAndValidate(logger, branchmapText([{ name: 'HOME2', previousNames: ['HOME'] }]))
				assert((await destFake.pendingMigrationsIn(renaming.config, renaming.branchGraphDef!, noOthers)).refuse.length > 0,
					'a new previousNames rename waits too')

				// a claim the other bot has already taken does not hold up dropping the node
				const dropper = fakeGraphBot(logger, SRCBOT, await realGraph(SRCBOT, [{ name: 'PENDING' }, { name: 'KEPT' }]),
					{ object: { PENDING: { lastCl: 900 } } })
				const dropped = await BranchDefs.parseAndValidate(logger, branchmapText([{ name: 'KEPT' }]))
				const claimText = new Map([[`${DESTBOT}.branchmap.json`, branchmapText([{ name: 'PENDING', previousBot: SRCBOT }])]])
				const claimer = fakeGraphBot(logger, DESTBOT, await realGraph(DESTBOT, [{ name: 'PENDING', previousBot: SRCBOT }]),
					{ object: { PENDING: { lastCl: 901 } } })
				GraphBot.allBots = () => [dropper, claimer]
				assert((await dropper.pendingMigrationsIn(dropped.config, dropped.branchGraphDef!, async () => claimText)).refuse.length === 0,
					'once the other bot has the state, dropping it goes through')
				GraphBot.allBots = () => [dropper]
				assert((await dropper.pendingMigrationsIn(dropped.config, dropped.branchGraphDef!, async () => claimText)).refuse.length === 1,
					'but not before (the other bot\'s records read from the database, where it has none)')

				const broken = new Map([[`${DESTBOT}.branchmap.json`, branchmapText([{ name: 'PENDING', previousBot: SRCBOT, flowsTo: ['NOWHERE'] }])]])
				const unbuildable = await dropper.pendingMigrationsIn(dropped.config, dropped.branchGraphDef!, async () => broken)
				assert(unbuildable.refuse.length === 1 && unbuildable.refuse[0].indexOf('could not be built') >= 0
					&& unbuildable.refuse[0].indexOf(DESTBOT) < 0 && unbuildable.refuse[0].indexOf(DESTBOT.toUpperCase()) < 0,
					`a claimer that does not build refuses, without naming it, got: ${unbuildable.refuse.join(' | ')}`)
			}
			finally {
				GraphBot.allBots = savedAllBots
			}
		}

		testName = 'the updater reads the other branchmaps from the depot at the reload CL'
		{
			const calls: string[] = []
			const updater: any = Object.create(AutoBranchUpdater.prototype)
			Object.assign(updater, { graphBot: { filename: `${SRCBOT}.branchmap.json` }, lastCl: 2, p4: {
				files: async (spec: string) => {
					calls.push(`files ${spec}`)
					return [{ depotFile: `//bs/${DESTBOT}.branchmap.json`, action: 'edit' },
						{ depotFile: '//bs/gone.branchmap.json', action: 'delete' },
						{ depotFile: `//bs/${SRCBOT.toUpperCase()}.branchmap.json`, action: 'edit' }]
				},
				print: async (file: string) => { calls.push(`print ${file}`); return 'TEXT' }
			} })
			AutoBranchUpdater.config = { rootPath: '//bs', workspace: { directory: '.', name: 'test' }, devMode: false }
			const texts: Map<string, string> = await updater.readOtherBranchmaps()
			assert(calls.join() === `files //bs/*.branchmap.json@2,print //bs/${DESTBOT}.branchmap.json@2`,
				`only other bots' live files are printed, at the reload CL; got ${calls.join()}`)
			assert([...texts.entries()].join() === `${DESTBOT}.branchmap.json,TEXT`, 'by file name')
		}

		// ---- startup saves that never finish: nothing moves, claims start paused ----
		testName = 'startup saves that do not finish'
		{
			await BotModel.collection.insertOne({ botname: SRCBOT, nodename: 'WAITING',
				details: { lastCl: 950, version: VersionReader.getPackageVersionString() } })
			const waiting = { settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
				branchGraph: await realGraph(DESTBOT, [{ name: 'WAITING', previousBot: SRCBOT }]) }
			waiting.settings.waitForPendingSaves = async () => false
			await migrateBetweenBots([waiting], logger)
			assert(waiting.settings.object.WAITING?.pause?.manual_pause?.owner === FAILED_MOVE_PAUSE_OWNER, 'the claim is paused')
			assert((await record(DESTBOT, 'WAITING')) === null && (await record(SRCBOT, 'WAITING')).details.lastCl === 950,
				'and nothing was written')
		}

		testName = 'a failed move leaves the new bot\'s own state alone and holds the old bot\'s conflicts'
		{
			await BotModel.collection.insertMany([
				{ botname: DESTBOT, nodename: 'OWNED', details: { lastCl: 77, edges: { Z: { lastCl: 70 } },
					version: VersionReader.getPackageVersionString() } },
				{ botname: SRCBOT, nodename: 'OWNED', details: { lastCl: 60, edges: { CARVED: { lastCl: 55 } },
					conflicts: [{ blockedBranchName: 'OWNED', targetBranchName: 'CARVED', cl: 56 }], version: VersionReader.getPackageVersionString() } },
			])
			const src = { settings: await Settings.CreateAsync(SRCBOT, logger, {} as any),
				branchGraph: await realGraph(SRCBOT, [{ name: 'OWNED' }]) }
			const dest = { settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
				branchGraph: await realGraph(DESTBOT, [{ name: 'OWNED', flowsTo: ['CARVED', 'Z'] }, { name: 'Z' },
					{ name: 'CARVED', previousBot: SRCBOT }]) }
			dest.settings.waitForPendingSaves = async () => false
			await migrateBetweenBots([dest, src], logger)
			const owned = dest.settings.object.OWNED
			assert(!owned.pause && !owned.edges.Z.pause, 'what the new bot already ran is not paused')
			assert(owned.edges.CARVED.pause?.manual_pause?.owner === FAILED_MOVE_PAUSE_OWNER && owned.edges.CARVED.lastCl === 77,
				'the claimed edge is paused, starting from its node rather than wherever the node is when unpaused')
			assert(src.settings.object.OWNED.conflicts[0].heldForMove === true,
				'the old bot holds the claimed conflict open rather than closing it for want of the edge')

			// the next startup: the marks go first, then the move happens
			delete (dest.settings as any).waitForPendingSaves
			const retry = { settings: await Settings.CreateAsync(DESTBOT, logger, {} as any), branchGraph: dest.branchGraph }
			await migrateBetweenBots([retry, src], logger)
			const moved = retry.settings.object.OWNED
			assert(moved.edges.CARVED.lastCl === 55 && !moved.edges.CARVED.pause?.manual_pause
				&& moved.conflicts?.[0]?.cl === 56 && moved.conflicts[0].heldForMove === undefined, 'moved, mark and all gone')
		}

		// ---- an old bot whose records cannot be used: claims start paused, its records untouched ----
		testName = 'unreadable old bot'
		{
			await BotModel.collection.insertOne({ botname: LEGACYBOT, nodename: 'ANCIENT', details: { lastCl: 1, version: '1.0.0' } })
			const claimant = { settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
				branchGraph: await realGraph(DESTBOT, [{ name: 'ANCIENT', previousBot: LEGACYBOT }]) }
			await migrateBetweenBots([claimant], logger)
			assert(claimant.settings.object.ANCIENT?.pause?.manual_pause?.owner === FAILED_MOVE_PAUSE_OWNER, 'the claim is paused')
			assert((await record(LEGACYBOT, 'ANCIENT')).details.lastCl === 1, 'the old record is untouched')
		}

		// ---- the old bot's record cannot be re-saved: the move still stands ----
		testName = 'old bot re-save fails'
		{
			await BotModel.collection.insertOne({ botname: SRCBOT, nodename: 'RESAVE',
				details: { lastCl: 960, edges: { STAYS: { lastCl: 5 } }, version: VersionReader.getPackageVersionString() } })
			const src = { settings: await Settings.CreateAsync(SRCBOT, logger, {} as any),
				branchGraph: await realGraph(SRCBOT, [{ name: 'RESAVE', flowsTo: ['STAYS'] }, { name: 'STAYS' }]) }
			src.settings.saveNodeRecordVerified = async () => false
			const dest = { settings: await Settings.CreateAsync(DESTBOT, logger, {} as any),
				branchGraph: await realGraph(DESTBOT, [{ name: 'RESAVE', previousBot: SRCBOT }]) }
			await migrateBetweenBots([dest, src], logger)
			const moved = await record(DESTBOT, 'RESAVE')
			assert(!!moved && moved.details.lastCl === 960 && !dest.settings.object.RESAVE.pause, 'the new bot has the state, unpaused')
		}

		// ---- re-pointing Slack never makes two records for one thread ----
		testName = 'Slack re-point keeps one record per thread'
		{
			await SlackMessagesModel.collection.insertMany([
				{ botname: SRCBOT, cl: 970, branchName: 'DUP', channel: 'C1', timestamp: 'old.1', message: {} },
				{ botname: DESTBOT, cl: 970, branchName: 'DUP', channel: 'C1', timestamp: 'new.1', message: {} },
				{ botname: SRCBOT, cl: 970, branchName: 'DUP', channel: 'D0X', timestamp: 'old.2', message: {} },
				// another edge into DUP whose conflict stays with the old bot
				{ botname: SRCBOT, cl: 971, branchName: 'DUP', channel: 'C1', timestamp: 'old.3', message: {} },
			])
			await moveBranchMessagesToBot(SRCBOT, DESTBOT, 'DUP', 'DUP', [970], ['C1'])
			const inC1 = await SlackMessagesModel.collection.find({ cl: 970, channel: 'C1' }).toArray()
			assert(inC1.length === 1 && inC1[0].botname === DESTBOT && inC1[0].timestamp === 'new.1', 'the new bot\'s own thread is kept')
			assert((await SlackMessagesModel.collection.findOne({ cl: 970, channel: 'D0X' })).botname === DESTBOT, 'others still move')
			assert((await SlackMessagesModel.collection.findOne({ cl: 971 })).botname === SRCBOT, 'only the moved conflicts\' cls')
		}
	}
	catch (err) {
		logger.error(`Unexpected error: ${(err as Error).stack || err}`)
		++fails
	}
	finally {
		await clearTestData()
		await mongoose.disconnect()
	}

	if (fails === 0) {
		logger.info(`Mongo migration tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`Mongo migration tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	process.exitCode = fails
}

run()
