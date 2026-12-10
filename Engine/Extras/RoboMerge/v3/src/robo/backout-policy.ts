// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Whether the user-facing backout facility is permitted for a changelist, and for the
// caller. Two independent things live here:
//
//  - Is backout disabled by config? Bot-wide (BotConfig.enableBackout) or per-node
//    (NodeOptions.enableBackout). Default is enabled -- only an explicit `false` disables.
//  - Is this caller authorized? Either they can see a RoboMerge branch that manages every
//    file in the changelist (backoutDecision), or their own Perforce account reaches it at
//    all (callerHasPerforceAccess). The Perforce check only ever widens access, and never
//    overrides a config disable -- authorizeBackout composes the two.

import { ContextualLogger, sanitizeError } from '../common/logger'
import { PerforceContext } from '../common/perforce'
import { GraphBot } from './graphbot'
import { Status } from './status'

export interface BackoutDecision {
	allowed: boolean
	reason?: string
	// Why a refusal was made. Never shown: 'forbidden' and 'disabled' share one message.
	// Only 'forbidden' can be widened by the caller's Perforce access.
	kind?: 'forbidden' | 'unsupported' | 'disabled'
}

// One message for every refusal about the caller or the bots, disables included. Distinct
// wording would tell a caller whether RoboMerge manages files they cannot see, or that a
// hidden bot disabled backout there.
const REFUSED = 'You are not permitted to back out this changelist.'

// Not uniform with REFUSED: it depends only on the depot, so there is nothing about the
// bots to disclose, and an operator chasing a failed backout needs to be able to tell
// this apart. performBackout cannot build a workspace without a stream, so there is
// nothing to authorize.
const NO_STREAM = 'Backout only supports changelists in stream depots.'

// Callers pass robo.graphBots.values(), a one-shot iterator: iterating it twice yields
// nothing the second time. Every exported function here materializes before use, so no
// caller has to know that and no internal pass can silently see an empty graph.
function materialize(graphBots: Iterable<GraphBot>): GraphBot[] {
	return Array.isArray(graphBots) ? graphBots : [...graphBots]
}

// Every branch across every bot that manages the whole changelist: on the server the
// changelist was submitted to, with a rootPath covering every file.
//
// Keyed on rootPath rather than branch.stream: a rootPath node has no stream at all, and
// a streamSubpath node has the whole stream there, which would let visibility of a small
// node authorize a backout anywhere in the stream. A backout takes the whole changelist,
// so partial coverage is not enough.
//
// Deliberately not keyed on isMonitored, which is !!(bot && bot.isRunning) -- that would
// make backout stop working whenever a bot is stopped or crashed.
//
// `every` false relaxes coverage to any one file, which is what a disable needs: an
// operator disabling backout on a subpath node means changes there, including a
// changelist that also reaches outside it.
function branchesManaging(graphBots: Iterable<GraphBot>, serverID: string | undefined,
		depotFiles: string[], every = true) {
	const matches = []
	for (const graphBot of graphBots) {
		const graph = graphBot.branchGraph
		for (const branch of graph.branches) {
			if (PerforceContext.sameServerID(branch.config.streamServer, serverID)
				&& branchCovers(branch, depotFiles, every)) {
				matches.push({graph, branch})
			}
		}
	}
	return matches
}

function disablesBackout(m: {graph: any, branch: any}): boolean {
	return m.graph.config.enableBackout === false || m.branch.config.enableBackout === false
}

// Fails closed: no rootPath or no files means no match.
function branchCovers(branch: any, depotFiles: string[], every: boolean): boolean {
	const root = (branch.rootPath || '').replace(/\/\.\.\.$/, '').toLowerCase()
	if (!root || depotFiles.length === 0) {
		return false
	}
	const prefix = root + '/'
	const under = (f: string) => f.toLowerCase().startsWith(prefix)
	return every ? depotFiles.every(under) : depotFiles.some(under)
}

// Any Perforce access at all clears the bar. Backing out files the caller cannot see is
// acceptable and sometimes necessary -- a backout has to take the whole changelist or
// none of it. What this check stops is a caller reaching into changelists nowhere near
// their permissions. So 'none' (and an unreadable level) is the only failing answer.
//
// This is why `p4 protects -M`, which reports the highest level anywhere under the path
// rather than a floor across it, is the right query: the question is whether the caller
// has any access in this area, not whether they could have edited every file.
export function protectionAllowsBackout(level: string | null | undefined): boolean {
	const normalized = (level || '').trim().toLowerCase()
	return normalized !== '' && normalized !== 'none'
}

// Whether the caller's own Perforce account reaches the changelist at all. Only ever
// widens access: every failure -- a name that maps to no P4 user, a protects command the
// service account cannot run, 'none' everywhere -- returns false and leaves the decision
// to backoutDecision.
//
// `who` is the authenticated identity, which on every current door is already the P4
// username (ipc getWorkspaces feeds the same value to `p4 clients -u`). An identity
// provider that sets preferred_username to an email is handled by the same lookup the
// Slack path uses.
export async function callerHasPerforceAccess(
		p4: PerforceContext, who: string, path: string, logger: ContextualLogger): Promise<boolean> {

	if (!who || !path) {
		return false
	}
	try {
		let user = who
		if (user.includes('@')) {
			const resolved = await p4.getUserByEmail(user)
			if (!resolved) {
				return false
			}
			user = resolved
		}
		// protects does not check the user exists, and an unknown name still matches any
		// `user *` protections line. Requiring the record to be the name asked for also
		// refuses a wildcard, which p4 users would expand to someone else.
		const record = await p4.getUser(user)
		if (!record || typeof record.User !== 'string' || record.User.toLowerCase() !== user.toLowerCase()) {
			return false
		}
		return protectionAllowsBackout(await p4.maxProtectionLevel(record.User, path))
	}
	catch (err) {
		// Never fail the request: the graph rule still gets to decide.
		logger.warn(sanitizeError(`Could not check Perforce access for a backout: ${err}`))
		return false
	}
}

// The whole authorization decision for one backout request: is this caller permitted to
// back this changelist out?
//
// The graph rule runs first because it is synchronous, so the Perforce round-trip is only
// paid when the answer would otherwise be no. Perforce access widens WHO may back out; it
// never overrides an operator's enableBackout:false, which says RoboMerge must not back
// out on that bot or node at all.
export async function authorizeBackout(opts: {
		graphBots: Iterable<GraphBot>,
		stream: string | undefined,
		serverID: string | undefined,
		path: string | undefined,
		depotFiles: string[],
		userTags: Set<string>,
		who: string,
		p4: PerforceContext,
		logger: ContextualLogger
	}): Promise<BackoutDecision> {

	// Materialize once: opts.graphBots is typically a one-shot iterator, and this
	// function reads the graph twice.
	const graphBots = materialize(opts.graphBots)

	const decision = backoutDecision(graphBots, opts.stream, opts.serverID, opts.depotFiles, opts.userTags, opts.logger)
	// Only an access refusal is widened. A disable, and a non-stream changelist that
	// cannot be backed out at all, stand as they are.
	if (decision.allowed || decision.kind !== 'forbidden') {
		return decision
	}
	// A 'forbidden' refusal has a stream, so it has a path.
	if (!await callerHasPerforceAccess(opts.p4, opts.who, opts.path || '', opts.logger)) {
		return decision
	}
	// Authorized by Perforce, so re-check the disable that the visibility refusal pre-empted.
	return backoutDisabledForChangelist(graphBots, opts.serverID, opts.depotFiles)
		? {allowed: false, kind: 'disabled', reason: REFUSED}
		: {allowed: true}
}

// Whether any bot or node managing any file in the changelist disables backout. Any match
// counts, not just the first found, so two bots covering the same files do not depend on
// iteration order. Hidden bots count too; the caller is only ever told REFUSED.
export function backoutDisabledForChangelist(
		graphBotsIn: Iterable<GraphBot>, serverID: string | undefined, depotFiles: string[]): boolean {
	return branchesManaging(materialize(graphBotsIn), serverID, depotFiles, false).some(disablesBackout)
}

// Authorize a backout of a changelist on server `serverID` for a caller holding
// `userTags`. Fails closed: a non-stream changelist, an unmanaged one, and one whose
// managing branches the caller cannot see are all denials.
export function backoutDecision(
		graphBotsIn: Iterable<GraphBot>, stream: string | undefined, serverID: string | undefined,
		depotFiles: string[], userTags: Set<string>, logger?: ContextualLogger): BackoutDecision {

	if (!stream) {
		return {allowed: false, kind: 'unsupported', reason: NO_STREAM}
	}

	const graphBots = materialize(graphBotsIn)
	// No match means nothing manages this changelist, so there is no branch visibility to
	// consult. Refuse and leave it to the caller's own Perforce access: a tag says what
	// they may see in RoboMerge, which is no reason to let them rewrite files RoboMerge
	// does not even manage.
	const visible = branchesManaging(graphBots, serverID, depotFiles)
		.filter(m => Status.includeBranch(m.branch.visibility, userTags, logger))
	if (visible.length === 0) {
		return {allowed: false, kind: 'forbidden', reason: REFUSED}
	}

	if (backoutDisabledForChangelist(graphBots, serverID, depotFiles)) {
		return {allowed: false, kind: 'disabled', reason: REFUSED}
	}

	return {allowed: true}
}

// Returns a human-readable reason if backout is disabled for the stream, or
// null if it is allowed (including when no matching node is found).
export function backoutDisabledReason(graphBots: Iterable<GraphBot>, stream: string): string | null {
	const target = stream.toLowerCase()
	for (const graphBot of graphBots) {
		const graph = graphBot.branchGraph
		for (const branch of graph.branches) {
			if (branch.stream && branch.stream.toLowerCase() === target) {
				if (graph.config.enableBackout === false) {
					return `Backout is disabled for the ${graph.botname} bot.`
				}
				if (branch.config.enableBackout === false) {
					return `Backout is disabled for ${branch.name}.`
				}
				return null
			}
		}
	}
	return null
}
