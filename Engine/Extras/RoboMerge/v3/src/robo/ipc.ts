// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger, isNpmLogLevel, NpmLogLevelCompare, NpmLogLevelValues } from '../common/logger';
import { getRunningPerforceCommands, PerforceContext } from '../common/perforce';
import { AutoBranchUpdater } from './autobranchupdater';
import { Trace } from './graph';
import { IPCControls, EdgeBotInterface, NodeBotInterface, ReconsiderArgs } from './bot-interfaces';
import { formerNames, OperationResult } from './branch-interfaces';
import { planFromBranchGraph } from './bot-migration';
import { GraphBot } from './graphbot';
import { RoboMerge } from './robo';
import { roboAnalytics } from './roboanalytics';
import { RoboArgs } from './roboargs';
import { SlackInteractivePayload } from './slack';
import { dispatchSlackInteractivePayload, SlackDispatchContext } from './slack-actions';
import { Session } from './session';
import { Status } from './status';
import { BranchStatus } from './status-types';
import { trackChange } from './trackchange';
import { BackoutPolicy, BackoutVerification, hasBlockingWarning, performBackout, toClientWarnings, unacknowledgedWarnings, verifyBackout } from './backout';
import { authorizeBackout } from './backout-policy';
import { getPreview } from './preview'
import * as p4util from '../common/p4util';
import { applyTweakable, getTweakableView } from './tweakables';
import { getBackoutRestoreLog } from './backout-restore-log';
import { getIntegrationCollisionLog } from './integration-collision-log';
import { listLogSources, listP4Tasks, planLogQuery, viewerRedactor } from './log-access';
import { LogEntry } from '../common/log-store';
import { createPathGate, perforceProtectionSource } from './log-protects';
import { postMessageToChannel } from './notifications';
import { canSubmitShelfAs } from './shelf-submit';
import { submitShelfAsUser } from './shelf-submit-as-user';

// Reminder that RoboMerge variable is null in this file! ${RoboMerge}

const START_TIME = new Date();

export interface Message {
	name: string
	args?: any[]
	userPrivileges?: string[]

	cbid?: string
}

// roboserver.ts -- getQueryFromSecure()
type Query = {[key: string]: string};

export type OperationReturnType = {
	statusCode: number
	message: string // Goal: to provide meaningful error messaging to the end user

	// Open Ended return
	data?: any
}

const OPERATION_SUCCESS: OperationReturnType = {
	statusCode: 200,
	message: 'OK'
}

export class IPC {
	private readonly ipcLogger: ContextualLogger = new ContextualLogger('IPC')
	// For the log viewer's own Perforce calls: still printed, but never fed back to the viewer.
	private readonly logGateLogger: ContextualLogger = new ContextualLogger('IPC', undefined, { unstored: true })

	constructor(private robo: RoboMerge) {
	}

	async handle(msg: Message): Promise<OperationReturnType> {
		switch (msg.name) {
			case 'getBranches': return this.getBranches(msg.args && msg.args[0])
			case 'getBranch': return this.getBranch(msg.args![0] as string, msg.args![1] as string,
				msg.args![2] as (Query | undefined))
			case 'sendTestDirectMessage': return this.sendTestDirectMessage(msg.args![0] as string)
			case 'setVerbose': return this.setVerbose(!!msg.args![0])
			case 'setVerbosity': return this.setVerbosity(msg.args![0] as string)
			case 'getp4tasks': return this.getP4Tasks(msg.args![0] as (Query | undefined))
			case 'getWorkspaces': return this.getWorkspaces(msg.args![0] as string, msg.args![1] as string, msg.args![2] as (string | undefined))
			case 'getPersistence': return this.getPersistence(msg.args![0] as string,
				msg.args![1] as (Query | undefined))
			case 'traceRoute': return this.traceRoute(msg.args![0] as Query, msg.args![1])
			case 'trackChange': return this.trackChange(msg.args![0], msg.args![1])
			case 'verifyBackout': return this.verifyBackout(msg.args![0])
			case 'executeBackout': return this.executeBackout(msg.args![0])
			case 'submitShelfAs': return this.submitShelfAs(msg.args![0] as Query)
			case 'dumpGraph': return this.dumpGraph(msg.args![0])
			case 'getIsRunning': return this.isRunning(msg.args![0] as string, msg.args![1] as (Query | undefined))
			case 'restartBot': return this.restartBot(msg.args![0] as string, msg.args![1] as string)
			case 'crashGraphBot': return this.crashGraphBot(msg.args![0] as string, msg.args![1] as string)
			case 'crashAPI': throw new Error(`API Crash requested by ${msg.args![0]}`)
			case 'forceBranchmapUpdate': return this.forceBranchmapUpdate(msg.args![0] as string)
			case 'preview': return this.preview(msg.args![0] as string, msg.args![1] as (string|undefined))

			case 'slackForward': return this.slackForward(msg.args![0] as string | undefined, msg.args![1] as string)

			case 'getTweakables': return { ...OPERATION_SUCCESS, data: getTweakableView() }
			case 'getMcpMode': return { ...OPERATION_SUCCESS, data: RoboArgs.mcpMode }
			case 'setTweakable': return this.setTweakable(
				msg.args![0] as string,
				msg.args![1],
				msg.args![2] as string)
			case 'getLogSources': return this.getLogSources(msg.args![0] as (Query | undefined))
			case 'planLogQuery': return this.planLogQuery(msg.args![0] as (Query | undefined))
			case 'redactLogLines': return this.redactLogLines(msg.args![0] as (Query | undefined), msg.args![1] as LogEntry[])
			case 'getBackoutRestoreLog': return { ...OPERATION_SUCCESS, data: getBackoutRestoreLog() }
			case 'getIntegrationCollisionLog': return { ...OPERATION_SUCCESS, data: getIntegrationCollisionLog() }

			case 'doNodeOp': return this.doOperation(
				msg.args![0] as string,
				msg.args![1] as string, 
				msg.args![2] as string,
				msg.args![3] as Query)
			
			case 'doEdgeOp': return this.doOperation(
				msg.args![0] as string, // botname
				msg.args![1] as string, // nodename
				msg.args![3] as string, // edge operation
				msg.args![4] as Query,  // Query params
				msg.args![2] as string  // edgename
			)

			default:
				return {statusCode: 500, message: `Did not understand msg "${msg.name}"`};
		}
	}

	private static tagsFromQuery(query: Query): Set<string> {
		return new Set((query.tags || '').split(',').filter(Boolean))
	}

	// The Perforce accounts of the groups the caller belongs to (see Session.groupsToP4Users).
	private static p4UsersFromQuery(query: Query): Map<string, string[]> {
		return Session.p4UsersByServer((query.p4Users || '').split(',').filter(Boolean))
	}

	private static requireIdentity(query?: Query): OperationReturnType | null {
		return query && query.tags !== undefined
			? null
			: {statusCode: 400, message: 'Missing caller identity'}
	}

	private static tagsForOperation(query: Query): Set<string> | undefined {
		return query.tags !== undefined ? IPC.tagsFromQuery(query) : Session.getCachedTags(query.who)
	}

	private async getBranches(query?: Query) {
		const noIdentity = IPC.requireIdentity(query)
		if (noIdentity) {
			return noIdentity
		}
		if (query!.who) {
			// Cached for Slack actions, which are writes, so a readOnly group's tags are left out.
			const writeTags = query!.writeTags !== undefined ? new Set(query!.writeTags.split(',').filter(Boolean)) : IPC.tagsFromQuery(query!)
			Session.cacheUserTags(query!.who, writeTags)
		}

		const status = new Status(START_TIME, this.robo.VERSION_STRING, this.ipcLogger)
		for (let graphBot of this.robo.graphBots.values()) {
			graphBot.applyStatus(status)
			await Promise.all(graphBot.branchGraph.branches.map(async branch => {
				if (branch.isMonitored) {
					const branchStatus = await status.addBranch(branch)
					if (branch.bot) {
						this.restrictSubmitShelfToCaller(branch.bot, branchStatus, query!)
					}
				}
			}))
		}

		status.restrictToUser(IPC.tagsFromQuery(query!))

		return { ...OPERATION_SUCCESS, data: status }
	}

	// ops.submitShelf says whether the edge takes a submitted shelf; narrow it to whether this caller
	// may submit one. A read-only caller, or one that didn't send write tags, may not.
	private restrictSubmitShelfToCaller(bot: NodeBotInterface, branchStatus: BranchStatus, query: Query) {
		const writeTags = query.writeTags !== undefined && query.readOnly !== 'true' ? query.writeTags.split(',').filter(Boolean) : undefined
		for (const conflict of branchStatus.conflicts || []) {
			if (conflict.ops && conflict.ops.submitShelf) {
				conflict.ops.submitShelf = !!conflict.target && bot.canSubmitShelf(conflict.target, writeTags)
			}
		}
	}

	private async getBranch(botname: string, branchname: string, query?: Query) {
		const noIdentity = IPC.requireIdentity(query)
		if (noIdentity) {
			return noIdentity
		}

		const status = new Status(START_TIME, this.robo.VERSION_STRING, this.ipcLogger)
		botname = botname.toUpperCase()
		branchname = branchname.toUpperCase()

		// an op page opened from a link made before its conflict moved to another bot
		const moved = this.findMovedConflict(botname, branchname, query?.cl, query?.target || query?.edge,
			IPC.tagsForOperation(query!))
		if (moved) {
			botname = moved.graphBot.branchGraph.botname.toUpperCase()
			branchname = moved.node
		}

		const graphBot = this.robo.graphBots.get(botname)

		if (graphBot) {
			const branch = graphBot.branchGraph.getBranch(branchname)
			if (branch) {
				const branchStatus = await status.addBranch(branch)
				if (branch.bot) {
					this.restrictSubmitShelfToCaller(branch.bot, branchStatus, query!)
				}
			}
		}

		status.restrictToUser(IPC.tagsFromQuery(query!))

		return { ...OPERATION_SUCCESS, data: status }
	}

	// Handles a Slack interactive payload that arrived at a peer instance and was
	// forwarded via POST /slack/forward. The watchdog's RoboServer hands the raw
	// request body here so dispatch runs inside the child process, where the Slack
	// context (app token, bot token, slackDomain) is already configured.
	private async slackForward(authHeader: string | undefined, rawBody: string): Promise<OperationReturnType> {
		if (!RoboArgs.hasSocketMode) {
			return { statusCode: 404, message: 'Slack forward not enabled on this instance' }
		}
		const expected = `Bearer ${RoboArgs.vault.slackAppToken}`
		if (!authHeader || authHeader !== expected) {
			this.ipcLogger.warn('Slack forward: unauthorized request')
			return { statusCode: 401, message: 'Unauthorized' }
		}
		if (!rawBody) {
			return { statusCode: 400, message: 'Missing payload' }
		}
		let payload: SlackInteractivePayload
		try {
			payload = JSON.parse(rawBody)
		}
		catch {
			return { statusCode: 400, message: 'Invalid JSON payload' }
		}

		const dispatchContext: SlackDispatchContext = {
			sendMessage: (msg, args) => this.handle({name: msg, args}),
			botToken: RoboArgs.vault.slackTokens?.bot,
			slackDomain: RoboArgs.args.slackDomain,
			logger: this.ipcLogger
		}

		this.ipcLogger.info(`Slack forward: received ${payload.type} from peer`)
		const result = await dispatchSlackInteractivePayload(payload, dispatchContext)
		return { statusCode: result?.statusCode ?? 200, message: result?.message ?? '' }
	}

	private sendTestDirectMessage(user: string): OperationReturnType {
		const msgGraphBot: GraphBot | undefined = this.robo.graphBots.values().next().value

		if (!msgGraphBot) {
			return {
				statusCode: 500,
				message: "No bots are loaded on this Robomerge instance to send a test message with."
				}
		}
		
		try
		{ 
			msgGraphBot.sendTestMessage(user)
			return {statusCode: 200, message: `Sent message to "${user}"`}
		} 
		catch {
			return {statusCode: 500, message: `Unable to send message to "${user}"`}
		}
	}

	private async getWorkspaces(username: string, serverID: string, userEmail?: string): Promise<OperationReturnType> {
		if (serverID && !PerforceContext.getServerConfig(serverID)) {
			return {statusCode: 400, message: `Invalid server parameter: ${serverID}`}
		}
		const p4 = PerforceContext.getServerContext(this.robo.roboMergeLogger, serverID)

		let user = username
		if (userEmail) {
			const resolved = await p4.getUserByEmail(userEmail)
			if (resolved === null) {
				return {
					statusCode: 404,
					message: `No Perforce user found with email ${userEmail} (Slack user '${username}').`
				}
			}
			if (resolved) {
				this.ipcLogger.info(`Mapped Slack user '${username}' (${userEmail}) to P4 user ${resolved}`)
				user = resolved
			}
			else {
				// Lookup unavailable: list for the name we were given, which is what this
				// path did before the email mapping existed.
				this.ipcLogger.warn(`Could not look up a P4 user for ${userEmail}; listing workspaces for '${username}' instead`)
			}
		}

		const workspaces = await p4util.getWorkspacesForUser(p4, user)

		if (!workspaces) {
			return {
				statusCode: 500,
				message: 'Could not retrieve workspaces for your user.'
			}
		}

		return { ...OPERATION_SUCCESS, data: workspaces } 
	}

	private getPersistence(botname: string, query?: Query): OperationReturnType {
		const noIdentity = IPC.requireIdentity(query)
		if (noIdentity) {
			return noIdentity
		}

		const dump = this.robo.dumpSettingsForBot(botname)
		if (!dump) {
			return {statusCode: 400, message: `Unknown bot '${botname}'`}
		}

		const map = this.robo.getBranchGraph(botname)
		if (!map) {
			return {statusCode: 400, message: `Unknown bot '${botname}'`}
		}

		const tags = IPC.tagsFromQuery(query!)
		const visible: {[key: string]: any} = {}
		for (const key of Object.keys(dump)) {
			const branch = map.getBranch(key)
			if (!branch) {
				if (key === 'version') {
					visible[key] = dump[key]
				}
				continue
			}
			if (Status.includeBranch(branch.visibility, tags, this.ipcLogger)) {
				visible[key] = dump[key]
			}
		}

		if (Object.keys(visible).filter(k => k !== 'version').length === 0) {
			return {statusCode: 400, message: `Unknown bot '${botname}'`}
		}

		return { ...OPERATION_SUCCESS, data: visible }
	}


	private async trackChange(queryObj: any, tagsObj: any): Promise<OperationReturnType> {

		const clStr = queryObj.cl
		if (!clStr) {
			return {statusCode: 400, message: 'No CL parameter provided.'}
		}

		const trackedCL = {cl: parseInt(clStr), serverId: queryObj.serverId}
		if (isNaN(trackedCL.cl)) {
			return {statusCode: 400, message: `Invalid CL parameter: ${clStr}`}
		}

		if (trackedCL.serverId && !PerforceContext.getServerConfig(trackedCL.serverId)) {
			return {statusCode: 400, message: `Invalid server parameter: ${trackedCL.serverId}`}
		}

		if (!this.robo.graph) {
			return {statusCode: 503, message: 'Service is not ready to process request'}
		}

		this.ipcLogger.info(`${queryObj.who} initiated track changes for CL# ${trackedCL.cl}${trackedCL.serverId ? ` on ${trackedCL.serverId}` : ''}`)

		const userTags = new Set<string>()
		for (const tag in tagsObj) {
			userTags.add(tag)
		}
	
		var result
		try {
			result  = await trackChange(this.robo, this.ipcLogger, trackedCL, userTags, queryObj)
		}
		catch (reason) {
			result = {
				success: false,
				message: reason instanceof Error ? reason.message : String(reason)
			}
		}

		if (result.success) {
			return {...OPERATION_SUCCESS, data: result.data }
		}
		else {
			return {statusCode: 400, message: result.message!}
		}
	}

	// Resolve the PerforceContext for a backout request, validating the optional
	// serverId. Returns a 400 result instead of a context on bad input.
	private backoutContext(queryObj: any): { cl: number, p4: PerforceContext } | OperationReturnType {
		const cl = parseInt(queryObj.cl)
		if (isNaN(cl)) {
			return {statusCode: 400, message: `Invalid CL parameter: ${queryObj.cl}`}
		}
		const serverId = queryObj.serverId
		if (serverId && !PerforceContext.getServerConfig(serverId)) {
			return {statusCode: 400, message: `Invalid server parameter: ${serverId}`}
		}
		return { cl, p4: PerforceContext.getServerContext(this.ipcLogger, serverId) }
	}

	// A backout is permitted if the caller can see a RoboMerge bot managing the CL's
	// files on this server, or failing that if their own Perforce account reaches the
	// changelist. The rule and its ordering live in backout-policy.ts authorizeBackout.
	private backoutPolicy(queryObj: Query, p4: PerforceContext): BackoutPolicy {
		const userTags = IPC.tagsFromQuery(queryObj)
		return (stream: string | undefined, path: string | undefined, depotFiles: string[]) =>
			authorizeBackout({
				graphBots: this.robo.graphBots.values(), serverID: p4.serverID,
				stream, path, depotFiles, userTags, who: queryObj.who, p4, logger: this.ipcLogger
			})
	}

	// A policy refusal as a response, or null. 400 like an unknown bot, never 403, so it
	// reads the same whether the bot is hidden, absent, or disabled backout.
	private static backoutRefusal(verification: BackoutVerification): OperationReturnType | null {
		const refused = verification.warnings.find(w => w.kind === 'refused')
		return refused ? {statusCode: 400, message: refused.message} : null
	}

	private async verifyBackout(queryObj: any): Promise<OperationReturnType> {
		const ctx = this.backoutContext(queryObj)
		if (!('p4' in ctx)) {
			return ctx
		}
		this.ipcLogger.info(`${queryObj.who} requested backout verification for CL# ${ctx.cl}${queryObj.serverId ? ` on ${queryObj.serverId}` : ''}`)

		const result = await verifyBackout(ctx.p4, ctx.cl, this.ipcLogger, this.backoutPolicy(queryObj, ctx.p4))
		if (!result.success) {
			return {statusCode: 400, message: result.message!}
		}
		const refusal = IPC.backoutRefusal(result)
		if (refusal) {
			return refusal
		}
		// Trim for the client: never ship changelist details (the description, the
		// file list, or per-file warning paths) -- size and leak vector. Only the
		// file count and path-free, aggregated warnings are exposed.
		const clientResult = {
			...result,
			description: undefined,
			totalFileCount: result.files.length,
			files: [],
			openedElsewhere: [],
			warnings: toClientWarnings(result.warnings)
		}
		return {...OPERATION_SUCCESS, data: clientResult}
	}

	private async executeBackout(queryObj: any): Promise<OperationReturnType> {
		const ctx = this.backoutContext(queryObj)
		if (!('p4' in ctx)) {
			return ctx
		}
		this.ipcLogger.info(`${queryObj.who} initiated backout of CL# ${ctx.cl}${queryObj.serverId ? ` on ${queryObj.serverId}` : ''}`)

		// Verify before executing, so a non-interactive caller has to have read the warnings
		// the confirmation page would have put in front of a person. The result is threaded
		// into performBackout rather than describing the changelist a second time.
		const policy = this.backoutPolicy(queryObj, ctx.p4)
		const verification = await verifyBackout(ctx.p4, ctx.cl, this.ipcLogger, policy)
		if (!verification.success) {
			return {statusCode: 400, message: verification.message!}
		}
		const refusal = IPC.backoutRefusal(verification)
		if (refusal) {
			return refusal
		}
		// No data on these 400s: webserver sends a non-200 result with data as
		// '[object Object]', losing the message.
		if (hasBlockingWarning(verification.warnings)) {
			// Not acknowledgeable. A block is a refusal, not advice.
			const blocks = toClientWarnings(verification.warnings.filter(w => w.severity === 'block'))
			return {statusCode: 400, message: `Backout blocked: ${blocks.map(w => w.message).join(' ')}`}
		}
		const outstanding = unacknowledgedWarnings(verification.warnings, queryObj.acknowledge)
		if (outstanding.length > 0) {
			const kinds = outstanding.map(w => w.kind)
			return {
				statusCode: 400,
				message: `This backout has warnings you have not acknowledged: ${kinds.join(', ')}. ` +
					`Read them, and if you still want to proceed, repeat the request with acknowledge=${kinds.join(',')}.`
			}
		}

		const result = await performBackout(ctx.p4, 'robomerge', ctx.cl, queryObj.who, this.ipcLogger,
			policy, verification)
		if (!result.success) {
			return {statusCode: 400, message: result.message}
		}
		return {...OPERATION_SUCCESS, message: result.message, data: result}
	}

	// Requires: shelfCl, user; optional serverId. Like a backout, not tied to a node: submits any
	// shelf to the stream it is in, owned by user, for callers with the shelfsubmit tag who can
	// see a node managing its files. Answers once it is submitted or refused.
	private async submitShelfAs(query: Query): Promise<OperationReturnType> {
		const missingIdentity = IPC.requireIdentity(query)
		if (missingIdentity) {
			return missingIdentity
		}
		const tags = IPC.tagsFromQuery(query)
		if (!canSubmitShelfAs(tags)) {
			return {statusCode: 403, message: `${query.who} is not authorized to submit shelves as another user`}
		}
		const shelfCl = /^\s*\d+\s*$/.test(query.shelfCl || '') ? parseInt(query.shelfCl) : NaN
		if (isNaN(shelfCl)) {
			return {statusCode: 400, message: `Invalid shelfCl parameter: ${query.shelfCl}`}
		}
		if (!query.user) {
			return {statusCode: 400, message: 'User parameter is required'}
		}
		if (query.serverId && !PerforceContext.getServerConfig(query.serverId)) {
			return {statusCode: 400, message: `Invalid server parameter: ${query.serverId}`}
		}
		const p4 = PerforceContext.getServerContext(this.ipcLogger, query.serverId || undefined)
		const result = await submitShelfAsUser(p4, this.robo.graphBots.values(), shelfCl, query.user, query.who, tags, this.ipcLogger)
		return result.success
			? {...OPERATION_SUCCESS, message: result.message, data: {submittedCl: result.submittedCl, message: result.message}}
			: {statusCode: 400, message: result.message}
	}

	private async traceRoute(query: Query, tagsObj?: any): Promise<OperationReturnType> {

		const cl = parseInt(query.cl)
		if (isNaN(cl)) {
			return {statusCode: 400, message: 'Invalid CL parameter: ' + query.cl}
		}

		let tags
		if (tagsObj) {
			tags = new Set<string>()
			for (const tag in tagsObj) {
				tags.add(tag)
			}
		}

		const tracer = new Trace(this.robo.graph.graph, this.ipcLogger)

		let success = false
		try {
			const routeOrError = await tracer.traceRoute(cl, query.from, query.to)
			if (typeof routeOrError === 'string')
				return { statusCode: 400, message: routeOrError } 

			const result: any[] = []
			for (let edgeIdx=0; edgeIdx < routeOrError.length; edgeIdx++) {
				let edge = routeOrError[edgeIdx]
				const bot = edge.sourceAnnotation as NodeBotInterface
				let canShowResult = true
				if (tags) {
					canShowResult = Status.includeBranch(bot.branchGraph.config.visibility, tags, this.ipcLogger)
				}
				if (canShowResult) {
					result.push({
						name: bot.branchGraph.botname + ':' + bot.branch.name,
						stream: edge.source.stream,
						lastCl: bot.lastCl
					})
				} else if (edgeIdx == 0) {
					return { statusCode: 400, message: "UNKNOWN_SOURCE_BRANCH" } 
				} else if (edgeIdx == routeOrError.length - 1) {
					return { statusCode: 400, message: "UNKNOWN_TARGET_BRANCH" } 
				}
			}

			success = true
			return { ...OPERATION_SUCCESS, data: result } 
		}
		catch (err) {
			return {statusCode: 400, message: String(err)}
		}
		finally {
			roboAnalytics!.updateActivityCounters(success ? {traces: 1} : {failedTraces: 1})
		}
	}

	private dumpGraph(tagsObj: any): OperationReturnType {
		let tags = new Set<string>()
		for (const tag in tagsObj) {
			tags.add(tag)
		}
		return { ...OPERATION_SUCCESS, data: this.robo.graph.graph.dump(tags, this.ipcLogger) } 
	}

	private isRunning(botname: string, query?: Query): OperationReturnType {
		const graphBot = this.robo.graphBots.get(botname.toUpperCase())
		if (!graphBot) {
			return { statusCode: 400, message: `Unknown bot '${botname}'` } 
		}

		const tags = query && IPC.tagsForOperation(query)
		if (tags) {
			const map = this.robo.getBranchGraph(botname)
			const anyVisible = !!map && map.branches.some(
				branch => Status.includeBranch(branch.visibility, tags, this.ipcLogger))
			if (!anyVisible) {
				return { statusCode: 400, message: `Unknown bot '${botname}'` }
			}
		}

		return { ...OPERATION_SUCCESS, data: graphBot.isRunningBots() } 
	}

	private getLogSources(query?: Query): OperationReturnType {
		const noIdentity = IPC.requireIdentity(query)
		if (noIdentity) {
			return noIdentity
		}
		return { ...OPERATION_SUCCESS,
			data: listLogSources(this.robo.graphBots.values(), IPC.tagsFromQuery(query!)) }
	}

	// The log lines are in the web process (see answerLogQueriesFrom); this decides which it may show.
	private planLogQuery(query?: Query): OperationReturnType {
		const noIdentity = IPC.requireIdentity(query)
		if (noIdentity) {
			return noIdentity
		}
		const planned = planLogQuery(this.robo.graphBots.values(), IPC.tagsFromQuery(query!), query!)
		return planned.ok
			? { ...OPERATION_SUCCESS, data: planned.plan }
			: { statusCode: planned.statusCode, message: planned.message }
	}

	private async redactLogLines(query: Query | undefined, lines: LogEntry[]): Promise<OperationReturnType> {
		const noIdentity = IPC.requireIdentity(query)
		if (noIdentity) {
			return noIdentity
		}
		const tags = IPC.tagsFromQuery(query!)
		const bots = [...this.robo.graphBots.values()]
		return { ...OPERATION_SUCCESS, data: await this.logRedactor(bots, tags, query!)(lines) }
	}

	private async getP4Tasks(query?: Query): Promise<OperationReturnType> {
		const noIdentity = IPC.requireIdentity(query)
		if (noIdentity) {
			return noIdentity
		}
		const tags = IPC.tagsFromQuery(query!)
		const bots = [...this.robo.graphBots.values()]
		return { ...OPERATION_SUCCESS,
			data: await listP4Tasks(getRunningPerforceCommands(), bots, tags, this.logRedactor(bots, tags, query!)) }
	}

	private logRedactor(bots: GraphBot[], tags: Set<string>, query: Query) {
		return viewerRedactor(bots, tags, AutoBranchUpdater.config?.rootPath,
			() => createPathGate(perforceProtectionSource(this.logGateLogger), query.who, IPC.p4UsersFromQuery(query)))
	}

	private restartBot(botname: string, who: string): OperationReturnType {
		const graphBot = this.robo.graphBots.get(botname)
		if (!graphBot) {
			return {statusCode: 400, message: `Unknown bot '${botname}'`}
		}

		if (graphBot.isRunningBots()) {
			return {statusCode: 400, message: `'${botname}' already running`}
		}

		graphBot.restartBots(who)
		return OPERATION_SUCCESS
	}

	private crashGraphBot(botname: string, who: string): OperationReturnType {
		const graphBot = this.robo.graphBots.get(botname)
		if (!graphBot) {
			return {statusCode: 400, message: `Unknown bot '${botname}'`}
		}

		graphBot.danger_crashGraphBot(who)
		return OPERATION_SUCCESS
	}

	private forceBranchmapUpdate(botname: string): OperationReturnType {
		const graphBot = this.robo.graphBots.get(botname.toUpperCase())
		if (!graphBot) {
			return {statusCode: 400, message: `Unknown bot '${botname}'`}
		}

		graphBot.forceBranchmapUpdate()
		return OPERATION_SUCCESS
	}

	private async preview(clStr: string, botname?: string): Promise<OperationReturnType> {
		const cl = parseInt(clStr)
		if (isNaN(cl)) {
			throw new Error(`Failed to parse alleged CL '${clStr}'`)
		}

		try {
			return {
				statusCode: 200,
				message: JSON.stringify(await getPreview(cl, botname))
			}
		}
		catch (err) {
			return {
				statusCode: 400,
				message: String(err)
			}
		}
	}

	// Apply one live admin tweakable change. Admin authorization is enforced at
	// the web layer (SecureHandler requiredTags: ['admin']); this records who
	// made the change and broadcasts it. Changes are ephemeral -- see tweakables.ts.
	private setTweakable(key: string, rawValue: any, who: string): OperationReturnType {
		const result = applyTweakable(key, rawValue)
		if (!result.ok) {
			return { statusCode: result.status, message: result.error }
		}

		const summary = `${result.label}: ${result.oldValue} -> ${result.newValue}`
		this.ipcLogger.info(`Tweakable changed by ${who || 'unknown'} -- ${summary}` +
			(result.overridden ? '' : ' (reset to deployed value)'))

		this.broadcastTweakableChange(who, summary)

		return { ...OPERATION_SUCCESS, data: getTweakableView() }
	}

	// Best-effort Slack broadcast of an admin tweakable change. Skipped when no
	// admin channel is configured; a failure here never fails the change itself
	// (the override is already applied).
	private broadcastTweakableChange(who: string, summary: string) {
		const channel = RoboArgs.slackAdminChannel
		if (!channel) {
			return
		}
		const message = `:gear: Admin tweakable changed by *${who || 'unknown'}*\n` +
			`${summary}\n` +
			`_Live but ephemeral -- this resets to the deployed config on restart._`
		postMessageToChannel(message, channel).catch(err =>
			this.ipcLogger.printException(err, 'Failed to broadcast tweakable change to Slack'))
	}

	private setVerbose(enabled: boolean): OperationReturnType {
		if (enabled) {
			return this.setVerbosity("verbose")
		}

		return this.setVerbosity(ContextualLogger.initLogLevel)
	}

	private setVerbosity(level: string): OperationReturnType {
		if (!isNpmLogLevel(level)) {
			return { 
				statusCode: 400, 
				message: `${level} is not an appropriate value. Try one of these values: ` +
												Object.keys(NpmLogLevelValues).join(', ')
			}
		}

		if (level === ContextualLogger.getLogLevel()) {
			return { 
				statusCode: 204, 
				message: `Logger is already set to ${level}`
			}
		}
		
		const previousLevel = ContextualLogger.setLogLevel(level, this.ipcLogger)
		if (NpmLogLevelCompare(level, "verbose") >= 0) {
			for (let cmd_rec of getRunningPerforceCommands()) {
				this.ipcLogger.verbose(`Running: ${cmd_rec.cmd} since ${cmd_rec.start.toLocaleDateString()}`)
			}
		}
		
		return { statusCode: 200, message: `${level.toLowerCase()} logging enabled (was: ${previousLevel}).`}
	}

	private logError(msg: string) {
		if (RoboArgs.isRunningFunctionalTests) {
			this.ipcLogger.info(msg)
		} else {
			this.ipcLogger.error(msg)
		}	
	}

	/**
	 * Where an active conflict named by a Slack button or an op-page link is now. A restart
	 * that applied a previousBot move took the conflict to another bot, but the button still
	 * names the old bot, node and edge. Only looked for when what it names is gone (the bot
	 * is not loaded, the node is not in it, or the node has no such edge), so an operation on
	 * something that exists is never sent elsewhere. Found by the conflict's cl (and target,
	 * for an edge) among the bots the caller can see; null unless exactly one node has it.
	 */
	private findMovedConflict(botname: string, nodeName: string, clArg: any, edge: string | undefined,
		tags: Set<string> | undefined) {
		const cl = parseInt(String(clArg))
		if (!cl) {
			return null
		}

		const visibleTo = (graphBot: GraphBot) =>
			!tags || graphBot.branchGraph.branches.some(b => Status.includeBranch(b.visibility, tags, this.ipcLogger))
		// a bot the caller cannot see counts as absent, so its nodes cannot be probed this way
		const named = this.robo.graphBots.get(botname.toUpperCase())
		const namedNode = named && visibleTo(named) && named.branchGraph.getBranch(nodeName)
		if (namedNode) {
			const namedTarget = edge ? named!.branchGraph.getBranch(edge) : undefined
			if (!edge || (namedTarget && namedNode.flowsTo.some(flow => named!.branchGraph.getBranch(flow) === namedTarget))) {
				return null
			}
		}

		// Only where a move from the named bot is declared: a conflict elsewhere that merely
		// shares the cl (another bot on the same stream, or another server) is not this one.
		const oldNames = new Set([botname.toUpperCase(), ...(named ? named.branchGraph.config.aliases : []).map(name => name.toUpperCase())])
		const target = edge ? edge.toUpperCase() : ''
		const found = new Map<string, { graphBot: GraphBot, node: string, target?: string }>()
		for (const graphBot of this.robo.graphBots.values()) {
			if (graphBot === named || !visibleTo(graphBot)) {
				continue
			}
			const plan = planFromBranchGraph(graphBot.branchGraph)
			const movedHere = (node: string, conflictTarget?: string) => conflictTarget
				? plan.edgeMoves.some(move => oldNames.has(move.sourceBot) && move.node === node && move.target === conflictTarget)
				: plan.nodeMoves.some(move => oldNames.has(move.sourceBot) && move.node === node)
			for (const [node, record] of Object.entries(graphBot.settings.object)) {
				if (!graphBot.branchGraph.getBranch(node) || !Array.isArray((record as any)?.conflicts)) {
					continue
				}
				for (const conflict of (record as any).conflicts) {
					const conflictTarget = conflict.targetBranchName ? String(conflict.targetBranchName).toUpperCase() : undefined
					if (conflict.cl !== cl || conflict.resolution || !movedHere(node, conflictTarget)
						|| (target && conflictTarget !== target && !this.isFormerName(graphBot, conflictTarget, target))) {
						continue
					}
					// one per node unless an edge is named: a node may block one cl on several edges
					found.set(`${graphBot.branchGraph.botname}:${node}:${target ? conflictTarget : ''}`,
						{ graphBot, node, target: conflictTarget })
				}
			}
		}
		return found.size === 1 ? [...found.values()][0] : null
	}

	/** Operations that act on one conflict, which is what a moved button or link names. */
	private static isConflictOperation(operation: string, query: Query) {
		return ['acknowledge', 'unacknowledge', 'create_shelf', 'verifystomp', 'stompchanges', 'verifyunlock',
			'unlockchanges', 'approve', 'approveinfo', 'submit_shelf', 'skip'].indexOf(operation) >= 0
			|| (operation === 'set_last_cl' && query.isSkip === 'true')
	}

	/** Whether `name` is a former name or alias of the node `current` in this bot. */
	private isFormerName(graphBot: GraphBot, current: string | undefined, name: string) {
		const branch = current && graphBot.branchGraph.getBranch(current)
		return !!branch && formerNames(branch).indexOf(name) >= 0
	}

	private async doOperation(botname: string, nodeName: string, operation: string, query: Query, edgeName?: string)
		: Promise<OperationReturnType> {
		if (!query.who) {
			// probably ought to be a 500 now
			return {statusCode: 400, message: `Attempt to run operation ${operation}: user name must be supplied.`}
		}

		const tags = IPC.tagsForOperation(query)

		// A button or link made before its conflict moved to another bot: carry on where it is now.
		const moved = IPC.isConflictOperation(operation, query)
			&& this.findMovedConflict(botname, nodeName, query.cl, edgeName || query.target, tags)
		if (moved) {
			botname = moved.graphBot.branchGraph.botname
			nodeName = moved.node
			if (edgeName && moved.target) {
				edgeName = moved.target
			}
			else if (query.target && moved.target) {
				query = { ...query, target: moved.target }
			}
		}

		// find the bot
		const map = this.robo.getBranchGraph(botname)

		if (!map) {
			return {statusCode: 404, message: 'Could not find bot ' + botname}
		}

		let branch = map.getBranch(nodeName)

		// Bot before node, so a node name cannot be probed for existence inside a bot the
		// caller cannot see
		if (tags) {
			const visible = branch
				? Status.includeBranch(branch.visibility, tags, this.ipcLogger)
				: map.branches.some(b => Status.includeBranch(b.visibility, tags, this.ipcLogger))
			if (!visible) {
				return {statusCode: 404, message: 'Could not find bot ' + botname}
			}
		}

		if (!branch) {
			return {statusCode: 404, message: 'Could not find node ' + nodeName}
		}

		if (!branch.isMonitored) {
			return {statusCode: 400, message: `Branch ${branch.name} is not being monitored.`}
		}

		const bot = branch.bot!

		// Some operations are the same for NodeBots and EdgeBots -- we can cheat a little here by
		// creating a general variable
		let generalOpTarget: IPCControls = bot
		let edge: EdgeBotInterface | null = null
		if (edgeName) {
			edge = bot.getImmediateEdge(edgeName)
			const edgeIPC = edge && edge.getIPCControls()
			if (!edgeIPC) {
				return {statusCode: 400, message: `Node ${nodeName} does not have edge ${edgeName}`}
			}
			generalOpTarget = edgeIPC
		}
		
		let cl = NaN
		let reason : string
		let operationResult : OperationResult
		let target: string
		switch (operation) {
		case 'pause':	
			generalOpTarget.pause(query.msg, query.who)
			return OPERATION_SUCCESS

		case 'unpause':
			generalOpTarget.unpause(query.who)
			return OPERATION_SUCCESS

		case 'retry':
			reason = `retry request by ${query.who}`
			generalOpTarget.unblock(reason)
			// For node-level retries, force an immediate reparse of outstanding syntax-error CLs
			// instead of waiting for the next tick.
			if (!edgeName) {
				await bot.reparseOutstandingSyntaxErrorsForRetry()
			}
			return OPERATION_SUCCESS

		// skip: set_last_cl to the blocked cl, flagged as a skip as the web and Slack skips do
		case 'skip':
		case 'set_last_cl':
			if (operation === 'skip' && !edgeName) {
				return {statusCode: 400, message: 'Only valid to call for an edge'}
			}
			// A plain set_last_cl may pass a blocked cl or a disallowSkip edge by design; a skip may not
			if (edgeName && (operation === 'skip' || query.isSkip === 'true')) {
				const skipCheck = bot.checkSkip(parseInt(query.cl), edgeName)
				if (!skipCheck.success) {
					return {statusCode: 400, message: skipCheck.message}
				}
				query = {...query, isSkip: 'true'}
			}

			cl = parseInt(query.cl)

			if (isNaN(cl)) {
				return {statusCode: 400, message: 'Invalid CL parameter: ' + cl}
			}

			// Pin to the allow-list at ingestion; only these codes drive downstream Jira behaviour.
			const skipReasonCode = (query.skipReasonCode === 'willredo' || query.skipReasonCode === 'notrelevant')
				? query.skipReasonCode : undefined

			let prevCl = generalOpTarget.forceSetLastClWithContext(cl, query.who, query.reason, true, query.isSkip === 'true', skipReasonCode)

			this.ipcLogger.info(`Forcing last CL=${cl} on ${botname} : ${branch.name} (was CL ${prevCl}), ` +
														`requested by ${query.who} (Reason: ${query.reason})`)
			return OPERATION_SUCCESS

		case 'set_gate_cl':
			if (!edgeName) {
				return {statusCode: 400, message: 'Only valid to call for an edge'}
			}

			cl = parseInt(query.cl)

			if (isNaN(cl)) {
				return {statusCode: 400, message: 'Invalid CL parameter: ' + cl}
			}

			let prevGateCl = await generalOpTarget.setGateCl(cl, query.who, query.reason)

			this.ipcLogger.info(`Setting gate CL=${cl} on ${botname} : ${branch.name} (was CL ${prevGateCl}), ` +
														`requested by ${query.who} (Reason: ${query.reason})`)
			return OPERATION_SUCCESS

		case 'set_temp_gate':
			if (!edgeName) {
				return {statusCode: 400, message: 'Only valid to call for an edge'}
			}

			cl = parseInt(query.cl)

			if (isNaN(cl) || cl <= 0) {
				return {statusCode: 400, message: 'Invalid CL parameter: ' + query.cl}
			}

			let prevTempGateCl = await generalOpTarget.setTemporaryGate(cl, query.who, query.reason)

			this.ipcLogger.info(`Setting temporary gate CL=${cl} on ${botname} : ${branch.name} (was CL ${prevTempGateCl}), ` +
														`requested by ${query.who} (Reason: ${query.reason})`)
			return OPERATION_SUCCESS

		case 'remove_temp_gate':
			if (!edgeName) {
				return {statusCode: 400, message: 'Only valid to call for an edge'}
			}

			generalOpTarget.clearTemporaryGate(query.who, query.reason)

			this.ipcLogger.info(`Removing temporary gate on ${botname} : ${branch.name}, ` +
														`requested by ${query.who} (Reason: ${query.reason})`)
			return OPERATION_SUCCESS

		case 'reconsider':
			const argMatch = query.cl.match(/^\s*(\d+)\s*(.*)/)
			if (argMatch) {
				cl = parseInt(argMatch[1])
			}
			if (isNaN(cl)) {
				return {statusCode: 400, message: 'Invalid CL parameter: ' + query.cl}
			}

			// Parse #stomp from the command text. This flag is only valid in the reconsider
			// box — it is not in FLAGMAP so it cannot appear in a CL description, and it
			// is stripped here before the text reaches the description parser, so it is
			// never propagated to child CLs.
			const segments = (argMatch![2] || '').split('|')
			const reconsiderArgs: Partial<ReconsiderArgs> = {}
			const commandSegments: string[] = []
			for (const segment of segments) {
				const segTokens = segment.trim().split(/\s+/).filter(Boolean)
				const stompIdx = segTokens.findIndex(t => t.toLowerCase() === '#stomp')
				if (stompIdx !== -1) {
					if (stompIdx > 0 && /^#robomerge/i.test(segTokens[stompIdx - 1])) {
						return {statusCode: 400, message: '#stomp must not appear as an argument to a #robomerge command'}
					}
					segTokens.splice(stompIdx, 1)
					reconsiderArgs.additionalFlags = ['stomp']
				}
				const remaining = segTokens.join(' ')
				if (remaining) {
					commandSegments.push(remaining)
				}
			}
			const commandText = commandSegments.join(' | ')
			if (commandText) {
				reconsiderArgs.commandOverride = commandText
			}

			try {
				generalOpTarget.reconsider(query.who, cl, reconsiderArgs)
			}
			catch (err) {
				throw err
			}
			return OPERATION_SUCCESS
		
		case 'acknowledge':
			cl = parseInt(query.cl)

			if (isNaN(cl)) {
				return {statusCode: 400, message: 'Invalid CL parameter: ' + cl}
			}

			operationResult = generalOpTarget.acknowledge(query.who, cl)
			if (operationResult.success) {
				return OPERATION_SUCCESS
			} else {
				return { statusCode: 500, message: operationResult.message }
			}
			
		case 'unacknowledge':
			cl = parseInt(query.cl)

			if (isNaN(cl)) {
				return {statusCode: 400, message: 'Invalid CL parameter: ' + cl}
			}

			operationResult = generalOpTarget.unacknowledge(cl)
			if (operationResult.success) {
				return OPERATION_SUCCESS
			} 
			return { statusCode: 500, message: operationResult.message }

		// Requires: cl, workspace, target
		case 'create_shelf':
			cl = parseInt(query.cl)

			if (isNaN(cl)) {
				return { statusCode: 400, message: 'Invalid CL parameter: ' + cl }
			}
			const workspace : string = query.workspace
			if (!workspace) {
				return { statusCode: 400, message: 'Workspace parameter is required' }
			}

			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}

			if (bot.getNumConflicts() === 0) {
				return { statusCode: 400, message: 'No conflicts found.' }
			}

			// 'Shelve & Skip': once the shelf is created successfully, the edge bot also skips the CL
			const skipAfterShelf = query.skipAfterShelf === 'true'

			// Attempt to create shelf
			operationResult = await bot.createShelf(query.who, workspace, cl, target, skipAfterShelf, query.whoEmail)
			if (operationResult.success) {
				return { statusCode: 200, message: 'ok' }
			}
			return { statusCode: 500, message: operationResult.message }
			

		// Requires: cl, target
		case 'verifystomp':
			cl = parseInt(query.cl)
			if (isNaN(cl)) {
				return { statusCode: 400, message: 'Invalid CL parameter: ' + cl }
			}

			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}

			// Attempt to stomp changes
			let stompVerification = await bot.verifyStomp(cl, target)
			if (stompVerification.success) {
				return {
					statusCode: 200,
					message: JSON.stringify({
						message: stompVerification.message,
						nonBinaryFilesResolved: stompVerification.nonBinaryFilesResolved,
						remainingAllBinary: stompVerification.remainingAllBinary,
						files: stompVerification.svFiles,
						requestResult: stompVerification.requestResult,
						swarmURL: stompVerification.swarmURL,
						partialMessage: stompVerification.partialMessage
					} )
				}
			}

			this.logError('Error verifying stomp: ' + stompVerification.message)
			return { statusCode: 500, message: stompVerification.message }

		case 'stompchanges':
			cl = parseInt(query.cl)
			if (isNaN(cl)) {
				return { statusCode: 400, message: 'Invalid CL parameter: ' + cl }
			}

			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}

			// Attempt to stomp changes
			operationResult = await bot.stompChanges(query.who, cl, target, query.whoEmail)
			if (operationResult.success) {
				const response: any = { statusCode: 200, message: operationResult.message }
				if (operationResult.partialMessage) {
					response.partialMessage = operationResult.partialMessage
				}
				return response
			}
			this.logError('Error processing stomp: ' + operationResult.message)
			return { statusCode: 500, message: operationResult.message }

		// Requires: cl, target
		case 'verifyunlock':
			cl = parseInt(query.cl)
			if (isNaN(cl)) {
				return { statusCode: 400, message: 'Invalid CL parameter: ' + cl }
			}

			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}

			// Attempt to stomp changes
			let unlockVerification = await bot.verifyUnlock(cl, target)
			if (unlockVerification.success) {
				return { 
					statusCode: 200,
					message: JSON.stringify({
						message: unlockVerification.message,
						files: unlockVerification.lockedFiles,
						validRequest: unlockVerification.validRequest
					} )
				}
			}

			this.logError('Error verifying unlock: ' + unlockVerification.message)
			return { statusCode: 500, message: unlockVerification.message }

		case 'unlockchanges':
			cl = parseInt(query.cl)
			if (isNaN(cl)) {
				return { statusCode: 400, message: 'Invalid CL parameter: ' + cl }
			}

			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}

			// Attempt to unlock changes
			operationResult = await bot.unlockChanges(query.who, cl, target)
			if (operationResult.success) {
				return { statusCode: 200, message: operationResult.message }
			}
			this.logError('Error processing unlock: ' + operationResult.message)
			return { statusCode: 500, message: operationResult.message }

		// Requires: cl, target
		case 'approve':
			cl = parseInt(query.cl)
			if (isNaN(cl)) {
				return { statusCode: 400, message: 'Invalid CL parameter: ' + cl }
			}

			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}

			// Approve & Submit: bypass the approval gate and commit the change.
			// 403 only when the requester is not authorized; other failures (unknown
			// target, not blocked, CL mismatch) are bad requests.
			operationResult = await bot.approveAndSubmit(query.who, cl, target, query.whoEmail, query.tags !== undefined ? query.tags.split(',').filter(Boolean) : undefined)
			if (operationResult.success) {
				return { statusCode: 200, message: operationResult.message }
			}
			return { statusCode: operationResult.code === 'forbidden' ? 403 : 400, message: operationResult.message }

		// Requires: cl, target, shelfCl; optional resolvedBy (an automated resolver's name). Queues
		// a shelf resolving the blockage on cl; the outcome is the conflict's shelfSubmit status.
		case 'submit_shelf': {
			// whole numbers only: a typo like "12 34" must not submit (and delete) shelf 12
			const wholeNumber = (value: string | undefined) => /^\s*\d+\s*$/.test(value || '') ? parseInt(value!) : NaN
			cl = wholeNumber(query.cl)
			const shelfCl = wholeNumber(query.shelfCl)
			if (isNaN(cl) || isNaN(shelfCl)) {
				return { statusCode: 400, message: `Invalid CL parameter: cl=${query.cl}, shelfCl=${query.shelfCl}` }
			}

			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}

			const shelfResult = await bot.submitShelf(query.who, cl, target, shelfCl, query.whoEmail,
				query.tags !== undefined ? query.tags.split(',').filter(Boolean) : undefined, query.resolvedBy || undefined)
			if (shelfResult.success) {
				return { statusCode: 200, message: shelfResult.message }
			}
			return { statusCode: shelfResult.code === 'forbidden' ? 403 : 400, message: shelfResult.message }
		}

		// Read-only: who may approve this edge, for the approve page to show up front.
		case 'approveinfo':
			target = query.target
			if (!target) {
				return { statusCode: 400, message: 'Target parameter is required' }
			}
			const approvalInfoResult = await bot.getApprovalInfo(query.who, target, query.whoEmail, query.tags !== undefined ? query.tags.split(',').filter(Boolean) : undefined)
			if (!approvalInfoResult) {
				return { statusCode: 404, message: `${target} is not configured for approval` }
			}
			return { statusCode: 200, message: JSON.stringify(approvalInfoResult) }

		case 'bypassgatewindow':
			if (!edge) {
				return {statusCode: 400, message: 'Only valid to call for an edge'}
			}
			const sense = query.sense.toLowerCase().startsWith('t');
			const prefix = sense ? 'en' : 'dis'
			this.ipcLogger.info(`${query.who} ${prefix}abled gate window bypass on ${nodeName}->${edgeName}`)
			edge!.bypassGateWindow(sense)
			return { statusCode: 200, message: 'ok' }
		}

		return {statusCode: 404, message: 'Unrecognized node op: ' + operation}
	}
}