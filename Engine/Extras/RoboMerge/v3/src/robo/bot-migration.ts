// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * Moving persisted state between bots, declared by `previousBot` in the branchmap of the
 * bot taking it. Renaming a bot, folding a bot into another, carving a new bot out of an
 * existing one and moving nodes between two bots are all this one operation:
 *   - bot level: the default for every node of the bot
 *   - node level: the node's own record and every edge touching it
 *   - edge level: one edge, for an edge between two nodes both bots keep
 * (previousBotForEdge says which bot an edge comes from.)
 *
 * Mongo only. Runs once at startup (robo.ts), after every bot's Settings have loaded and
 * before any NodeBot exists. The old bot may be loaded too, or not: then its records are
 * read straight from the database (one instance per database, so it is not running).
 * Something moves only if the new bot has no state of its own for it and the old bot has,
 * so running it again moves nothing twice. A failed move pauses what it claims with a marked
 * pause, and the next startup moves over that. An edge copy an interrupted move left in the
 * old bot is removed the next time. Branchmaps are trusted: whoever migrates makes sure the
 * old bot no longer declares what moves, and deletes the previousBot lines once the move is
 * done (left in place, a node added later would take whatever the old bot still has for it).
 *
 * Moves are never applied by a live reload: GraphBot.pendingMigrationsIn dry-runs this
 * code and refuses the reload if a restart would move anything.
 */

import { setDefault } from '../common/helper';
import { ContextualLogger } from '../common/logger';
import { BranchGraphInterface, formerNames, previousBotForEdge } from './branch-interfaces';
import { postToRobomergeAlerts } from './notifications';
import { moveBranchMessagesToBot } from './persistedmessages';
import { RoboArgs } from './roboargs';
import { Settings } from './settings';
import { ManualPauseInfo } from './status-types';

/** One node whose own record is claimed from another bot. Names are upper case. */
export interface NodeMove {
	sourceBot: string
	/** node name in the bot doing the claiming */
	node: string
	/** names the node may be persisted under in the old bot, its own name first */
	nodeCandidates: string[]
}

/** One edge whose state is claimed from another bot. Names are upper case. */
export interface EdgeMove extends NodeMove {
	/** edge target name in the bot doing the claiming */
	target: string
	/** names the target may be persisted under in the old bot, its own name first */
	targetCandidates: string[]
}

export interface BotMigrationPlan {
	/** bot doing the claiming, upper case */
	destBot: string
	nodeMoves: NodeMove[]
	edgeMoves: EdgeMove[]
}

/** Slack message records to re-point at the new owning bot, keyed the way the notifier
 *  keys them: cl + (target branch, or failure kind for node-level blockages). */
export interface SlackMessageMove {
	sourceBot: string
	oldBranchName: string
	newBranchName: string
	cls: number[]
}

export interface BotMigrationOutcome {
	/** node records in the destination object that changed */
	changedDestNodes: string[]
	/** source bot -> node records that changed and must be re-saved */
	changedSourceNodes: Map<string, string[]>
	/** source bot -> node records that are now empty and can be deleted */
	removedSourceNodes: Map<string, string[]>
	slackMoves: SlackMessageMove[]
	/** what moves, one line each; also what a reload would have to wait for */
	changes: string[]
	/** old copies removed after an interrupted move, one line each; a reload need not wait */
	tidied: string[]
	/** claimed bots whose records could not be read: nothing can be moved from them */
	unreadable: string[]
	/** for the summary */
	moved: { nodes: number, edges: number, from: Set<string> }
}

/** A bot participating in the migration pass. */
export interface MigrationBot {
	settings: Settings
	branchGraph: BranchGraphInterface
}

/** Records of claimed bots this instance does not load, by upper case name, read from the
 *  database (null if they could not be read). */
export type UnloadedBots = Map<string, Settings | null>

/** Node record fields that are not the node's own state: its edges, its conflicts (they move
 *  by what they block), queued reconsiders and unblocks (each names one edge and goes with it). */
const NOT_NODE_STATE = ['edges', 'conflicts', 'version', 'queuedCls', 'edgesQueuedToUnblock']

/** Owner of the pause put on what a failed move claims (pauseClaimed). A record carrying it
 *  holds nothing of its own beyond what NodeBot/EdgeBot.start added, so the next startup moves
 *  over it, or just lifts the pause if the old bot turns out to have nothing for it. Unpausing
 *  removes the mark: the node or edge then keeps going from where it is, and no later move
 *  touches it. */
export const FAILED_MOVE_PAUSE_OWNER = 'robomerge (state move failed)'

function isFailedMovePlaceholder(record: any) {
	return record?.pause?.manual_pause?.owner === FAILED_MOVE_PAUSE_OWNER
}

function nodeHasState(record: any) {
	return !!record && typeof record === 'object' && !isFailedMovePlaceholder(record)
		&& Object.keys(record).some(field => !NOT_NODE_STATE.includes(field))
}

/** An edge record holding anything worth keeping, a pause included. */
export function edgeRecordHasState(edge: any) {
	return !!edge && typeof edge === 'object' && !isFailedMovePlaceholder(edge) && Object.keys(edge).length > 0
}

/** Build the migration plan from a branch graph. `canonical` maps a bot alias to the
 *  bot's own name, so declarations using either agree. */
export function planFromBranchGraph(branchGraph: BranchGraphInterface,
	canonical: (bot: string) => string = bot => bot.toUpperCase()): BotMigrationPlan {

	const destBot = branchGraph.botname.toUpperCase()
	const ownNames = new Set([destBot, ...(branchGraph.config?.aliases || []).map(alias => alias.toUpperCase())])
	// A rename may keep the old name as an alias of this bot; it still names the old bot.
	const declaredOld = (branchGraph.config?.previousBot || '').toUpperCase()
	// a bot naming itself claims nothing
	const oldName = declaredOld === destBot ? '' : declaredOld
	const canon = (bot: string) => {
		const name = canonical(bot)
		return bot.toUpperCase() === oldName && name === destBot ? oldName : name
	}
	const isOwn = (bot: string) => bot !== oldName && (ownNames.has(bot) || canonical(bot) === destBot)
	const plan: BotMigrationPlan = { destBot, nodeMoves: [], edgeMoves: [] }

	// The bot level comes last: a node's own previousBot decides for every edge touching it.
	const botLevel = branchGraph.config?.previousBot || ''
	for (const branch of branchGraph.branches) {
		const nodePrevious = branch.config.previousBot || botLevel
		const nodeSource = nodePrevious ? canon(nodePrevious) : ''
		if (nodeSource && !isOwn(nodeSource)) {
			plan.nodeMoves.push({ sourceBot: nodeSource, node: branch.upperName, nodeCandidates: formerNames(branch) })
		}
		for (const flow of branch.flowsTo) {
			const targetBranch = branchGraph.getBranch(flow)
			const edgeSource = targetBranch && (previousBotForEdge(branch, targetBranch) || botLevel.toUpperCase())
			if (!targetBranch || !edgeSource || isOwn(canon(edgeSource))) {
				continue
			}
			plan.edgeMoves.push({ sourceBot: canon(edgeSource), node: branch.upperName, target: targetBranch.upperName,
				nodeCandidates: formerNames(branch), targetCandidates: formerNames(targetBranch) })
		}
	}
	return plan
}

/** A node record with nothing left in it but its version stamp. */
function recordIsEmpty(record: any) {
	for (const key of Object.keys(record)) {
		const value = record[key]
		if (key === 'version' || (key === 'edges' && value && Object.keys(value).length === 0)
			|| (['conflicts', 'queuedCls', 'edgesQueuedToUnblock'].includes(key) && Array.isArray(value) && value.length === 0)) {
			continue
		}
		return false
	}
	return true
}

/** First candidate name that has a record in the source object. */
function findSourceRecord(source: { [key: string]: any }, candidates: string[]) {
	for (const name of candidates) {
		if (source[name] && typeof source[name] === 'object') {
			return { name, record: source[name] }
		}
	}
	return null
}

/**
 * Move the state the plan claims from the source objects into the destination object, in
 * place. Pure (no I/O): the caller persists what the outcome reports.
 *
 *   node move: every key except `edges` and `conflicts`, plus conflicts with no
 *              targetBranchName (node-level blockages, e.g. syntax errors)
 *   edge move: `edges[target]`, plus the conflicts, queued reconsiders and queued unblocks
 *              for that target
 * Moved conflicts take the destination's names. Nothing is taken that the destination
 * already has state for, which is what makes running it again harmless (and lets a bot
 * folded into another keep its own view of the streams both had).
 */
export function applyBotMigration(plan: BotMigrationPlan, destObject: { [key: string]: any },
	sources: Map<string, { [key: string]: any } | null>): BotMigrationOutcome {

	const outcome: BotMigrationOutcome = {
		changedDestNodes: [],
		changedSourceNodes: new Map(),
		removedSourceNodes: new Map(),
		slackMoves: [],
		changes: [],
		tidied: [],
		unreadable: [],
		moved: { nodes: 0, edges: 0, from: new Set() }
	}
	const changedDest = new Set<string>()
	const touchedSource = new Map<string, Set<string>>()
	const destRecordFor = (node: string) => destObject[node] || (destObject[node] = {})

	const sourceFor = (bot: string) => {
		const source = sources.get(bot)
		if (!source && outcome.unreadable.indexOf(bot) < 0) {
			outcome.unreadable.push(bot)
		}
		return source
	}

	const recordSlackMove = (sourceBot: string, oldKey: string, newKey: string, cl: number) => {
		const existing = outcome.slackMoves.find(move =>
			move.sourceBot === sourceBot && move.oldBranchName === oldKey && move.newBranchName === newKey)
		if (existing) {
			existing.cls.push(cl)
		}
		else {
			outcome.slackMoves.push({ sourceBot, oldBranchName: oldKey, newBranchName: newKey, cls: [cl] })
		}
	}

	const moveConflicts = (sourceBot: string, sourceRecord: any, destRecord: any,
		belongsToMove: (conflict: any) => boolean, newTarget: string | undefined, newNode: string) => {

		if (!Array.isArray(sourceRecord.conflicts)) {
			return
		}
		const moved = sourceRecord.conflicts.filter(belongsToMove)
		if (moved.length === 0) {
			return
		}
		sourceRecord.conflicts = sourceRecord.conflicts.filter((conflict: any) => !belongsToMove(conflict))
		for (const conflict of moved) {
			const oldKey = (conflict.targetBranchName || conflict.kind || '').toUpperCase()
			if (newTarget) {
				conflict.targetBranchName = newTarget
			}
			conflict.blockedBranchName = newNode
			delete conflict.heldForMove
			const newKey = (conflict.targetBranchName || conflict.kind || '').toUpperCase()
			if (typeof conflict.cl === 'number' && oldKey) {
				recordSlackMove(sourceBot, oldKey, newKey, conflict.cl)
			}
		}
		destRecord.conflicts = [...(destRecord.conflicts || []), ...moved]
	}

	// Queued reconsiders and queued unblocks are kept on the node but name one edge: they go with it.
	const moveQueued = (sourceRecord: any, destRecord: any, targetCandidates: string[], newTarget: string) => {
		const forEdge = (name: any) => typeof name === 'string' && targetCandidates.indexOf(name.toUpperCase()) >= 0
		if (Array.isArray(sourceRecord.queuedCls) && sourceRecord.queuedCls.some((queued: any) => forEdge(queued?.targetBranchName))) {
			const moving = sourceRecord.queuedCls.filter((queued: any) => forEdge(queued?.targetBranchName))
			sourceRecord.queuedCls = sourceRecord.queuedCls.filter((queued: any) => !forEdge(queued?.targetBranchName))
			destRecord.queuedCls = [...(destRecord.queuedCls || []),
				...moving.map((queued: any) => ({ ...queued, targetBranchName: newTarget }))]
		}
		if (Array.isArray(sourceRecord.edgesQueuedToUnblock) && sourceRecord.edgesQueuedToUnblock.some(forEdge)) {
			sourceRecord.edgesQueuedToUnblock = sourceRecord.edgesQueuedToUnblock.filter((name: any) => !forEdge(name))
			if ((destRecord.edgesQueuedToUnblock || []).indexOf(newTarget) < 0) {
				destRecord.edgesQueuedToUnblock = [...(destRecord.edgesQueuedToUnblock || []), newTarget]
			}
		}
	}

	const took = (sourceBot: string, sourceNode: string, destNode: string) => {
		setDefault(touchedSource, sourceBot, new Set<string>()).add(sourceNode)
		changedDest.add(destNode)
		outcome.moved.from.add(sourceBot)
	}

	// The old bot has nothing for this claim, so a failed move's placeholder holds nothing to
	// wait for: lift its pause, and the node or edge starts as any new one would.
	const liftPlaceholder = (record: any, destNode: string, what: string, sourceBot: string) => {
		if (isFailedMovePlaceholder(record)) {
			// only the pause: a blockage raised meanwhile stays, with its conflict
			delete record.pause.manual_pause
			changedDest.add(destNode)
			outcome.tidied.push(`${what}: lifted the pause of a failed move, ${sourceBot} has nothing to move`)
		}
	}

	const lastClOf = (edge: any, nodeRecord: any) => typeof edge?.lastCl === 'number' ? edge.lastCl
		: typeof nodeRecord?.lastCl === 'number' ? nodeRecord.lastCl : undefined

	// Node records first: an edge with no lastCl of its own starts from its node's.
	for (const move of plan.nodeMoves) {
		const source = sourceFor(move.sourceBot)
		const found = source && findSourceRecord(source, move.nodeCandidates)
		if (source && (!found || !nodeHasState(found.record))) {
			liftPlaceholder(destObject[move.node], move.node, `Node ${move.node}`, move.sourceBot)
		}
		if (!found || !nodeHasState(found.record) || nodeHasState(destObject[move.node])) {
			continue
		}
		const destRecord = destRecordFor(move.node)
		// all the destination can have here is a failed move's placeholder
		for (const field of Object.keys(destRecord)) {
			if (!NOT_NODE_STATE.includes(field)) {
				delete destRecord[field]
			}
		}
		// Its placeholder edges started from head when the node had no lastCl. Those with
		// nothing to move start from the moved node's lastCl instead, as they would have.
		for (const edge of Object.values(destRecord.edges || {})) {
			if (isFailedMovePlaceholder(edge)) {
				delete (edge as any).lastCl
			}
		}
		for (const field of Object.keys(found.record)) {
			if (!NOT_NODE_STATE.includes(field)) {
				destRecord[field] = found.record[field]
				delete found.record[field]
			}
		}
		// a reconsider of the whole node names no edge, so it goes with the node
		if (Array.isArray(found.record.queuedCls) && found.record.queuedCls.some((queued: any) => !queued?.targetBranchName)) {
			destRecord.queuedCls = [...(destRecord.queuedCls || []), ...found.record.queuedCls.filter((queued: any) => !queued?.targetBranchName)]
			found.record.queuedCls = found.record.queuedCls.filter((queued: any) => queued?.targetBranchName)
		}
		// node-level blockages have no target branch, so they belong to the node
		moveConflicts(move.sourceBot, found.record, destRecord, conflict => !conflict.targetBranchName, undefined, move.node)
		took(move.sourceBot, found.name, move.node)
		outcome.moved.nodes++
		outcome.changes.push(`Node ${move.node}: state moves from ${move.sourceBot} (lastCl ${destRecord.lastCl})`)
	}

	for (const move of plan.edgeMoves) {
		const source = sourceFor(move.sourceBot)
		const found = source && findSourceRecord(source, move.nodeCandidates)
		const sourceTarget = found && found.record.edges
			&& move.targetCandidates.find(name => edgeRecordHasState(found.record.edges[name]))
		const destEdge = destObject[move.node]?.edges?.[move.target]
		if (source && !sourceTarget) {
			liftPlaceholder(destEdge, move.node, `Edge ${move.node} -> ${move.target}`, move.sourceBot)
		}
		if (!found || !sourceTarget) {
			continue
		}
		const sourceEdge = found.record.edges[sourceTarget]
		const forTarget = (conflict: any) => typeof conflict.targetBranchName === 'string'
			&& move.targetCandidates.indexOf(conflict.targetBranchName.toUpperCase()) >= 0
		if (edgeRecordHasState(destEdge)) {
			// A move interrupted after the new bot's records were written leaves the old copy
			// behind. If it has not moved on since, take it and the conflicts both have out of
			// the old bot, which would otherwise close them in the old Slack threads. (An edge
			// that never processed a change goes by its node's lastCl.)
			const sourceLastCl = lastClOf(sourceEdge, found.record)
			const destLastCl = lastClOf(destEdge, destObject[move.node])
			if (sourceLastCl !== undefined && destLastCl !== undefined && sourceLastCl <= destLastCl) {
				delete found.record.edges[sourceTarget]
				const destConflicts: any[] = Array.isArray(destObject[move.node].conflicts) ? destObject[move.node].conflicts : []
				const isCopy = (conflict: any) => forTarget(conflict) && destConflicts.some(other => other.cl === conflict.cl
					&& String(other.targetBranchName || '').toUpperCase() === move.target)
				if (Array.isArray(found.record.conflicts)) {
					for (const conflict of found.record.conflicts.filter(isCopy)) {
						recordSlackMove(move.sourceBot, conflict.targetBranchName.toUpperCase(), move.target, conflict.cl)
					}
					found.record.conflicts = found.record.conflicts.filter((conflict: any) => !isCopy(conflict))
				}
				setDefault(touchedSource, move.sourceBot, new Set<string>()).add(found.name)
				outcome.moved.from.add(move.sourceBot)
				outcome.tidied.push(`Edge ${move.node} -> ${move.target}: removed the copy ${move.sourceBot} kept`)
			}
			continue
		}
		const destRecord = destRecordFor(move.node)
		// Conflicts the new bot raised on a failed move's placeholder edge (a reconsider can run
		// while it is paused) belong to the state being replaced.
		if (isFailedMovePlaceholder(destEdge) && Array.isArray(destRecord.conflicts)) {
			destRecord.conflicts = destRecord.conflicts.filter((conflict: any) =>
				String(conflict.targetBranchName || '').toUpperCase() !== move.target)
		}
		// An edge that never processed a change has no lastCl: in the old bot it would have
		// started from its node's, so it does here too rather than from head.
		if (typeof sourceEdge.lastCl !== 'number') {
			const nodeLastCl = typeof found.record.lastCl === 'number' ? found.record.lastCl : destRecord.lastCl
			if (typeof nodeLastCl === 'number') {
				sourceEdge.lastCl = nodeLastCl
			}
		}
		destRecord.edges = { ...(destRecord.edges || {}), [move.target]: sourceEdge }
		delete found.record.edges[sourceTarget]
		moveConflicts(move.sourceBot, found.record, destRecord, forTarget, move.target, move.node)
		moveQueued(found.record, destRecord, move.targetCandidates, move.target)
		// No lastCl is invented for the node: NodeBot.start sets a missing one to head, and
		// tick then scans from the lowest edge lastCl.
		took(move.sourceBot, found.name, move.node)
		outcome.moved.edges++
		outcome.changes.push(`Edge ${move.node} -> ${move.target}: state moves from ${move.sourceBot} ` +
			`(lastCl ${typeof sourceEdge.lastCl === 'number' ? sourceEdge.lastCl : 'none'})`)
	}

	for (const [bot, nodes] of touchedSource) {
		const source = sources.get(bot)!
		for (const node of nodes) {
			const list = recordIsEmpty(source[node]) ? outcome.removedSourceNodes : outcome.changedSourceNodes
			setDefault(list, bot, [] as string[]).push(node)
			if (list === outcome.removedSourceNodes) {
				delete source[node]
			}
		}
	}
	outcome.changedDestNodes = [...changedDest]
	return outcome
}

/** Deep copy that keeps Dates, so re-saving a record does not turn them into strings.
 *  Drops undefined and functions, as a JSON round trip would. */
function cloneRecord(value: any): any {
	if (value instanceof Date) {
		return new Date(value.getTime())
	}
	if (Array.isArray(value)) {
		return value.map(item => item === undefined || typeof item === 'function' ? null : cloneRecord(item))
	}
	if (value && typeof value === 'object') {
		const copy: { [key: string]: any } = {}
		for (const key of Object.keys(value)) {
			if (value[key] !== undefined && typeof value[key] !== 'function') {
				copy[key] = cloneRecord(value[key])
			}
		}
		return copy
	}
	return value
}

/** Node records by name, deep cloned so a failed write leaves nothing half applied. */
function cloneNamedRecords(object: { [key: string]: any }, names: Iterable<string>) {
	const clone: { [key: string]: any } = {}
	for (const name of names) {
		if (object[name] !== undefined) {
			clone[name] = cloneRecord(object[name])
		}
	}
	return clone
}

/** Bots by name and alias. A bot's own name always wins over another bot's alias. */
function botsByName(bots: MigrationBot[]) {
	const byName = new Map<string, MigrationBot>()
	for (const bot of bots) {
		byName.set(bot.branchGraph.botname.toUpperCase(), bot)
	}
	for (const bot of bots) {
		// A renamed bot may keep its old name as an alias, but in previousBot that name still
		// means the old bot's records.
		const oldName = (bot.branchGraph.config?.previousBot || '').toUpperCase()
		for (const alias of (bot.branchGraph.config?.aliases || [])) {
			if (alias.toUpperCase() !== oldName && !byName.has(alias.toUpperCase())) {
				byName.set(alias.toUpperCase(), bot)
			}
		}
	}
	return byName
}

/** The bot's plan with bot names made canonical, and each candidate name also resolved
 *  through the old bot's graph when it is loaded (its own name for the node first). */
function resolvedPlan(bot: MigrationBot, byName: Map<string, MigrationBot>) {
	const canonical = (name: string) => (byName.get(name.toUpperCase())?.branchGraph.botname || name).toUpperCase()
	const plan = planFromBranchGraph(bot.branchGraph, canonical)
	const resolve = (sourceBotName: string, names: string[]) => {
		const sourceBot = byName.get(sourceBotName)
		return sourceBot ? [...new Set(names.flatMap(candidate =>
			[sourceBot.branchGraph.getBranch(candidate)?.upperName || candidate, candidate]))] : names
	}
	for (const move of plan.nodeMoves) {
		move.nodeCandidates = resolve(move.sourceBot, move.nodeCandidates)
	}
	for (const move of plan.edgeMoves) {
		move.nodeCandidates = resolve(move.sourceBot, move.nodeCandidates)
		move.targetCandidates = resolve(move.sourceBot, move.targetCandidates)
	}
	return plan
}

/** One bot's plan applied to clones of the records involved. */
interface PreparedMigration {
	plan: BotMigrationPlan
	/** clones of the source records the plan names, by source bot */
	sources: Map<string, { [key: string]: any } | null>
	/** where each source's records live, for writing them back */
	sourceSettings: Map<string, Settings>
	destClone: { [key: string]: any }
	outcome: BotMigrationOutcome
}

function prepareMigration(bot: MigrationBot, byName: Map<string, MigrationBot>, unloaded: UnloadedBots)
	: PreparedMigration | null {

	const destBot = bot.branchGraph.botname.toUpperCase()
	const plan = resolvedPlan(bot, byName)
	const moves = [...plan.nodeMoves, ...plan.edgeMoves]
	if (moves.length === 0) {
		return null
	}

	const wanted = [...new Set(moves.flatMap(move => move.nodeCandidates))]
	const sources = new Map<string, { [key: string]: any } | null>()
	const sourceSettings = new Map<string, Settings>()
	for (const name of new Set(moves.map(move => move.sourceBot))) {
		const loaded = byName.get(name)
		const settings = loaded ? (loaded.branchGraph.botname.toUpperCase() === destBot ? null : loaded.settings) : unloaded.get(name)
		if (settings) {
			sources.set(name, cloneNamedRecords(settings.object, wanted))
			sourceSettings.set(name, settings)
		}
	}
	const destClone = cloneNamedRecords(bot.settings.object, moves.map(move => move.node))
	return { plan, sources, sourceSettings, destClone, outcome: applyBotMigration(plan, destClone, sources) }
}

function outcomeWritesAnything(outcome: BotMigrationOutcome) {
	return outcome.changedDestNodes.length > 0 || outcome.changedSourceNodes.size > 0 || outcome.removedSourceNodes.size > 0
}

/** Names of bots `bots` claim from that are not among `loaded`: their records have to be
 *  read from the database (loadUnloadedBots) before a move or a dry run. */
export function unloadedSourcesOf(bots: MigrationBot[], loaded: MigrationBot[]) {
	const byName = botsByName(loaded)
	const names = new Set<string>()
	for (const bot of bots) {
		const plan = resolvedPlan(bot, byName)
		for (const move of [...plan.nodeMoves, ...plan.edgeMoves]) {
			if (!byName.has(move.sourceBot)) {
				names.add(move.sourceBot)
			}
		}
	}
	return names
}

/** Read the records of bots this instance does not load. Null for any that fail. */
export async function loadUnloadedBots(names: Iterable<string>, logger: ContextualLogger): Promise<UnloadedBots> {
	const unloaded: UnloadedBots = new Map()
	for (const name of names) {
		try {
			unloaded.set(name, await Settings.LoadRecordsOnly(name, logger))
		}
		catch (err) {
			logger.printException(err, `Could not read the persisted state of bot ${name}`)
			unloaded.set(name, null)
		}
	}
	return unloaded
}

/**
 * What a restart would move into `dest`, one line each, against the state this process
 * holds now; empty if nothing. Nothing is changed. `unloaded`: records of claimed bots this
 * process does not load (loadUnloadedBots); the caller deals with any it could not read.
 */
export function pendingBotMigrations(dest: MigrationBot, otherBots: MigrationBot[], unloaded: UnloadedBots = new Map()) {
	const destBot = dest.branchGraph.botname.toUpperCase()
	const others = otherBots.filter(bot => bot.branchGraph.botname.toUpperCase() !== destBot)
	const prepared = prepareMigration(dest, botsByName(others), unloaded)
	if (!prepared) {
		return []
	}
	return prepared.outcome.changes
}

/** What `branchGraph` (another bot's) still claims from the bot called any of `oldBotNames`:
 *  claims it already has state for are done, given its records (`claimerRecords`). Names
 *  given to claimsNode/claimsEdge are the old bot's (any alias or former name). */
export function claimsOn(branchGraph: BranchGraphInterface, oldBotNames: Set<string>, claimerRecords: { [key: string]: any } = {}) {
	const key = [...oldBotNames][0]
	const plan = planFromBranchGraph(branchGraph, bot => oldBotNames.has(bot.toUpperCase()) ? key : bot.toUpperCase())
	const named = (candidates: string[], names: string[]) => names.some(name => candidates.indexOf(name.toUpperCase()) >= 0)
	const nodeMoves = plan.nodeMoves.filter(move => move.sourceBot === key && !nodeHasState(claimerRecords[move.node]))
	const edgeMoves = plan.edgeMoves.filter(move => move.sourceBot === key
		&& !edgeRecordHasState(claimerRecords[move.node]?.edges?.[move.target]))
	return {
		/** the node's record, or any edge from it */
		claimsNode: (names: string[]) => [...nodeMoves, ...edgeMoves].some(move => named(move.nodeCandidates, names)),
		claimsEdge: (nodeNames: string[], targetNames: string[]) => edgeMoves.some(move =>
			named(move.nodeCandidates, nodeNames) && named(move.targetCandidates, targetNames))
	}
}

/** Slack channels a bot posts conflicts to; moved Slack records outside these (other than
 *  direct messages, whose audience is the conflict's owner) stay put. */
function slackChannelsOf(branchGraph: BranchGraphInterface) {
	const channels = new Set<string>()
	const add = (channel?: string) => channel && channels.add(channel)
	add(branchGraph.config.slackChannel)
	for (const branch of branchGraph.branches) {
		add(branch.config.additionalSlackChannelForBlockages)
		for (const edgeProps of branch.edgeProperties.values()) {
			add(edgeProps.additionalSlackChannel)
		}
	}
	return [...channels]
}

function alert(logger: ContextualLogger, message: string) {
	logger.warn(message)
	postToRobomergeAlerts(message).catch(err => logger.printException(err, 'Could not post migration alert'))
}

/** Moves are written exactly when everything else is: not with NOSAVE. Preview mode writes
 *  bot state as usual, so a move it only made in memory would be half persisted (the new
 *  bot's records saved, the old bot's never trimmed). Read-only use needs NOSAVE. */
function mayWrite(settings: Settings) {
	return settings.enableSave
}

/**
 * Apply every cross-bot move declared by the bots this instance loads. Called once at
 * startup from robo.ts, after all Settings are loaded and before any NodeBot is created,
 * so nothing live holds a record being changed. Never throws: if a bot's moves fail, what
 * it claims is paused rather than started from scratch, and an alert says so.
 */
export async function migrateBetweenBots(bots: MigrationBot[], logger: ContextualLogger) {
	const migrationLogger = logger.createChild('Migration')
	const byName = botsByName(bots)
	releaseHeldConflicts(bots)
	const withPlans = bots.filter(bot => {
		const plan = resolvedPlan(bot, byName)
		return plan.nodeMoves.length + plan.edgeMoves.length > 0
	})
	if (withPlans.length === 0) {
		return
	}
	if (!RoboArgs.useMongo) {
		// A validation error would take the whole service down, so warn and skip instead.
		migrationLogger.warn(`previousBot is declared by ${withPlans.map(bot => bot.branchGraph.botname).join(', ')} ` +
			`but this instance does not use MongoDB; cross-bot state moves are database only and have been skipped.`)
		return
	}

	const failed = (bot: MigrationBot, why: string) => {
		pauseClaimed(bot, byName)
		alert(migrationLogger, `RoboMerge bot ${bot.branchGraph.botname}: could not move persisted state from other ` +
			`bots (${why}). What it claims starts paused rather than from scratch; restart to retry, and check MongoDB health.`)
	}

	try {
		const unloaded = await loadUnloadedBots(unloadedSourcesOf(bots, bots), migrationLogger)

		// Settings.CreateAsync ends with a save of every record that nobody waits for. Let those
		// land first, or a late one could put back a record we delete or overwrite one we move.
		for (const bot of bots) {
			if (!await bot.settings.waitForPendingSaves()) {
				withPlans.forEach(planned => failed(planned, `the startup save of ${bot.branchGraph.botname} did not finish`))
				return
			}
		}

		const summary: string[] = []
		for (const bot of withPlans) {
			try {
				const line = await migrateOneBot(bot, byName, unloaded, migrationLogger)
				if (line) {
					summary.push(line)
				}
			}
			catch (err) {
				migrationLogger.printException(err, `Cross-bot state moves for ${bot.branchGraph.botname} failed`)
				failed(bot, String(err))
			}
		}
		if (summary.length > 0) {
			alert(migrationLogger, `RoboMerge moved persisted state between bots at startup:\n` + summary.map(line => `- ${line}`).join('\n'))
		}
	}
	catch (err) {
		migrationLogger.printException(err, 'Cross-bot state moves failed')
		withPlans.forEach(bot => failed(bot, String(err)))
	}
}

/** Returns a summary line when something moved. */
async function migrateOneBot(bot: MigrationBot, byName: Map<string, MigrationBot>, unloaded: UnloadedBots,
	logger: ContextualLogger) {

	const destBot = bot.branchGraph.botname.toUpperCase()
	// prepared now, against the records as earlier bots' moves left them
	const prepared = prepareMigration(bot, byName, unloaded)
	if (!prepared) {
		return null
	}
	const { sourceSettings, destClone, sources, outcome } = prepared
	if (outcome.unreadable.length > 0) {
		throw new Error(`the persisted state of ${outcome.unreadable.join(', ')} could not be read`)
	}
	if (!outcomeWritesAnything(outcome)) {
		return null
	}
	for (const line of [...outcome.changes, ...outcome.tidied]) {
		logger.info(`${destBot}: ${line}`)
	}
	const summary = `${destBot} took ${outcome.moved.nodes} node(s) and ${outcome.moved.edges} edge(s) from ` +
		[...outcome.moved.from].join(', ') +
		(outcome.tidied.length > 0 ? `, and removed ${outcome.tidied.length} copy(ies) left by an interrupted move` : '')

	if (!mayWrite(bot.settings)) {
		// apply in memory so a test or preview instance behaves like the real thing
		commitClones(bot, sourceSettings, destClone, sources, outcome)
		return `${summary} (in memory only: this instance does not write)`
	}

	// Write the destination records FIRST and read them back. Only once the new owner is
	// durable is the state taken from the old owner, so a failure before this point leaves
	// the old bot's records as they were. Each verified record goes live at once: if a later
	// one fails, pauseClaimed must not pause it and NodeBot.start must not save over it.
	for (const node of outcome.changedDestNodes) {
		if (!await bot.settings.saveNodeRecordVerified(node, destClone[node])) {
			throw new Error(`could not verify the moved record ${destBot}:${node} in the database`)
		}
		bot.settings.object[node] = destClone[node]
	}
	commitClones(bot, sourceSettings, destClone, sources, outcome)

	// The new owner has the state. Tidying the old bot's records is best effort: a copy left
	// behind is not used, and the next startup leaves it alone because the new bot has state.
	const failures: string[] = []
	for (const [sourceName, nodes] of outcome.changedSourceNodes) {
		const settings = sourceSettings.get(sourceName)!
		for (const node of nodes) {
			if (!await settings.saveNodeRecordVerified(node, settings.object[node])) {
				failures.push(`re-save ${sourceName}'s record for ${node}`)
			}
		}
	}
	for (const [sourceName, nodes] of outcome.removedSourceNodes) {
		const settings = sourceSettings.get(sourceName)!
		for (const node of nodes) {
			try {
				await settings.deleteNodeRecord(node)
			}
			catch (err) {
				failures.push(`remove ${sourceName}'s emptied record for ${node} (${err})`)
			}
		}
	}

	// Match on the moved conflicts' cls rather than the branch alone: the old bot may still
	// have other edges into the same target, and their messages stay put.
	const channels = slackChannelsOf(bot.branchGraph)
	for (const slackMove of outcome.slackMoves) {
		try {
			await moveBranchMessagesToBot(sourceSettings.get(slackMove.sourceBot)!.botname, bot.settings.botname,
				slackMove.oldBranchName, slackMove.newBranchName, slackMove.cls, channels, (msg: string) => logger.info(msg))
		}
		catch (err) {
			failures.push(`re-point the Slack threads for ${slackMove.newBranchName} (${err})`)
		}
	}

	if (failures.length > 0) {
		alert(logger, `RoboMerge bot ${destBot}: the state moved, but some tidying afterwards failed: could not ` +
			`${failures.join('; ')}. Old copies are not used; Slack threads not re-pointed get new messages instead.`)
	}
	return summary
}

/** Promote the applied clones into the live in-memory objects. */
function commitClones(destBot: MigrationBot, sourceSettings: Map<string, Settings>,
	destClone: { [key: string]: any }, sources: Map<string, { [key: string]: any } | null>,
	outcome: BotMigrationOutcome) {

	for (const node of outcome.changedDestNodes) {
		destBot.settings.object[node] = destClone[node]
	}
	for (const [bot, source] of sources) {
		const settings = sourceSettings.get(bot)!
		for (const node of (outcome.changedSourceNodes.get(bot) || [])) {
			settings.object[node] = source![node]
		}
		for (const node of (outcome.removedSourceNodes.get(bot) || [])) {
			delete settings.object[node]
		}
	}
}

/** The move failed: pause what `bot` claims and has no state for yet, in memory before any
 *  NodeBot exists (they persist it), so nothing starts from scratch while the old bot still
 *  has the state. An ordinary pause: unpausing starts it from scratch, as anyone may choose. */
function pauseClaimed(bot: MigrationBot, byName: Map<string, MigrationBot>) {
	try {
		const object = bot.settings.object
		const plan = resolvedPlan(bot, byName)
		const record = (node: string) => object[node] || (object[node] = {})
		const pause = (entry: any) => {
			// the old bot is not named: this bot's audience may not be allowed to see it
			const manual_pause: ManualPauseInfo = { type: 'manual-lock', owner: FAILED_MOVE_PAUSE_OWNER, startedAt: new Date(),
				message: `Its persisted state could not be moved here from another bot at startup; restart to retry. ` +
					`Unpausing runs it from where it stands, and no later restart moves anything over it.` }
			entry.pause = { ...(entry.pause || {}), manual_pause }
		}
		for (const move of plan.nodeMoves) {
			if (!nodeHasState(object[move.node])) {
				pause(record(move.node))
			}
		}
		for (const move of plan.edgeMoves) {
			const edges = record(move.node).edges || (record(move.node).edges = {})
			if (!edgeRecordHasState(edges[move.target])) {
				const edge = edges[move.target] || (edges[move.target] = {})
				// An edge on a node this bot already runs would otherwise start from wherever the
				// node is when the pause is lifted, skipping what landed in between.
				if (typeof edge.lastCl !== 'number' && typeof object[move.node].lastCl === 'number' && nodeHasState(object[move.node])) {
					edge.lastCl = object[move.node].lastCl
				}
				pause(edge)
			}
			holdConflicts(move, byName.get(move.sourceBot), bot)
		}
	}
	catch {
		// only reached if planning itself fails, which the caller has already reported
	}
}

/** Marks the conflicts a failed edge move claims in a loaded old bot, so that bot (which no
 *  longer has the edge) does not close them before the retry moves them. Startup clears the
 *  marks first (releaseHeldConflicts), so an abandoned move closes them as usual. */
function holdConflicts(move: EdgeMove, source: MigrationBot | undefined, dest: MigrationBot) {
	if (!source || source === dest) {
		return
	}
	const found = findSourceRecord(source.settings.object, move.nodeCandidates)
	for (const conflict of (Array.isArray(found?.record.conflicts) ? found!.record.conflicts : [])) {
		if (typeof conflict.targetBranchName === 'string' && move.targetCandidates.indexOf(conflict.targetBranchName.toUpperCase()) >= 0) {
			conflict.heldForMove = true
		}
	}
}

function releaseHeldConflicts(bots: MigrationBot[]) {
	for (const bot of bots) {
		for (const record of Object.values(bot.settings.object)) {
			for (const conflict of (Array.isArray((record as any)?.conflicts) ? (record as any).conflicts : [])) {
				delete conflict.heldForMove
			}
		}
	}
}
/**
 * One startup's moves applied in memory only, leaving the records as a restart would. For
 * tests: `unloaded` stands in for the records of bots not loaded, read from the database.
 * Returns each claiming bot's outcome.
 */
export function runStartupMovesInMemory(bots: MigrationBot[], unloaded: UnloadedBots) {
	const byName = botsByName(bots)
	const outcomes = new Map<string, BotMigrationOutcome>()
	for (const bot of bots) {
		const prepared = prepareMigration(bot, byName, unloaded)
		if (!prepared) {
			continue
		}
		outcomes.set(bot.branchGraph.botname.toUpperCase(), prepared.outcome)
		if (outcomeWritesAnything(prepared.outcome)) {
			commitClones(bot, prepared.sourceSettings, prepared.destClone, prepared.sources, prepared.outcome)
		}
	}
	return outcomes
}
