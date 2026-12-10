// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Who may read which log lines. A bot's log buffer is readable by exactly the
// callers who can see the bot (the same bot-level visibility the dashboard and
// IPC use). Lines not tied to any bot belong to the "server" source, which only
// the tags in `nonBotLogTags` can read; admin is always one of them. P4 Tasks follows
// the same rules.

import { ContextualLogger, isNpmLogLevel, NpmLogLevelValues } from '../common/logger'
import { LogEntry, LogFields, LogStore } from '../common/log-store'
import { Status } from './status'
import { RoboArgs } from './roboargs'
import { AllowedRoot, makeRedactor, PathGate, Redactor, RootsFor, toRoot } from './log-redact'

export const ADMIN_TAG = 'admin'

// Just what the viewer needs of a branch; the real Branch satisfies it.
export interface LogBranch {
	name: string
	displayName?: string
	visibility: string | string[]
	flowsTo: string[]
	rootPath?: string
	config?: { streamServer?: string }
	edgeProperties?: Map<string, { lastGoodCLPath?: string | number }>
}

export interface LogBot {
	branchGraph: {
		botname: string
		branches: LogBranch[]
	}
	// The bot's branchmap file name.
	filename?: string
}

export interface LogSourceNode {
	name: string
	displayName: string
	edges: string[]
}

export interface LogSourceBot {
	name: string
	nodes: LogSourceNode[]
}

export interface LogSources {
	// True when the caller may read lines not tied to a bot.
	server: boolean
	// The level the bot process is logging at; it records nothing less severe, so a viewer need not offer it.
	logLevel: string
	bots: LogSourceBot[]
}

export interface LogParams {
	bot?: string
	server?: string
	node?: string
	edge?: string
	minLevel?: string
	// Comma-separated list of exact levels, as an alternative to minLevel.
	levels?: string
	since?: string
	epoch?: string
	limit?: string
}

export interface LogLineView {
	seq: number
	time: number
	level: string
	context: string
	message: string
	node?: string
	edge?: string
}

export interface LogResult {
	entries: LogLineView[]
	nextSince: number
	more: boolean
	// Lines after the caller's cursor were pushed out of the buffer before they were read.
	gap: boolean
	epoch: number
	// The caller's cursor belonged to an earlier run of the process, so it was ignored.
	reset: boolean
}

export type LogOutcome =
	{ ok: true, result: LogResult } |
	{ ok: false, statusCode: number, message: string }

export function parseTagList(raw: string | undefined): string[] {
	return (raw || '').split(/[\s,]+/).filter(Boolean)
}

export function nonBotLogTags(): string[] {
	return [...new Set([ADMIN_TAG, ...parseTagList(RoboArgs.nonBotLogTagsRaw)])]
}

export function canSeeServerLogs(tags: Set<string>): boolean {
	return nonBotLogTags().some(tag => tags.has(tag))
}

// No logger is passed to includeBranch: anything it logged would land in the server log.
function isBotVisible(bot: LogBot, tags: Set<string>): boolean {
	return bot.branchGraph.branches.some(branch => Status.includeBranch(branch.visibility, tags))
}

function findVisibleBot(bots: Iterable<LogBot>, name: string, tags: Set<string>) {
	const lower = name.toLowerCase()
	for (const bot of bots) {
		if (bot.branchGraph.botname.toLowerCase() === lower && isBotVisible(bot, tags)) {
			return bot
		}
	}
	return undefined
}

export function listLogSources(bots: Iterable<LogBot>, tags: Set<string>): LogSources {
	const out: LogSourceBot[] = []
	for (const bot of bots) {
		if (!isBotVisible(bot, tags)) {
			continue
		}
		const branches = bot.branchGraph.branches
		const known = new Map(branches.map(b => [b.name.toLowerCase(), b.name] as [string, string]))
		out.push({
			name: bot.branchGraph.botname,
			nodes: branches
				.map(b => ({
					name: b.name,
					displayName: b.displayName || b.name,
					// flowsTo may spell a target differently from the node's own name
					edges: [...(b.flowsTo || [])].map(to => known.get(to.toLowerCase())).filter((to): to is string => !!to).sort()
				}))
				.sort((a, b) => a.displayName.localeCompare(b.displayName))
		})
	}
	out.sort((a, b) => a.name.localeCompare(b.name))
	return { server: canSeeServerLogs(tags), logLevel: ContextualLogger.getLogLevel(), bots: out }
}

function parseNonNegativeInt(raw: string | undefined): number | undefined | null {
	if (raw === undefined || raw === '') {
		return undefined
	}
	return /^\d{1,15}$/.test(raw) ? parseInt(raw, 10) : null
}

function toView(e: LogEntry): LogLineView {
	const view: LogLineView = { seq: e.seq, time: e.time, level: e.level, context: e.context, message: e.message }
	if (e.node) view.node = e.node
	if (e.edge) view.edge = e.edge
	return view
}

// Depot roots of the branches the caller can see, plus their gate files and the bot's branchmap
// file: a bot's own for its lines, and every bot's for a line with no bot.
export function allowedRoots(bots: Iterable<LogBot>, tags: Set<string>, branchmapRoot?: string): RootsFor {
	const all: AllowedRoot[] = []
	const byBot = new Map<string, AllowedRoot[]>()
	for (const bot of bots) {
		const own: AllowedRoot[] = []
		const add = (root: AllowedRoot | null) => {
			if (root) {
				own.push(root)
				all.push(root)
			}
		}
		for (const branch of bot.branchGraph.branches) {
			if (!Status.includeBranch(branch.visibility, tags)) {
				continue
			}
			const server = branch.config && branch.config.streamServer
			if (branch.rootPath) {
				add(toRoot(branch.rootPath, server))
			}
			for (const edge of branch.edgeProperties ? branch.edgeProperties.values() : []) {
				if (typeof edge.lastGoodCLPath === 'string') {
					add(toRoot(edge.lastGoodCLPath, server, true))
				}
			}
		}
		if (branchmapRoot && bot.filename && isBotVisible(bot, tags)) {
			add(toRoot(`${branchmapRoot}/${bot.filename}`, undefined, true))
		}
		byBot.set(bot.branchGraph.botname.toLowerCase(), own)
	}
	// The branch updater syncs the whole branchmap folder at startup, with no bot.
	const folder = branchmapRoot && toRoot(branchmapRoot)
	if (folder) {
		all.push({ ...folder, prefix: `${folder.prefix}/...`, exact: `${folder.exact}/...`, file: true })
	}
	return bot => bot === undefined ? all : byBot.get(bot.toLowerCase()) || []
}

// Admins are never masked: they can read the raw log anyway.
export function viewerRedactor(bots: Iterable<LogBot>, tags: Set<string>, branchmapRoot?: string, gate?: () => PathGate): Redactor {
	if (tags.has(ADMIN_TAG)) {
		return async lines => lines
	}
	return makeRedactor(allowedRoots(bots, tags, branchmapRoot), gate && gate())
}

// What a caller may read, worked out by the bot process (which knows the bots) and applied to the
// store by the web process (which holds every line). Plain data, so it can cross IPC.
export interface LogPlan {
	rings: (string | null)[]
	node?: string
	edge?: string
	maxLevelRank?: number
	levelRanks?: number[]
	since?: number
	epoch?: number
	limit?: number
}

export type LogPlanOutcome =
	{ ok: true, plan: LogPlan } |
	{ ok: false, statusCode: number, message: string }

export async function queryLogs(
	store: LogStore, bots: Iterable<LogBot>, tags: Set<string>, params: LogParams,
	redact: Redactor): Promise<LogOutcome> {

	const planned = planLogQuery(bots, tags, params)
	return planned.ok ? readLogs(store, planned.plan, redact) : planned
}

const planFail = (statusCode: number, message: string): LogPlanOutcome => ({ ok: false, statusCode, message })

// The level and paging part of a plan, which needs no bots.
function planFilters(params: LogParams, rings: (string | null)[]): LogPlanOutcome {
	const fail = planFail

	let maxLevelRank: number | undefined
	if (params.minLevel) {
		if (!isNpmLogLevel(params.minLevel)) {
			return fail(400, `Unknown level '${params.minLevel}'. Try one of: ${Object.keys(NpmLogLevelValues).join(', ')}`)
		}
		maxLevelRank = NpmLogLevelValues[params.minLevel]
	}
	let levelRanks: number[] | undefined
	if (params.levels) {
		if (params.minLevel) {
			return fail(400, 'Use either minLevel or levels, not both')
		}
		levelRanks = []
		for (const level of params.levels.split(',')) {
			if (!isNpmLogLevel(level)) {
				return fail(400, `Unknown level '${level}'. Try one of: ${Object.keys(NpmLogLevelValues).join(', ')}`)
			}
			levelRanks.push(NpmLogLevelValues[level])
		}
	}

	const since = parseNonNegativeInt(params.since)
	const epoch = parseNonNegativeInt(params.epoch)
	const limit = parseNonNegativeInt(params.limit)
	if (since === null || epoch === null || limit === null) {
		return fail(400, 'since, epoch and limit must be non-negative integers')
	}

	const plan: LogPlan = { rings }
	if (maxLevelRank !== undefined) plan.maxLevelRank = maxLevelRank
	if (levelRanks !== undefined) plan.levelRanks = levelRanks
	if (since !== undefined) plan.since = since
	if (epoch !== undefined) plan.epoch = epoch
	if (limit !== undefined) plan.limit = limit
	return { ok: true, plan }
}

function withNodeAndEdge(planned: LogPlanOutcome, node?: string, edge?: string): LogPlanOutcome {
	if (planned.ok) {
		if (node !== undefined) planned.plan.node = node
		if (edge !== undefined) planned.plan.edge = edge
	}
	return planned
}

export function planLogQuery(bots: Iterable<LogBot>, tags: Set<string>, params: LogParams): LogPlanOutcome {
	const fail = planFail

	let rings: (string | null)[]
	let node: string | undefined
	let edge: string | undefined

	const wantsServer = params.server === 'true' || params.server === '1'
	if (wantsServer) {
		if (params.bot || params.node || params.edge) {
			return fail(400, 'Server logs cannot be narrowed by bot, node or edge')
		}
		if (!canSeeServerLogs(tags)) {
			return fail(403, 'You do not have access to server logs')
		}
		rings = [null]
	}
	else if (!params.bot) {
		if (params.node || params.edge) {
			return fail(400, 'A node needs its bot')
		}
		// Every bot the caller can see, plus the server log if they may read it.
		const names = new Set<string>()
		for (const bot of bots) {
			if (isBotVisible(bot, tags)) {
				names.add(bot.branchGraph.botname.toLowerCase())
			}
		}
		rings = [...names]
		if (canSeeServerLogs(tags)) {
			rings.push(null)
		}
	}
	else {
		const bot = findVisibleBot(bots, params.bot, tags)
		if (!bot) {
			return fail(400, `Unknown bot '${params.bot}'`)
		}
		rings = [bot.branchGraph.botname]

		if (params.edge && !params.node) {
			return fail(400, 'An edge needs its node')
		}
		if (params.node) {
			const branches = bot.branchGraph.branches
			const wanted = params.node.toLowerCase()
			const nodeBranch = branches.find(b => b.name.toLowerCase() === wanted)
			if (!nodeBranch) {
				return fail(400, `Unknown node '${params.node}'`)
			}
			node = nodeBranch.name
			if (params.edge) {
				const wantedEdge = params.edge.toLowerCase()
				const target = branches.find(b => b.name.toLowerCase() === wantedEdge)
				if (!target || !(nodeBranch.flowsTo || []).some(to => to.toLowerCase() === wantedEdge)) {
					return fail(400, `Unknown edge '${params.edge}'`)
				}
				edge = target.name
			}
		}
	}

	return withNodeAndEdge(planFilters(params, rings), node, edge)
}

// For an admin while the bot process is down, so there are no bots to check names against: every
// ring in the store is readable, and a node or edge is matched as written.
function planFromStore(store: LogStore, params: LogParams): LogPlanOutcome {
	if (params.server === 'true' || params.server === '1') {
		if (params.bot || params.node || params.edge) {
			return planFail(400, 'Server logs cannot be narrowed by bot, node or edge')
		}
		return planFilters(params, [null])
	}
	if (!params.bot) {
		if (params.node || params.edge) {
			return planFail(400, 'A node needs its bot')
		}
		return planFilters(params, [...store.botKeys(), null])
	}
	if (params.edge && !params.node) {
		return planFail(400, 'An edge needs its node')
	}
	if (!store.botKeys().includes(params.bot.toLowerCase())) {
		return planFail(400, `Unknown bot '${params.bot}'`)
	}
	return withNodeAndEdge(planFilters(params, [params.bot]), params.node || undefined, params.edge || undefined)
}

// `redact` is required: no line leaves this function without passing through it.
export async function readLogs(store: LogStore, plan: LogPlan, redact: Redactor): Promise<{ ok: true, result: LogResult }> {
	let sinceSeq = plan.since
	let reset = false
	// A cursor ahead of the newest line can only come from an earlier run, epoch or not.
	if (sinceSeq !== undefined && ((plan.epoch !== undefined && plan.epoch !== store.epoch) || sinceSeq > store.lastSeq)) {
		sinceSeq = undefined
		reset = true
	}
	const r = store.queryMany(plan.rings, {
		node: plan.node, edge: plan.edge, maxLevelRank: plan.maxLevelRank,
		levelRanks: plan.levelRanks && new Set(plan.levelRanks), sinceSeq, limit: plan.limit })
	const entries = (await redact(r.entries)).map(toView)
	return {
		ok: true,
		result: { entries, nextSince: r.nextSince, more: r.more, gap: r.gap, epoch: store.epoch, reset }
	}
}

type SendMessage = (name: string, args?: any[]) => any

// The web process holds every log line: its own, plus the bot process's, which that process
// forwards (see ContextualLogger.setStoreSink). So getLogs is answered here, from `store`; the bot
// process still decides what the caller may read and masks the paths. While it is down or starting,
// only an admin, who is never masked, can read; anyone else gets its reply (null when absent).
export function answerLogQueriesFrom(store: LogStore, send: SendMessage): SendMessage {
	return (name, args) => name === 'getLogs' ? readLogsVia(store, send, args![0]) : send(name, args)
}

async function readLogsVia(store: LogStore, send: SendMessage, query: any) {
	const planned = await send('planLogQuery', [query])
	if ((!planned || planned.statusCode === 503) && query && (query.tags || '').split(',').includes(ADMIN_TAG)) {
		const fromStore = planFromStore(store, query)
		if (!fromStore.ok) {
			return { statusCode: fromStore.statusCode, message: fromStore.message }
		}
		const outcome = await readLogs(store, fromStore.plan, async lines => lines)
		return { statusCode: 200, message: 'OK', data: outcome.result }
	}
	if (!planned || planned.statusCode !== 200) {
		return planned
	}
	let refused = false
	let refusal: any = null
	const redact: Redactor = async lines => {
		if (lines.length === 0) {
			return lines
		}
		const redacted = await send('redactLogLines', [query, lines])
		if (!redacted || redacted.statusCode !== 200) {
			refused = true
			refusal = redacted || null
			return []
		}
		return redacted.data
	}
	const outcome = await readLogs(store, planned.data, redact)
	if (refused) {
		return refusal
	}
	return { statusCode: 200, message: 'OK', data: outcome.result }
}

// Just what the task list needs of a running Perforce command.
export interface RunningCommand {
	logger: { fields: Readonly<LogFields>, unstored?: boolean }
	cmd: string
	start: Date
}

export interface P4TaskView {
	bot?: string
	node?: string
	edge?: string
	cmd: string
	start: Date
}

// Running Perforce commands, under the same rules as log lines: a command is listed if the
// caller may read its bot's log (or the server log, for one with no bot), and paths are masked by `redact`.
export async function listP4Tasks(
	commands: Iterable<RunningCommand>, bots: Iterable<LogBot>, tags: Set<string>,
	redact: Redactor): Promise<P4TaskView[]> {

	const botList = [...bots]
	const serverAllowed = canSeeServerLogs(tags)
	type TaskLine = Omit<P4TaskView, 'cmd'> & { message: string }
	const lines: TaskLine[] = []
	for (const command of commands) {
		// The log viewer's own lookups, which name other viewers.
		if (command.logger.unstored) {
			continue
		}
		const fields = command.logger.fields
		const line: TaskLine = { message: command.cmd, start: command.start }
		if (fields.bot) {
			const bot = findVisibleBot(botList, fields.bot, tags)
			if (!bot) {
				continue
			}
			line.bot = bot.branchGraph.botname
			if (fields.node) line.node = fields.node
			if (fields.edge) line.edge = fields.edge
		}
		else if (!serverAllowed) {
			continue
		}
		lines.push(line)
	}
	return (await redact(lines))
		.map(({ message, bot, node, edge, start }) => {
			const view: P4TaskView = { cmd: message, start }
			if (bot) view.bot = bot
			if (node) view.node = node
			if (edge) view.edge = edge
			return view
		})
		.sort((a, b) => a.start.getTime() - b.start.getTime())
}
