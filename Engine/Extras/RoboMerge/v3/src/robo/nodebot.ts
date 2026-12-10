// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import * as Sentry from '@sentry/node';
import * as p4util from '../common/p4util';
import { _nextTick, allSettledOrThrow } from '../common/helper';
import { ContextualLogger, sanitizeError } from '../common/logger';
import { Mailer, MailParams, Recipients } from '../common/mailer';
import { Change, ConflictedResolveNFile, DescribeResult, EdgeServer, ExclusiveFileDetails, PerforceContext, RoboWorkspace, coercePerforceWorkspace } from '../common/perforce';
import { IPCControls, NodeBotInterface, QueuedChange, ReconsiderArgs } from './bot-interfaces';
import { ApprovalOptions, BotConfig, EdgeOptions, NodeOptions } from './branchdefs'
import { BlockagePauseInfo, BranchStatus, computeBlockageOps, FailureKind } from './status-types';
import { AlreadyIntegrated, Blockage, Branch, BranchArg, BranchGraphInterface, ChangeInfo, EditableBranch, EndIntegratingToGateEvent, Failure } from './branch-interfaces';
import { GetStompVerificationResult, MergeConflictAdditionalInformation, MergeAction, OperationResult, PendingChange, ShelfSubmitResult }  from './branch-interfaces';
import { resolveBranchArg, ResolveResultAdditionalInfo, StompedRevision, StompVerification, StompVerificationFile, UnlockVerification }  from './branch-interfaces';
import { Conflicts, normalizeForFingerprint } from './conflicts';
import { EdgeBot, EdgeMergeResults } from './edgebot';
import { BotEventTriggers, UserNotificationEvent } from './events';
import { GraphBot } from './graphbot';
import { Session } from './session';
import { makeClLink, makePlainClLink, slackEscape, postToRobomergeAlerts, SlackMessages, swarmURLForBranch } from './notifications';
import { PerforceStatefulBot } from './perforce-stateful-bot';
import { RoboArgs } from './roboargs';
import { BlockageNodeOpUrls, OperationUrlHelper } from './roboserver';
import { Context } from './settings';
import { SlackMessage, SlackMessageField, SlackMessageStyles } from './slack';
import { PauseState } from './state-interfaces';
import { newTickJournal, TickJournal } from './tick-journal';
import { changelistFilters, combineMacros, computeTargets, descriptionParsers, filterMembership, FilterContext, ignoreUnknownTargetsFor, Membership, parseDescription, processOtherBotTargets, getIntegrationOwner, getNodeBotFullName, getNodeBotFullNameForLogging } from './targets';
import { checkShelfDescription, checkShelfSubmitBlockage, shelfAsMergeDescription, shelfSubmitUnavailable } from './shelf-submit';
import { Status } from './status';
import { GraphAPI } from './graph';

/**********************************
 * Bot monitoring a single stream
 **********************************/

export const ERROR_EMAIL_INTRO = 'RoboMerge needs your help:'
const DEFAULT_NAG_SCHEDULE = [10, 20, 30, 60]

const sameUser = (a?: string, b?: string) => (a || '').toLowerCase() === (b || '').toLowerCase()
const DEFAULT_ACKNOWLEDGED_NAG_SCHEDULE = [30, 30, 60]
const DEFAULT_ACKNOWLEDGED_NAG_LEEWAY = 15
const NAG_EMAIL_MIN_TIME_MINUTES = 60
const NAG_EMAIL_MIN_TIME_DESCRIPTION = 'an hour'
const ALLOWED_STOMPABLE_NONBINARY = [
	/\.collection$/
]

// Wall-clock budget for stomp verify. Leaves headroom under typical load
// balancer 60s timeouts
const STOMP_VERIFY_BUDGET_MS = 45_000

function isStompableNonBinary(filename: string) {
	for (const regex of ALLOWED_STOMPABLE_NONBINARY) {
		if (regex.test(filename)) {
			return true
		}
	}
	return false
}


type InfoResult = { info?: ChangeInfo, errors: any[], defer?: boolean, syntaxError?: boolean }

// notified: the requester has already been told why it failed
export type QueuedChangeOutcome = { mergeResult?: EdgeMergeResults, error?: string, notified?: boolean }

// One record from `p4 -ztag -Mj filelog` (one file per record). All values are
// strings in JSON output; some keys are dynamic (`rev0`, `change0`, `file0`,
// `erev0,1`, ...) so the type is open. depotFile is the only field we key on.
type FilelogZTagRecord = { depotFile?: string } & Record<string, string | undefined>


export class NodeBot extends PerforceStatefulBot implements NodeBotInterface {
	readonly graphBotName: string
	readonly branch: Branch
	readonly branchGraph: BranchGraphInterface
	private readonly edges: Map<string, EdgeBot>

	private nodeBotLogger : ContextualLogger

	tickJournal?: TickJournal
	
	private headCL = -1

	private readonly mailer: Mailer
	private readonly slackMessages?: SlackMessages
	protected readonly p4: PerforceContext

	private readonly conflicts: Conflicts
	private edgesQueuedToUnblock: Set<string>
	private queuedChanges: QueuedChange[]

	private readonly externalRobomergeUrl: string

	/**
		Every 10 ticks (initially 30 seconds) of no changes, skip a tick
	 */
	private ticksSinceLastNewP4Commit = 0
	private skipTickCounter = 0
	private deferredCl: number | null = null
	private deferredSince: Date | null = null

	// Catch-up scanning. null = healthy (single open-ended `p4 changes` per tick).
	// Set to a CL window when an open-ended query trips P4 maxscanrows; one chunked
	// query per tick from then on, doubling on success / halving on maxscanrows,
	// cleared once the bot has nearly caught up to head.
	private scanWindow: number | null = null
	// Set true when we've alerted operators that catch-up has wedged at the floor,
	// so we don't spam the alert channel every tick. Cleared when we make progress.
	private alertedCatchupStuck = false
	private static readonly INITIAL_SCAN_WINDOW = 100000
	private static readonly MAX_SCAN_WINDOW = 1000000
	private static readonly MIN_SCAN_WINDOW = 10000

	// Global (process-wide) network-failure alert state. A P4 query failure
	// (TCP timeout, server busy, connection reset) almost always clears on the
	// next tick, so we stay silent on the first failures and only alert if
	// queries keep failing for QUERY_FAILURE_ALERT_AFTER_MS with no clean gap --
	// a real, sustained outage rather than momentary busyness. A TCP timeout
	// typically trips every NodeBot at once, so the streak is tracked process-
	// wide (not per-bot) and exactly one alert goes out per outage. Once no
	// failure has been seen for QUERY_FAILURE_RECOVERY_GAP_MS, the next failure
	// starts a fresh outage.
	private static globalQueryFailureFirstAt: Date | null = null
	private static globalQueryFailureAlerted = false
	private static globalLastQueryFailureAt: Date | null = null
	// No failure for this long => the outage is considered cleared.
	private static readonly QUERY_FAILURE_RECOVERY_GAP_MS = 5 * 60 * 1000
	// Sustained failures for this long => post one alert.
	private static readonly QUERY_FAILURE_ALERT_AFTER_MS = 10 * 60 * 1000

	// required by Bot interface
	public isActive = false

	constructor(
		branchDef: Branch,
		readonly previewMode: boolean,
		mailer: Mailer,
		slackMessages: SlackMessages | undefined,
		externalUrl: string, 
		private readonly eventTriggers: BotEventTriggers,
		settings: Context,
		private readonly ubergraph: GraphAPI,
		// starts the request; the promise is its outcome, undefined if the bot isn't running to start it
		private onRequestQueued: (request: QueuedChange) => Promise<QueuedChangeOutcome> | undefined
	) {
		// Node initial CL used when creating new (sub-)graph: should be able to set initial CL of source node and have that apply to edges
		super(settings, reason => this.unblock(reason), branchDef.config.initialCL)
		
		this.branch = branchDef
		this.branchGraph = branchDef.parent
		this.graphBotName = this.branchGraph.botname
		this.nodeBotLogger = new ContextualLogger(this.fullNameForLogging, undefined, { bot: this.graphBotName, node: this.branch.name })
		this.slackMessages = slackMessages

		this.externalRobomergeUrl = externalUrl

		this.p4 = PerforceContext.getServerContext(this.nodeBotLogger, branchDef.config.streamServer)

		this.mailer = mailer

		const settingsQueuedCls = this.settings.get('queuedCls')
		// a submit_shelf caller was told it was queued; after a restart the shelf may have changed,
		// so it is not run unattended: it is dropped, and its status says so (below)
		const queuedAtStart: QueuedChange[] = Array.isArray(settingsQueuedCls) ? settingsQueuedCls : []
		this.queuedChanges = queuedAtStart.filter(q => !q.shelfCl)

		const settingsQueuedUnblocks = this.settings.get('edgesQueuedToUnblock')
		this.edgesQueuedToUnblock = new Set(Array.isArray(settingsQueuedUnblocks) ? settingsQueuedUnblocks : [])

		const settingsDeferredCl = this.settings.get('deferredCl')
		const settingsDeferredSince = this.settings.get('deferredSince')
		if (typeof settingsDeferredCl === 'number' && typeof settingsDeferredSince === 'number') {
			this.deferredCl = settingsDeferredCl
			this.deferredSince = new Date(settingsDeferredSince)
		}
		
		this.conflicts = new Conflicts(branchDef.upperName, eventTriggers, this.settings, externalUrl, this.branchGraph.config.reportToBuildHealth, this.nodeBotLogger)
		const dropped = queuedAtStart.filter(q => q.shelfCl)
		if (dropped.length > 0) {
			// after every field persistQueuedChanges reads is set
			this.persistQueuedChanges()
		}
		for (const request of dropped.filter(q => q.targetBranchName)) {
			const message = 'RoboMerge restarted before the shelf was submitted; request it again'
			this.conflicts.setShelfSubmitStatus(request.cl, request.targetBranchName!, { shelfCl: request.shelfCl!, by: request.resolvedBy || request.who,
				...(request.resolvedBy ? { requestedBy: request.who } : {}), state: 'refused', message })
			if (previewMode) {
				continue
			}
			this.sendErrorNotificationToUser(request.who, request.cl, `Shelf ${request.shelfCl} was not submitted for CL ${request.cl}`,
				`Shelf ${request.shelfCl} was not submitted to resolve CL ${request.cl} in ${request.targetBranchName}: ${message}`)
		}

		this.eventTriggers.onChangeParsed((info: ChangeInfo) => this.onGlobalChange(info))

		this.initTickJournal()

		// Finally after setup, create the edges. (Edges may rely on NodeBot data for setup, so always do this last.)
		this.edges = this.createEdges()
	}

	private createEdges(): Map<string, EdgeBot> {
		const targetEdgeMap = new Map<string, EdgeBot>()

		for (const branchName of this.branch.flowsTo) {
			const targetBranch = this.branchGraph.getBranch(branchName)

			if (!targetBranch) {
				const err = new Error(`Branch "${branchName}" does not seem to exist, cannot set up EdgeBot`)
				this.nodeBotLogger.printException(err)
				throw err
			}

			const key = branchName.toUpperCase()
			if (!targetEdgeMap.has(key)) {

				// Edge initial CL:
				// in decreasing order of precendence: stored last cl, configured initial cl, source node last cl
				// source cl covers case: pause node, create new stream, new edge should start from CL source node paused on
				const edgeBot = new EdgeBot(this, targetBranch, this.lastCl,
					this.branch.edgeProperties.get(targetBranch.upperName) || {},
					this.eventTriggers,
					(...args) => { return this.createEdgeBlockageInfo(targetBranch, ...args) },
					this.settings.getSubContext(['edges', branchName]),
					this.conflicts.findUnresolvedConflictByBranch(branchName)
				)

				targetEdgeMap.set(key, edgeBot)
			}
		}

		return targetEdgeMap
	}

	private printEdges() {
		let mapString = ""
		this.edges.forEach((_edgeBot, targetBranch) => {
			mapString += `${targetBranch},`
			
		});
		return mapString.slice(0, -1)
	}

	/**
	 * Gets an edge directly assigned to this NodeBot that matches a branch.
	 * @param branch Branch to match against Node's edges
	 * @throws {Error} If the branch argument does not have an immediate edge representing it for this NodeBot,
	 *  this will throw an error.
	 */
	getImmediateEdge(branch: BranchArg): EdgeBot | null {
		let branchName = resolveBranchArg(branch, true)
		return this.edges.get(branchName) || null
	}

	getEdgeIPCControls(branch: BranchArg): IPCControls | null {
		const edge = this.getImmediateEdge(branch)

		return edge ? edge.getIPCControls() : null  
	}

	hasEdge(branch: BranchArg): boolean {
		return !!this.getImmediateEdge(branch)
	}

	get isInCatchupMode() {
		return this.scanWindow !== null
	}

	// True depot head of the source branch, captured during catch-up's getChanges.
	// Used by edges to display an upper-bound on pending changes ("<= N") while in
	// catch-up. null when not in catch-up — gate.numChangesRemaining is exact then.
	depotHeadCl: number | null = null

	private async getChanges(startingCl: number) {
		const path = this.branch.rootPath
		this._log_action(`checking for changes in ${path}`, 'silly')

		try {
			if (startingCl <= 0) {
				// new bot with no initial CL set: start with latest change
				const change = await this.p4.latestChange(path)
				if (change) {
					return [change]
				}
				return []
			}

			// Wide-range fetch path. Bound the window in catch-up mode.
			if (this.scanWindow !== null) {
				const headChange = await this.p4.latestChange(path)
				if (!headChange) {
					return []
				}
				const headCl = headChange.change
				this.depotHeadCl = headCl
				const remainingGap = headCl - startingCl
				if (remainingGap <= 0) {
					return []
				}
				const until = Math.min(headCl, startingCl + this.scanWindow)

				const result = await this.p4.changesBetween(path, startingCl + 1, until)

				// We made it through a query — clear any prior stuck-alert state.
				if (result.length > 0) {
					this.alertedCatchupStuck = false
				}

				// Decide window for next tick.
				if (this.scanWindow * 2 >= remainingGap) {
					// Nearly caught up — go back to single-shot open-ended queries.
					this.nodeBotLogger.info(`${this.fullName} exiting catch-up mode (remaining gap ${remainingGap} CLs <= 2 * scanWindow ${this.scanWindow})`)
					this.scanWindow = null
					this.alertedCatchupStuck = false
					this.depotHeadCl = null
				}
				else if (this.scanWindow < NodeBot.MAX_SCAN_WINDOW) {
					// Expand on success or empty: catch up faster. Bounded by MAX_SCAN_WINDOW
					// and self-correcting via the maxscanrows shrink path if we overshoot.
					const prev = this.scanWindow
					this.scanWindow = Math.min(this.scanWindow * 2, NodeBot.MAX_SCAN_WINDOW)
					const reason = result.length === 0 ? 'empty chunk; expanding to find activity' : 'expanding to catch up faster'
					this.nodeBotLogger.info(`${this.fullName} catch-up scanWindow ${prev} -> ${this.scanWindow} (${reason})`)
				}
				return result
			}

			if (this.lastCl === startingCl) {
				const change = await this.p4.latestChange(path)
				if (change.change === startingCl) {
					return []
				}
				return await this.p4.changesBetween(path, startingCl + 1, change.change)
			}

			return await this.p4.changes(path, {since: startingCl})
		}
		catch (err) {
			// P4 errors can be thrown as arrays/strings, not just Error objects, so
			// normalise to a string for matching.
			const msg = err instanceof Error ? err.message : String(err)
			if (msg === "Expected exactly one change. Got 0") {
				return []
			}

			if (msg.includes('Too many rows scanned')) {
				if (this.scanWindow === null) {
					// First trip: enter catch-up mode silently. We can probably recover
					// by chunking — only alert if we later wedge.
					this.scanWindow = NodeBot.INITIAL_SCAN_WINDOW
					this.nodeBotLogger.info(`${this.fullName} entering catch-up mode (scanWindow=${this.scanWindow})`)
				}
				else if (this.scanWindow > NodeBot.MIN_SCAN_WINDOW) {
					// Shrink. Still recoverable; just log.
					const prev = this.scanWindow
					this.scanWindow = Math.max(NodeBot.MIN_SCAN_WINDOW, Math.floor(this.scanWindow / 2))
					this.nodeBotLogger.info(`${this.fullName} catch-up scanWindow ${prev} -> ${this.scanWindow} (maxscanrows; shrinking)`)
				}
				else {
					// Already at floor and still hitting maxscanrows — cannot recover automatically.
					this.nodeBotLogger.error(`${this.fullName} cannot query P4 for changes even at minimum scanWindow=${NodeBot.MIN_SCAN_WINDOW}; needs manual intervention`)
					if (!this.alertedCatchupStuck) {
						postToRobomergeAlerts(`@here ${this.fullName} cannot query P4 for changes since CL ${startingCl} even at minimum chunk size (${NodeBot.MIN_SCAN_WINDOW} CLs). Manual intervention required.`)
						this.alertedCatchupStuck = true
					}
				}
			}
			else {
				this.nodeBotLogger.printException(err, `${this.fullName} Error while querying P4 for changes`)
				// Stay quiet on transient failures; only alert once queries have
				// been failing continuously for QUERY_FAILURE_ALERT_AFTER_MS.
				const now = Date.now()
				const lastFailure = NodeBot.globalLastQueryFailureAt
				const startNewOutage = lastFailure === null ||
					now - lastFailure.getTime() > NodeBot.QUERY_FAILURE_RECOVERY_GAP_MS
				if (startNewOutage) {
					NodeBot.globalQueryFailureFirstAt = new Date(now)
					NodeBot.globalQueryFailureAlerted = false
				}
				else if (!NodeBot.globalQueryFailureAlerted &&
					NodeBot.globalQueryFailureFirstAt !== null &&
					now - NodeBot.globalQueryFailureFirstAt.getTime() >= NodeBot.QUERY_FAILURE_ALERT_AFTER_MS) {
					NodeBot.globalQueryFailureAlerted = true
					const minutes = Math.round((now - NodeBot.globalQueryFailureFirstAt.getTime()) / 60_000)
					postToRobomergeAlerts(`@here Robomerge has been failing to query P4 for changes for ${minutes} minutes without recovering - most recent: ${this.fullName}: \`${msg}\``)
				}
				NodeBot.globalLastQueryFailureAt = new Date(now)
			}
		}

		return []
	}

	public initTickJournal() {
		this.tickJournal = newTickJournal()
	}

	async setBotToLatestCl(): Promise<void> {
		return PerforceStatefulBot.setBotToLatestClInBranch(this, this.branch)
	}

	/** @return true if full tick completed, only used for analytics */
	async tick() {
		await Promise.all(Array.from(this.edges.values(), async edgeBot => edgeBot.tick()))
		if (this.previewMode) {
			return false
		}

		// Pre-tick

		if (this.edgesQueuedToUnblock.size > 0) {
			for (const edgeName of this.edgesQueuedToUnblock) {
				const edge = this.getImmediateEdge(edgeName)
				if (edge) {
					edge.unblock('queued unblock')
				}
				else {
					// could have been removed
					this.nodeBotLogger.warn(`Couldn't find edge ${edgeName} to unblock`)
				}
			}
			this.edgesQueuedToUnblock.clear()
			this.persistQueuedChanges()
		}

		// Find the changelist # to start our p4 changes command at
		let minCl = this.lastCl
		// Gather the list of available edges for tick -- edges may change mid-tick but we will only allow this set to perform integrations
		let availableEdges: Map<string, EdgeBot> = new Map<string, EdgeBot>()
		let availableEdgesAtCL: Map<number, Map<string, EdgeBot>> = new Map<number, Map<string, EdgeBot>>()

		// There must always be at least an empty availableEdges map at the minCl
		availableEdgesAtCL.set(minCl, new Map<string, EdgeBot>())

		this.conflicts.checkForResolvedConflicts(this.lastCl, this.edges)
		for (const edgeBot of this.edges.values()) {
			if (edgeBot.isAvailable) {
				availableEdges.set(edgeBot.targetBranch.upperName, edgeBot)
				let edgesAtCL = availableEdgesAtCL.get(edgeBot.lastCl) || new Map<string, EdgeBot>()
				edgesAtCL.set(edgeBot.targetBranch.upperName, edgeBot)
				availableEdgesAtCL.set(edgeBot.lastCl, edgesAtCL)

				if (edgeBot.lastCl > 0 && (minCl < 0 || edgeBot.lastCl < minCl)) {
					minCl = edgeBot.lastCl
				}
			}

			// reset integration timers - easier to do it here than on every integration code path
			// skip an edge a queued request is merging on; its timer is in use
			if (!edgeBot.isActive) {
				edgeBot.resetIntegrationTimestamp()
			}
		}
		// End Pre-tick

		// Re-evaluate outstanding syntax-error CLs on a fixed cadence. The normal change-list flow
		// would not revisit a CL that's already below this.lastCl, so without this step a description
		// edit could go unnoticed indefinitely.
		if (!this.isManuallyPaused) {
			await this.reparseOutstandingSyntaxErrors(availableEdges)
		}

		// see if our flow is paused
		if (this.isManuallyPaused) {
			this.nodeBotLogger.silly('tick() - This bot is manually paused')

			await _nextTick()
			return false
		}

		// see if our flow is blocked
		if (this.isBlocked) {
			this.nodeBotLogger.verbose('tick() - This bot is blocked')
			this.sendNagNotifications()
			await _nextTick()
			return false
		}

		// temp extra debugging for large catch-ups
		if (this.lastCl - minCl > 10000) {
			for (const edgeBot of this.edges.values()) {
				this.nodeBotLogger.info(`${edgeBot.displayName} --- cl: ${edgeBot.lastCl}, available: ${edgeBot.isAvailable}`)
			}
		}

		if (this.skipTickCounter > 0) {
			--this.skipTickCounter
			this.sendNagNotifications()		
			return false
		}

		/**
		 * Values for stream that becomes idle:
		 *			after n more ticks	total minutes  skip ticks	minutes between ticks
		 *				4 			 		2			1 			1
		 *				2					3			2			1.5
		 *				3					4.5			3			2
		 *				4					6.5			4			2.5
		 *				5					9			5			3
		 *				6					12			6			3.5

	triangle: 4, 6, 9, 13, 18 ...  (((n+1)*n)/2+3)/2, e.g. 3:((4*3)/2+3)/2 = 4.5
	simplified: (n²/2 + n/2 + 3)/2 = (n² + n + 6)/4

			gets to 5 minutes between skips (skip 9) after 25 minutes
		 */
		// process the list of changes from p4 changes
		const changes = await this.getChanges(minCl)
		if (changes.length === 0) {
			if (++this.ticksSinceLastNewP4Commit > 3) {
				// max gap of 5 minutes
				this.skipTickCounter = Math.min(this.ticksSinceLastNewP4Commit - 3, 9)
			}
		}
		else {
			this.ticksSinceLastNewP4Commit = 0
			this.headCL = changes[0].change

			if (!this.isAvailable) {
				this.nodeBotLogger.verbose(`Not processing changes due to unavailability.`)
				this.nodeBotLogger.debug(`Blocked? ${this.pauseState.isBlocked()}: ${this.pauseState.blockagePauseInfo}`)
				this.nodeBotLogger.debug(`Paused? ${this.pauseState.isManuallyPaused()}: ${this.pauseState.manualPauseInfo}`)
				this.nodeBotLogger.debug(`Availablity? ${this.pauseState.isAvailable()}: ${this.pauseState.availableInfo}`)
			}
			else {
				// make sure the list is sorted in ascending order
				changes.sort((a, b) => a.change - b.change)
				// allSettled: a failure must not end the tick while other groups still hold edge client locks
				await allSettledOrThrow(Array.from(availableEdgesAtCL.entries()).map(async ([minCL,edgesAtCL]) => this._processListOfChanges(edgesAtCL, minCL, changes)));
			}
		}
		this.sendNagNotifications()
		return true
	}

	queueEdgeUnblock(targetUpperName: string) {
		this.edgesQueuedToUnblock.add(targetUpperName)
	}

	// The merge result, or why the request did not get as far as merging
	async processQueuedChange(fromQueue: QueuedChange): Promise<QueuedChangeOutcome> {
		if (this.previewMode) {
			this._log_action(`(PREVIEW MODE) - Skipping manually queued change ${fromQueue.cl} on ${this.fullName}, requested by ${fromQueue.who}`)
			return { error: 'RoboMerge is in preview mode' }
		}
		let logMessage = `Processing manually queued change ${fromQueue.cl} on ${this.fullName}, requested by ${fromQueue.who}`
		if (fromQueue.workspace) {
			logMessage += `, in workspace ${fromQueue.workspace}`
		}
		if (fromQueue.timestamp) {
			logMessage += ` (delay: ${Math.round((Date.now() - fromQueue.timestamp) / 1000)})`
		}
	
		let specifiedTargetBranch : Branch | null = null
		if (fromQueue.targetBranchName) {
			specifiedTargetBranch = this._getBranch(fromQueue.targetBranchName)

			if (!specifiedTargetBranch) {
				await this.sendErrorNotificationToUser(
					fromQueue.who,
					fromQueue.cl,
					`Invalid Reconsider Request -- Branch "${fromQueue.targetBranchName}" does not exist`,
					`Manually queued change ${fromQueue.cl} on ${this.fullName}, requested by ${fromQueue.who}, ` +
						`specifies non-existant branch ${fromQueue.targetBranchName}. Aborting reconsider.`
				)
				return { error: `Branch "${fromQueue.targetBranchName}" does not exist`, notified: true }
			}
			else if (specifiedTargetBranch === this.branch) {
				await this.sendErrorNotificationToUser(
					fromQueue.who,
					fromQueue.cl,
					`Invalid Reconsider Request -- Trying to merge "${fromQueue.targetBranchName}" into itself`,
					`Manually queued change ${fromQueue.cl} on ${this.fullName}, requested by ${fromQueue.who}, ` +
						`specifies integration from branch ${fromQueue.targetBranchName} into itself. Aborting reconsider.`
				)
				return { error: `Cannot merge ${fromQueue.targetBranchName} into itself`, notified: true }
			}

			logMessage += `, targeted specifically at ${specifiedTargetBranch.name}`
		}

		this._log_action(logMessage)

		// Get Change object from P4 for queued cl
		const changeResult = await this._getChange(fromQueue.cl)

		if (typeof changeResult === 'string') {
			const clUnknown = /Change \d+ unknown/i.test(changeResult)

			let reconsiderSubject: string
			let reconsiderErrorMessage = `While processing manually queued change ${fromQueue.cl} on ${this.fullName}`
			reconsiderErrorMessage += specifiedTargetBranch ? `, targeted specifically at ${specifiedTargetBranch.name}` : ''

			if (clUnknown) {
				reconsiderSubject = `Reconsider Request Failed -- CL Does Not Exist`
				reconsiderErrorMessage += `\n\nChange ${fromQueue.cl} does not exist in Perforce.`
			}
			else {
				reconsiderSubject = `Reconsider Request Failed -- Error Querying Perforce`
				reconsiderErrorMessage += `\n\nError while querying P4 for change ${fromQueue.cl}: ${changeResult}`
			}

			await this.sendErrorNotificationToUser(
				fromQueue.who,
				fromQueue.cl,
				reconsiderSubject,
				reconsiderErrorMessage
			)

			this.nodeBotLogger.error(`${this.fullName} - Error while querying P4 for change ${fromQueue.cl}: ${changeResult}`)
			// @todo email admin page user when users have to log in
			// any way to show error without blocking page?
			return { error: reconsiderSubject, notified: true }
		}

		// prep the change
		const change = changeResult as Change
		change.isUserRequest = true

		// Check if the change exceeds the maximum file limit for reconsider requests
		if (RoboArgs.maxReconsiderFiles > 0) {
			try {
				const sizeResult = await this.p4.sizes(`${this.branch.rootPath}@=${change.change}`, true)
				const fileCount = sizeResult[0].fileCount

				if (fileCount > RoboArgs.maxReconsiderFiles) {
					const limitExceededMessage = `Reconsider request for CL ${fromQueue.cl} on ${this.fullName} exceeds the maximum file limit.\n\n` +
						`This change contains ${fileCount} file(s), but the maximum allowed for reconsider is ${RoboArgs.maxReconsiderFiles}.\n\n` +
						`Please perform this merge manually instead of using the reconsider feature.`

					await this.sendErrorNotificationToUser(
						fromQueue.who,
						fromQueue.cl,
						`Reconsider Request Rejected -- Too Many Files`,
						limitExceededMessage
					)

					this.nodeBotLogger.warn(`${this.fullName} - Reconsider request for CL ${fromQueue.cl} rejected: ${fileCount} files exceeds limit of ${RoboArgs.maxReconsiderFiles}`)
					return { error: `CL ${fromQueue.cl} has ${fileCount} files, more than the ${RoboArgs.maxReconsiderFiles} allowed for a request`, notified: true }
				}
			}
			catch (err) {
				const errorMessage = `Reconsider request for CL ${fromQueue.cl} on ${this.fullName} could not be processed.\n\n` +
					`Failed to check file count: ${err}\n\n` +
					`Please contact your Robomerge administrator or perform this merge manually.`

				await this.sendErrorNotificationToUser(
					fromQueue.who,
					fromQueue.cl,
					`Reconsider Request Failed -- Unable to Verify File Count`,
					errorMessage
				)

				this.nodeBotLogger.error(`${this.fullName} - Failed to check file count for CL ${fromQueue.cl}: ${err}`)
				return { error: `Unable to check the file count of CL ${fromQueue.cl}`, notified: true }
			}
		}

		const additionalFlags = fromQueue.additionalFlags || []
		// By default, we'll submit any changes as a result of processing the CL. In some cases, such as
		// the create a shelf feature, we actually want to hold off on submitting any changes.
		if (additionalFlags.indexOf('createashelf') !== -1) {
			change.forceCreateAShelf = true
		}
		// 'Shelve & Skip': implies creating a shelf; the skip is performed server-side by the edge
		// bot only once the shelf has actually been created (see EdgeBot.performSkipAfterShelf).
		if (additionalFlags.indexOf('skipaftershelf') !== -1) {
			change.forceCreateAShelf = true
			change.skipAfterShelf = true
		}
		if (additionalFlags.indexOf('sendnoshelfnotification') != -1) {
			change.sendNoShelfNotification = true
		}

		// Stomp Changes support
		if (additionalFlags.indexOf('stomp') !== -1) {
			change.forceStompChanges = true
		}
		// Approve & Submit: bypass the approval gate and commit this change
		if (additionalFlags.indexOf('approved') !== -1) {
			change.forceApproved = true
		}
		// submit_shelf: the resolver's shelf is the merge
		if (additionalFlags.indexOf('submitshelf') !== -1 && fromQueue.shelfCl) {
			change.resolverShelf = { cl: fromQueue.shelfCl, resolvedBy: fromQueue.resolvedBy || fromQueue.who,
				...(fromQueue.resolverDescription ? { description: fromQueue.resolverDescription } : {}) }
		}
		change.additionalDescriptionText = fromQueue.description
		if (fromQueue.commandOverride) {
			change.commandOverride = fromQueue.commandOverride
		}
		// regular reconsiders, make sure edge target is included
		else if (specifiedTargetBranch && !change.forceCreateAShelf && !change.forceStompChanges && !change.resolverShelf) {
			// new behaviour: make target explicit
			change.commandOverride = `#robomerge[${this.branchGraph.botname}] ${specifiedTargetBranch.upperName}`
			change.accumulateCommandOverride = true
		}

		// A person who submits a shelf owns the merge, as with a stomp. An automated resolver
		// (named by resolvedBy) doesn't, so later blockages downstream still go to a person.
		const ownerOverride = fromQueue.resolvedBy ? undefined : fromQueue.who

		// process just this change
		const mergeResult = await this._processAndMergeCl(new Map<string, EdgeBot>(this.edges), change, true, ownerOverride, fromQueue.workspace, specifiedTargetBranch)

		// mergeResult.errors only carries pre-dispatch failures — "Nothing to do
		// for CL X" (no targets resolved) and the workspace-override-multi-target
		// precondition. Per-edge integration errors (merge conflict, exclusive
		// checkout, commit failure, …) are reported to the user by handleMergeFailure
		// inside the edge's performMerge path and deliberately not added here (see
		// EdgeMergeResults.addIntegrationResult). So any error that does appear here
		// is genuinely one that only this fallback can surface.
		if (mergeResult.errors.length > 0 && change.isUserRequest) {
			if (mergeResult.syntaxError) {
				// handleSyntaxError already DM'd the owner the actual syntax errors. Don't
				// follow it with a misleading "no targets found" message — the targets were
				// dropped because the description didn't parse, not because none matched.
				await this.sendErrorNotificationToUser(
					fromQueue.who,
					fromQueue.cl,
					`Reconsider Request Failed -- Syntax Error`,
					`Reconsider of change ${fromQueue.cl} on ${this.fullName} failed: the changelist description contains RoboMerge syntax errors (see the syntax error message above for details).`
				)
			}
			else {
				await this.sendErrorNotificationToUser(
					fromQueue.who,
					fromQueue.cl,
					`Reconsider Request Failed -- No Matching Targets`,
					`While processing manually queued change ${fromQueue.cl} on ${this.fullName}: no targets were found to integrate to.\n\n` +
					`If you specified a #robomerge directive without a bot qualifier, try qualifying it explicitly: ` +
					`#robomerge[${this.graphBotName}] <target>`
				)
			}
		}
		return { mergeResult, notified: mergeResult.errors.length > 0 }
	}

	get displayName() {
		return this.branch.displayName
	}
	get fullName() {
		return getNodeBotFullName(this.graphBotName, this.branch.name)
	}
	get fullNameForLogging() {
		return getNodeBotFullNameForLogging(this.graphBotName, this.branch.name)
	}
	protected get logger() {
		return this.nodeBotLogger
	}

	pause(message: string, owner: string) {
		if (this.isManuallyPaused) {
			return
		}

		super.pause(message, owner)
		this.eventTriggers.reportPause({ 
			message,
			owner, 
			nodeOrEdgeName: this.displayName,
			sourceBranchUpperName: this.branch.upperName, 
			targetBranchUpperName: this.branch.upperName
		})
	}

	unpause(requester: string) {
		if (!this.isManuallyPaused) {
			return
		}

		super.unpause(requester)
		this.eventTriggers.reportUnpause({
			owner: requester, 
			nodeOrEdgeName: this.displayName,
			sourceBranchUpperName: this.branch.upperName, 
			targetBranchUpperName: this.branch.upperName
		})
	}

	forceSetLastClWithContext(value: number, culprit: string, reason: string, _?: boolean, isSkip?: boolean, skipReasonCode?: string) {
		const prevValue = this._forceSetLastCl_NoReset(value)

		if (prevValue !== value) {
			this.onForcedLastCl(this.displayName, this.branch.upperName, value, prevValue, culprit, reason, isSkip, skipReasonCode)
		}
		return prevValue
	}
	
	setGateCl(_1: number, _2: string, _3:string): Promise<number | null> {
		const err = new Error('setGateCl not implemented on NodeBot')
		this.nodeBotLogger.printException(err)
		throw err
	}

	setTemporaryGate(_1: number, _2: string, _3: string): Promise<number | null> {
		const err = new Error('setTemporaryGate not implemented on NodeBot')
		this.nodeBotLogger.printException(err)
		throw err
	}

	clearTemporaryGate(_1: string, _2: string): void {
		const err = new Error('clearTemporaryGate not implemented on NodeBot')
		this.nodeBotLogger.printException(err)
		throw err
	}

	onForcedLastCl(nodeOrEdgeName: string, targetBranchUpperName: string, forcedCl: number, previousCl: number, culprit: string, reason: string, isSkip?: boolean, skipReasonCode?: string) {
		this.conflicts.onForcedLastCl({nodeOrEdgeName, sourceBranchUpperName: this.branch.upperName, targetBranchUpperName, forcedCl, previousCl, culprit, reason, isSkip, skipReasonCode})
	}

	persistQueuedChanges() {
		this.settings.set('queuedCls', this.queuedChanges);
		this.settings.set('edgesQueuedToUnblock', [...this.edgesQueuedToUnblock]);
	}

	private persistDeferralState() {
		this.settings.set('deferredCl', this.deferredCl)
		this.settings.set('deferredSince', this.deferredSince ? this.deferredSince.getTime() : null)
	}

	// callerReportsDuplicate: the caller tells the requester about a duplicate itself, so no DM
	reconsider(instigator: string, changenum: number, additionalArgs?: Partial<ReconsiderArgs>, callerReportsDuplicate = false) {
		const queued = this.queueRequest(instigator, changenum, additionalArgs, callerReportsDuplicate)
		if (typeof queued === 'string') {
			return queued
		}
		this.onRequestQueued(queued)
		return null
	}

	// The queued request, or for a duplicate, who asked first
	private queueRequest(instigator: string, changenum: number, additionalArgs: Partial<ReconsiderArgs> | undefined, callerReportsDuplicate: boolean): QueuedChange | string {
		const targetBranchName = additionalArgs && additionalArgs.targetBranchName
		// manually queue
		let logMessage = `Queueing reconsider of CL ${changenum} on ${this.fullName}, requested by ${instigator}`
		if (targetBranchName) {
			logMessage += ', target: ' + targetBranchName
		}
		if (additionalArgs) {
			if (additionalArgs.additionalFlags) {
				logMessage += `, (${additionalArgs.additionalFlags.join(', ')})`
			}
			if (additionalArgs.commandOverride) {
				logMessage += ', with command ' + additionalArgs.commandOverride
			}
		}
		this.nodeBotLogger.info(logMessage);

		// A repeated click (e.g. double-clicked Stomp) must not queue a second copy of the same request
		const flagKey = (flags?: string[]) => (flags || []).slice().sort().join(',')
		// Shelves differ by workspace, so each requester still gets their own. Description is left
		// out: a stomp's names its requester.
		const duplicate = this.queuedChanges.find(q => q.cl === changenum
			&& q.targetBranchName === targetBranchName
			&& q.workspace === additionalArgs?.workspace
			&& q.commandOverride === additionalArgs?.commandOverride
			&& q.shelfCl === additionalArgs?.shelfCl
			&& flagKey(q.additionalFlags) === flagKey(additionalArgs?.additionalFlags))
		if (duplicate) {
			const firstRequester = duplicate.who || 'someone else'
			if (!callerReportsDuplicate && !sameUser(firstRequester, instigator)) {
				const text = `CL ${changenum}${targetBranchName ? ` to ${targetBranchName}` : ''}: ${firstRequester} already requested this, ` +
					`so your request was not queued. ${firstRequester} will get the result.`
				this.notifyUser({
					who: instigator,
					cl: changenum,
					subject: `Duplicate request for CL ${changenum}`,
					slackText: text,
					slackStyle: SlackMessageStyles.WARNING,
					emailIntro: text,
					emailBody: `Requested on ${this.fullName}.`
				})
			}
			return firstRequester
		}

		const request: QueuedChange = {cl: changenum, who: instigator, timestamp: Date.now(), ...(additionalArgs || {})}
		this.queuedChanges.push(request);
		this.persistQueuedChanges();
		return request
	}

	// A request already merged the CL this edge is blocked on; the edge unblocks once the
	// target branch picks up the merge. Callers have checked the edge is blocked on changeCl.
	private blockageAlreadyMerged(edge: EdgeBot, changeCl: number, targetBranch: Branch) {
		const merged = edge.blockageMerged
		if (!merged || merged.cl !== changeCl) {
			return null
		}
		return `CL ${changeCl} was already merged to ${targetBranch.name} by ${merged.by}. The blockage clears once ${targetBranch.name} picks up the merge.`
	}

	get queuedRequests(): readonly QueuedChange[] {
		return this.queuedChanges
	}

	// Removed only once it has run, so the dashboard and dedupe see it until then
	removeQueuedRequest(request: QueuedChange) {
		const index = this.queuedChanges.indexOf(request)
		if (index >= 0) {
			this.queuedChanges.splice(index, 1)
		}
	}

	// The checks the skip buttons make before offering a skip, for callers that skip without them
	checkSkip(changeCl: number, targetBranchName: string): OperationResult {
		const relevantEdge = this.getImmediateEdge(targetBranchName)
		if (!relevantEdge) {
			return { success: false, message: `${this.fullName}: Cannot find edge for branch "${targetBranchName}"` }
		}
		if (relevantEdge.disallowSkip) {
			return { success: false, message: `Skipping is disabled for ${targetBranchName}` }
		}
		const blockageInfo = relevantEdge.isBlocked ? relevantEdge.pauseState.blockagePauseInfo as BlockagePauseInfo : null
		if (!blockageInfo || blockageInfo.change !== changeCl) {
			return { success: false, message: `${targetBranchName} is not blocked at CL ${changeCl}` }
		}
		const alreadyMerged = this.blockageAlreadyMerged(relevantEdge, changeCl, relevantEdge.targetBranch)
		if (alreadyMerged) {
			return { success: false, message: alreadyMerged }
		}
		return { success: true, message: 'ok' }
	}

	async createShelf(owner: string, workspace: string, changeCl: number, targetBranchName: string, skipAfterShelf = false, ownerEmail?: string): Promise<OperationResult> {
		// Ensure this is a valid request
		// Parameter validation (should not be blank)
		if (!owner || !workspace || !changeCl || !targetBranchName) {
			return { success: false, message: "Missing parameters for createShelf node operation" }
		}

		const relevantEdge = this.getImmediateEdge(targetBranchName)

		if (!relevantEdge) {
			return { success: false, message: `${this.fullName}: Cannot find edge for branch "${targetBranchName}"` }
		}

		// 'Shelve & Skip' also skips the conflict, so reject up-front if skipping is disabled
		// for this edge.
		if (skipAfterShelf && relevantEdge.disallowSkip) {
			return { success: false, message: `Skipping is disabled for ${targetBranchName}, so 'Shelve & Skip' is not available. Create a shelf without skipping instead.` }
		}

		// Ensure we're paused on a non-manual pause blockage
		if (!relevantEdge.isBlocked) {
			return { success: false, message: "Edge needs to be blocked on a conflict to create a shelf" }
		}

		const blockageInfo = (relevantEdge.pauseState.blockagePauseInfo as BlockagePauseInfo)

		// We've ensured we're on a blockage now. Make sure the CL is still valid.
		if (blockageInfo.change !== changeCl) {
			return { success: false, message: `Requested change CL "${changeCl}" does not match blockage change CL "${blockageInfo.change}"` }
		}

		let conflict = this.conflicts.getConflictByChangeCl(changeCl, targetBranchName)

		if (!conflict) {
			return { success: false, message: `Unable to retrieve conflict for CL ${changeCl} merging to ${targetBranchName}. Unable to create a shelf, please contact Robomerge support.` }
		}
		// Authorize against the single source of truth (same check the UI/Slack use to
		// offer the button), so a stale or hand-crafted request can't create a shelf
		// for a kind that doesn't support it (e.g. an exclusive checkout).
		if (!computeBlockageOps({ kind: conflict.kind, hasAction: !!conflict.targetBranchName }).shelf) {
			return { success: false, message: `Cannot create a shelf for a '${conflict.kind}' blockage in ${targetBranchName}.` }
		}

		let shelfOwner = owner
		if (ownerEmail) {
			const resolved = await this.p4.getUserByEmail(ownerEmail)
			if (resolved === null) {
				return { success: false, message: `No Perforce user found with email ${ownerEmail}` }
			}
			shelfOwner = resolved || owner
		}

		// Redo the merge, this time specifying the workspace to place the shelf in. For
		// 'Shelve & Skip', also tag the change so the edge bot skips the CL once the shelf
		// has been created successfully (see EdgeBot.performSkipAfterShelf).
		const additionalFlags = skipAfterShelf ? ['createashelf', 'skipaftershelf'] : ['createashelf']
		this.reconsider(shelfOwner, changeCl, {additionalFlags, workspace, targetBranchName})

		const successMessage = skipAfterShelf
			? `Requested CL ${changeCl} successfully sent to bot for shelf creation; the merge will be skipped once the shelf is created successfully`
			: `Requested CL ${changeCl} successfully sent to bot for reconsideration and shelf creation`
		return { success: true, message: successMessage }
	}

	private stompFailureResult(message: string): StompVerification {
		return {
			success: false,
			message,
			swarmURL: this.p4.swarmURL
		}
	}
	/* 
	 * In order to verify a stomp request, we need to:
	 *  1. process the CL using the normal Robomerge process
	 *  2. Resolve any files that are safely resolvable
	 *  3. Report files that could not be safely resolved automatically
	 *  4. Return the report to the user.
	 *  5. If this is purely for verification (and not a precursor to performing the stomp), revert the leftover changelist
	 */
	async verifyStomp(changeCl: number, targetBranchName: string) : Promise<StompVerification> {
		this._log_action(`Verifying stomp request of CL ${changeCl} to ${targetBranchName}`, "verbose")

		if (!changeCl || !targetBranchName) {
			return this.stompFailureResult("Missing parameters for stomp node operation")
		}

		const targetBranch = this._getBranch(targetBranchName)

		if (!targetBranch) {
			return this.stompFailureResult(`Unable to retrieve branch infomation for "${targetBranchName}". Unable to stomp, please contact Robomerge support."`)
		}

		const edge = this.getImmediateEdge(targetBranch)

		if (!edge) {
			return this.stompFailureResult(`This bot has no edge for specified branch "${targetBranch.name}" on ${this.fullName}`)
		}

		// Check the blockage once we hold the edge's client, so a request that ran first is accounted for.
		// The merge path calls _evaluateConflictForStomp while already holding it.
		return edge.withExclusiveClient(() => this.verifyStompHoldingClient(edge, changeCl, targetBranch))
	}

	private async verifyStompHoldingClient(edge: EdgeBot, changeCl: number, targetBranch: Branch) : Promise<StompVerification> {
		// Ensure we're paused on a non-manual pause blockage
		if (!edge.isBlocked) {
			return this.stompFailureResult("Branch needs to have conflict to stomp changes")
		}

		// Get the pause info of the edge
		const blockageInfo = edge.pauseState.blockagePauseInfo!

		// We've ensured we're on a blockage now. Make sure the CL is still valid.
		if (blockageInfo.change !== changeCl) {
			return this.stompFailureResult(`Requested change CL "${changeCl}" does not match blockage change CL "${blockageInfo.change}"`)
		}
		const alreadyMerged = this.blockageAlreadyMerged(edge, changeCl, targetBranch)
		if (alreadyMerged) {
			return this.stompFailureResult(alreadyMerged)
		}

		let conflict = this.conflicts.getConflictByChangeCl(changeCl, targetBranch)

		if (!conflict) {
			return this.stompFailureResult(`Unable to retrieve conflict for CL ${changeCl} merging to ${targetBranch.name}. Unable to stomp, please contact Robomerge support.`)
		}
		if (conflict.kind === 'Exclusive check-out') {
			return this.stompFailureResult(`Unable to stomp changes over exclusive checkout to files in ${targetBranch.name}. ` + 
				`Unable to stomp, please revert the locked files in ${targetBranch.name} or contact Robomerge support.`)
		}

		return this._evaluateConflictForStomp(changeCl, targetBranch, blockageInfo.additionalInfo)
	}

	async _evaluateConflictForStomp(changeCl: number, targetBranch: Readonly<EditableBranch>, mergeConflictInfo: MergeConflictAdditionalInformation) : Promise<StompVerification>
	{
		try {
			// Check for limited info mode first
			if (mergeConflictInfo.limitedInfoMode) {
				return await this._evaluateConflictForStompLimitedMode(changeCl, mergeConflictInfo)
			}

			if (!mergeConflictInfo.describeResult) {
				return this.stompFailureResult(mergeConflictInfo.disableStompReason || "DescribeResult missing for unknown reason")
			}

			// Get what is left to resolve out of the changelist
			const resolveResult = Object.assign(new ResolveResultAdditionalInfo(), mergeConflictInfo.resolveResult)

			if (!resolveResult.hasConflict()) {
				return this.stompFailureResult(`No conflict found resolving CL ${changeCl}`)
			}
			if (!resolveResult.successfullyParsedConflicts) {
				return this.stompFailureResult(`Encountered error enumerating conflicting files after integration attempt: ${resolveResult.parsingError}`)
			}


			/* 
			 * Now that we have the resolve result sitting in changelist, we need to analyze the results of the resolve.
			 * #1 -- Process each file in the changelist to determine if only binary files remain, and catalog which revisions on these files will be stomped
			 *       NOTE: Integrations to task streams do not show up in p4 filelog on source files, only target files. 
			 *             Because our calculateStompedRevisions() uses information from the "fromFile" field out of the resolve command, our code breaks when the target is a task stream.
			 *             Skip calculating stomped revisions in '//Tasks/' streams
			 * #2 -- Determine if any of the resolved files were non-binary to display warning to user that this will be a mixed merge,
			 * 			 which may have dangers if the resolve files were code and relied on binary file changes.
			 */

			const skipStompedRevisions = targetBranch.rootPath.startsWith('//Tasks/')
			
			// Start collecting data used by the requestor
			let svFiles : StompVerificationFile[] = []

			// Get information about the pending changelist as a whole
			const remainingFiles = resolveResult.getConflicts()
			if (remainingFiles.length > 0) {
				// Chunks run in parallel via Promise.all so wall-clock scales with
				// chunk count, not file count. ConflictedResolveNFile.clientFile is
				// the LOCAL disk path (matches p4 where's `path` field), while p4
				// where's `clientFile` is client-syntax — index both so lookup works
				// regardless of which form the caller's clientFile happens to be in.
				const chunks: ConflictedResolveNFile[][] = []
				const batchSize = RoboArgs.stompVerifyBatchSize
				for (let i = 0; i < remainingFiles.length; i += batchSize) {
					chunks.push(remainingFiles.slice(i, i + batchSize))
				}
				// the caller holds the edge's client lock: every call must stop before an error releases it
				const allWhereResults = await allSettledOrThrow(chunks.map(batch =>
					this.p4.where(mergeConflictInfo.client, batch.map(f => f.clientFile))))

				const inputToDepot = new Map<string, string>()
				for (const whereResults of allWhereResults) {
					for (const r of whereResults) {
						if (!r.depotFile) continue
						if (r.path) inputToDepot.set(r.path, r.depotFile)
						if (r.clientFile) inputToDepot.set(r.clientFile, r.depotFile)
					}
				}
				for (const f of remainingFiles) {
					const depotFile = inputToDepot.get(f.clientFile)
					if (!depotFile) {
						throw new Error(`Error retrieving depot path for the merge target of ${f.clientFile}`)
					}
					f.targetDepotFile = depotFile
				}
			}

			let remainingAllBinary = true
			let nonBinaryFilesResolved = false

			const getRemainingFile = function (fromFile: string, remainingFiles: ConflictedResolveNFile[]) {
				for (const remainingFile of remainingFiles) {
					if (fromFile === remainingFile.targetDepotFile) {
						return remainingFile
					}
				}
				return null
			}
			
			// First pass over the describe entries: build the StompVerificationFile
			// for each, and queue up the calculateStompedRevisions work as jobs to
			// be run in parallel below.
			const stompedRevisionsJobs: { fileIndex: number, remainingFile: ConflictedResolveNFile, depotFile: string }[] = []

			for (const file of mergeConflictInfo.describeResult.entries) {
				// Check if this file is still remaining in the changelist with a conflict
				const remainingFile = getRemainingFile(file.depotFile, remainingFiles)
				const resolved = !remainingFile
				const stompable = file.type.startsWith('binary') || isStompableNonBinary(file.depotFile)

				const stompVerificationFile: StompVerificationFile = {
					filetype: file.type,
					stompedRevisionsSkipped: false,
					stompedRevisionsCalculationIssues: false,
					resolved,
					targetFileName: file.depotFile,
					stompedRevisions: [] // default; overwritten below for skip/null cases or by worker
				}

				if (!stompable) {
					if (resolved) {
						// If this is a non-binary file that has been resolved, warn user this is a mixed merge
						nonBinaryFilesResolved = true
					} else {
						// If this is a non-binary file that has been not been resolved, flag stomp request as non-valid
						remainingAllBinary = false
					}
				}

				if (!resolved) {
					if (file.depotFile.startsWith('//Tasks/')) {
						// Source file lives in a task stream — no integration history to walk
						stompVerificationFile.stompedRevisionsSkipped = true
						stompVerificationFile.stompedRevisions = null
					}
					else if (!skipStompedRevisions) {
						// Defer the actual calculateStompedRevisions call to the worker pool
						stompedRevisionsJobs.push({
							fileIndex: svFiles.length,
							remainingFile: remainingFile!,
							depotFile: file.depotFile
						})
					}
					// else: target stream is //Tasks/ — leave stompedRevisions as []
					stompVerificationFile.resolveResult = remainingFile!
				}

				svFiles.push(stompVerificationFile)
			}

			// Run the deferred stomped-revisions jobs in parallel with bounded concurrency
			const jobResult = await this._runStompedRevisionsJobs(
				stompedRevisionsJobs,
				svFiles,
				Date.now() + STOMP_VERIFY_BUDGET_MS,
				changeCl,
				resolveResult,
			)
			const stompedRevisionsCalculationIssues = jobResult.calculationIssueCount > 0

			let returnResult : StompVerification = {
				success: true,
				message: "TBD",
				nonBinaryFilesResolved,
				remainingAllBinary,
				svFiles,
				swarmURL: this.p4.swarmURL
			}

			if (!remainingAllBinary) {
				returnResult.message = "Invalid Request: Not all remaining files are binary"
				returnResult.requestResult = 'Invalid'
			}
			else {
				returnResult.requestResult = 'Valid'
				if (stompedRevisionsCalculationIssues) {
					returnResult.message = "Valid Request, but encountered issues calculating stomped revisions on some files"
					if (this.tickJournal) {
						// Alert our analytics that we ran into this issue
						++this.tickJournal.stompedRevisionsCalculationIssues
					}
				}
				else if (jobResult.timedOutCount > 0) {
					returnResult.message = "Valid Request (stomp verify hit time budget — some stomped-revision history skipped)"
				}
				else {
					returnResult.message = "Valid Request"
				}
			}

			if (jobResult.timedOutCount > 0) {
				returnResult.partialMessage = `Stomped-revision history could not be retrieved for ${jobResult.timedOutCount} of ${stompedRevisionsJobs.length} file(s) within ${STOMP_VERIFY_BUDGET_MS / 1000}s. The stomp can still proceed, but the #fyi author list may be incomplete.`
			}

			// Finally return the results
			return returnResult
			
		} catch (error) {
			return this.stompFailureResult(`Encountered error processing ${changeCl}: ${error}`)
		}
	}

	private async _evaluateConflictForStompLimitedMode(changeCl: number, mergeConflictInfo: MergeConflictAdditionalInformation): Promise<StompVerification> {
		try {
			// Get resolve result to check for conflicts
			const resolveResult = Object.assign(new ResolveResultAdditionalInfo(), mergeConflictInfo.resolveResult)

			if (!resolveResult.hasConflict()) {
				return this.stompFailureResult(`No conflict found resolving CL ${changeCl}`)
			}
			if (!resolveResult.successfullyParsedConflicts) {
				return this.stompFailureResult(`Encountered error enumerating conflicting files after integration attempt: ${resolveResult.parsingError}`)
			}

			if (!mergeConflictInfo.client) {
				return this.stompFailureResult(`Client workspace information missing for CL ${changeCl}`)
			}

			const remainingFiles = resolveResult.getConflicts()

			let remainingAllBinary = true
			const batchSize = RoboArgs.stompVerifyBatchSize
			for (let i = 0; i < remainingFiles.length && remainingAllBinary; i += batchSize) {
				const batch = remainingFiles.slice(i, i + batchSize)
				const clientFilePaths = batch.map(f => f.clientFile)
				const whereResults = await this.p4.where(mergeConflictInfo.client!, clientFilePaths)
				const depotPaths = whereResults.map(r => r.depotFile).filter(f => f) as string[]
				const fstatResults = await this.p4.fstat(mergeConflictInfo.client!, depotPaths, {quiet: true})
				
				// Check each result directly
				for (const fstatResult of fstatResults) {
					const stompable = fstatResult.headType.startsWith('binary') || isStompableNonBinary(fstatResult.depotFile)
					if (!stompable) {
						remainingAllBinary = false
						break
					}
				}
			}

			return {
				success: true,
				requestResult: remainingAllBinary ? 'LimitedInfo' : 'Invalid',
				remainingAllBinary,
				message: remainingAllBinary
					? "Valid Request (Limited Information Mode - Changelist exceeds file count limit)"
					: "Invalid Request: Not all remaining files are binary",
				svFiles: [],  // Empty - no detailed file info
				nonBinaryFilesResolved: false,  // Unknown in limited mode
				swarmURL: this.p4.swarmURL
			}
		} catch (error) {
			return this.stompFailureResult(`Encountered error processing ${changeCl} in limited mode: ${error}`)
		}
	}

	// Calculates stomped revisions for every job using batched p4 filelog calls
	private async _runStompedRevisionsJobs(
		jobs: { fileIndex: number, remainingFile: ConflictedResolveNFile, depotFile: string }[],
		svFiles: StompVerificationFile[],
		deadline: number,
		changeCl: number,
		resolveResult: ResolveResultAdditionalInfo,
	): Promise<{ timedOutCount: number, calculationIssueCount: number }> {
		if (jobs.length === 0) {
			return { timedOutCount: 0, calculationIssueCount: 0 }
		}

		const setDebugScope = (debugScope: Sentry.Scope, job: { remainingFile: ConflictedResolveNFile, depotFile: string }) => {
			debugScope.setExtra('changeCl', changeCl)
			debugScope.setExtra('targetfile', job.depotFile)
			debugScope.setExtra('fromFile', job.remainingFile.fromFile)
			debugScope.setExtra('startFromRev', job.remainingFile.startFromRev.toString())
			debugScope.setExtra('endFromRev', job.remainingFile.endFromRev.toString())
			debugScope.setExtra('remainingFileJson', JSON.stringify(job.remainingFile))
			debugScope.setExtra('resolveResult', resolveResult.conflictsText)
			debugScope.setExtra('resolveResultParsingError?', resolveResult.parsingError)
		}

		// NaN debug capture
		for (const job of jobs) {
			if (job.remainingFile.startFromRev.toString().indexOf("NaN") !== -1
				|| job.remainingFile.endFromRev.toString().indexOf("NaN") !== -1) {
				Sentry.withScope((scope) => {
					setDebugScope(scope, job)
					Sentry.captureMessage("Remaining file has NaN instead of a revision")
				})
			}
		}

		const completed = new Set<number>() // fileIndex of jobs that got their final stompedRevisions
		let cancelled = false

		const doWork = async (): Promise<void> => {
			// Step 1: batched source filelog, keyed by depot path.
			const sourceByDepot = await this._batchedFilelogByDepot(
				jobs.map(j => `${j.remainingFile.fromFile}#${j.remainingFile.startFromRev},${j.remainingFile.startFromRev}`),
				false, 'source')
			if (cancelled) return

			// Step 2: for each job, find the target-side integration revision from
			// the source filelog record. Jobs without a matching integration entry
			// stay unfilled (calc-issue).
			const targetArgs: string[] = []
			const targetJobs: typeof jobs = []
			for (const job of jobs) {
				const ztag = sourceByDepot.get(job.remainingFile.fromFile)
				if (!ztag) {
					continue
				}
				let targetEndRev: string | undefined
				for (const key in ztag) {
					if (key.startsWith('file') && ztag[key] === job.depotFile) {
						targetEndRev = ztag[`erev${key.slice(4)}`]
						break
					}
				}
				if (!targetEndRev) {
					this.nodeBotLogger.warn(`CalculateStompedRevisions: Could not find integration revision from ${job.depotFile} -> ${job.remainingFile.fromFile}`)
					continue
				}
				const targetEndRevNum = parseInt(targetEndRev.slice(1))
				if (!Number.isFinite(targetEndRevNum)) {
					this.nodeBotLogger.warn(`CalculateStompedRevisions: unparseable targetEndRev "${targetEndRev}" for ${job.depotFile} -> ${job.remainingFile.fromFile}`)
					continue
				}
				targetArgs.push(`${job.depotFile}#${targetEndRevNum + 1},#head`)
				targetJobs.push(job)
			}

			// Step 3: batched target filelog (long form for descriptions), keyed by depot path.
			const targetByDepot = await this._batchedFilelogByDepot(targetArgs, true, 'target')
			if (cancelled) return

			// Step 4: walk each target record and emit up to 100 stomped revisions.
			// Each ztag record carries rev0/change0/user0/desc0, rev1/change1/...,
			// so we iterate the rev<N> keys within the single record.
			for (const job of targetJobs) {
				const record = targetByDepot.get(job.depotFile)
				if (!record) {
					continue
				}
				const stompedRevisions: StompedRevision[] = []
				for (let i = 0; i < 100; i++) {
					// rev<i> is the loop terminator. The other three keys are paired
					// with it in well-formed p4 output; use === undefined so an
					// empty-string description (a rare but legitimate p4 state)
					// doesn't falsely truncate the walk.
					if (record[`rev${i}`] === undefined) {
						break
					}
					const changelist = record[`change${i}`]
					const author = record[`user${i}`]
					const description = record[`desc${i}`]
					if (changelist === undefined || author === undefined || description === undefined) {
						break
					}
					stompedRevisions.push({ changelist, author, description })
				}
				if (cancelled) {
					return
				}
				svFiles[job.fileIndex].stompedRevisions = stompedRevisions
				completed.add(job.fileIndex)
			}
		}

		let timeoutHandle: NodeJS.Timeout | undefined
		const timeoutPromise = new Promise<'timeout'>(resolve => {
			timeoutHandle = setTimeout(() => resolve('timeout'), Math.max(0, deadline - Date.now()))
		})
		const outcome = await Promise.race([doWork().then(() => 'done' as const), timeoutPromise])
		if (timeoutHandle) {
			clearTimeout(timeoutHandle)
		}
		if (outcome === 'timeout') {
			cancelled = true
		}

		// Final pass: every job that didn't get a stompedRevisions value gets
		// flagged — as timed-out if the deadline fired, otherwise as a calc-issue.
		let timedOutCount = 0
		let calculationIssueCount = 0
		for (const job of jobs) {
			if (completed.has(job.fileIndex)) {
				continue
			}
			const svFile = svFiles[job.fileIndex]
			if (outcome === 'timeout') {
				svFile.stompedRevisionsTimedOut = true
				svFile.stompedRevisions = null
				timedOutCount++
			}
			else {
				Sentry.withScope((scope) => {
					setDebugScope(scope, job)
					Sentry.captureMessage("Stompable file encountered stomped revision calculation issues")
				})
				svFile.stompedRevisionsCalculationIssues = true
				svFile.stompedRevisions = null
				calculationIssueCount++
			}
		}

		return { timedOutCount, calculationIssueCount }
	}

	// Run a batched p4 filelog across the given pre-built path#rev,rev args,
	// chunked at RoboArgs.stompVerifyBatchSize to keep argv under platform limits.
	// Chunks fire in parallel via Promise.allSettled so wall-clock scales with
	// chunk count, not file count, and individual chunk failures don't discard
	// successful chunks' data — jobs whose chunk failed simply won't be in the
	// returned Map and fall through to calc-issue in the caller's cleanup pass.
	private async _batchedFilelogByDepot(args: string[], longOutput: boolean, label: string): Promise<Map<string, FilelogZTagRecord>> {
		const chunks: string[][] = []
		const batchSize = RoboArgs.stompVerifyBatchSize
		for (let i = 0; i < args.length; i += batchSize) {
			chunks.push(args.slice(i, i + batchSize))
		}
		const settled = await Promise.allSettled(chunks.map(chunk => this.p4.filelogMany(null, chunk, longOutput)))
		const byDepot = new Map<string, FilelogZTagRecord>()
		let failedChunks = 0
		for (const result of settled) {
			if (result.status === 'rejected') {
				failedChunks++
				continue
			}
			for (const r of result.value as FilelogZTagRecord[]) {
				if (r?.depotFile) {
					byDepot.set(r.depotFile, r)
				}
			}
		}
		if (failedChunks > 0) {
			this.nodeBotLogger.warn(`Stomp verify: batched ${label} filelog had ${failedChunks} of ${chunks.length} chunk(s) fail; jobs in failed chunks will be marked calc-issue`)
		}
		return byDepot
	}

	// First, re-verify the stomp request
	// If verified, we should have an integrated CL that we can now stomp.
	async stompChanges(owner: string, changeCl: number, targetBranchName: string, ownerEmail?: string): Promise<OperationResult> {
		// Ensure this is a valid request
		// Parameter validation (should not be blank)
		if (!owner || !changeCl || !targetBranchName) {
			return { success: false, message: "Missing parameters for stompChanges node operation" }
		}
		if (ownerEmail) {
			const resolved = await this.p4.getUserByEmail(ownerEmail)
			if (resolved === null) {
				return { success: false, message: `No Perforce user found with email ${ownerEmail}` }
			}
			owner = resolved || owner
		}

		// Reverify, but don't revert on a successful verification!
		const verifyResult = await this.verifyStomp(changeCl, targetBranchName)
		const operationResult = GetStompVerificationResult(verifyResult)
		if (!operationResult.success) {
			return operationResult
		}

		// Build description based on mode
		let description = ''

		if (verifyResult.requestResult === 'LimitedInfo') {
			this.nodeBotLogger.warn(`Stomp in limited mode: CL ${changeCl} -> ${targetBranchName}`)
			description = `\nStomp Operation performed without detailed revision tracking due to large changelist size.\n` +
						 `Authors of stomped changes were not automatically identified. Please verify affected changes manually.`
		}
		else {
			// Normal mode: build #fyi from stomped revisions
			const fyiSet = new Set<string>([owner.toLowerCase()])
			for (const file of verifyResult.svFiles!) {
				if (file.stompedRevisions) {
					for (const rev of file.stompedRevisions) {
						fyiSet.add(rev.author.toLowerCase())
					}
				}
			}
			description = `\nStomp Operation may have overwritten commits by these authors:\n#fyi ${Array.from(fyiSet).join(', ')}`
		}

		this.nodeBotLogger.info(`Stomp Request for cl ${changeCl} by ${owner} validated, submitting change through reconsider system`)
		const alreadyRequestedBy = this.reconsider(owner, changeCl, {
			additionalFlags: ['stomp'], targetBranchName,
			description
		}, true)
		if (alreadyRequestedBy) {
			return sameUser(alreadyRequestedBy, owner)
				? { success: true, message: `Your stomp of CL ${changeCl} to ${targetBranchName} is already queued` }
				: { success: false, message: `${alreadyRequestedBy} already requested a stomp of CL ${changeCl} to ${targetBranchName}` }
		}

		if (this.tickJournal) {
			// Add number of successful stomps
			++this.tickJournal.stompQueued
		}

		return operationResult
	}

	// Approve & Submit: resolve a blocking-approval conflict by committing the change.
	// Only valid for an edge that (a) is configured with an approval gate and (b) is
	// currently blocked awaiting approval for this CL. Checks the requester against the
	// edge's approver config, then queues a reconsider carrying the 'approved' flag.
	async approveAndSubmit(owner: string, changeCl: number, targetBranchName: string, ownerEmail?: string, userTags?: string[]): Promise<OperationResult> {
		if (!owner || !changeCl || !targetBranchName) {
			return { success: false, message: "Missing parameters for approve node operation" }
		}

		const targetBranch = this._getBranch(targetBranchName)
		if (!targetBranch) {
			return { success: false, message: `Unknown target branch ${targetBranchName}` }
		}

		// Only edges with an approval gate can be approved. Without this, isApprover would
		// return true (any FTE) for a non-approval edge and the reconsider would let the
		// change through - approve is not a general-purpose commit button.
		const edgeProperties = this.branch.edgeProperties.get(targetBranch.upperName)
		if (!edgeProperties || !edgeProperties.approval) {
			return { success: false, message: `${targetBranch.name} is not configured for approval` }
		}

		// Must currently be blocked awaiting approval for this CL (mirrors createShelf/stompChanges),
		// so approve can't force-commit an arbitrary CL that isn't actually pending approval.
		const relevantEdge = this.getImmediateEdge(targetBranchName)
		if (!relevantEdge || !relevantEdge.isBlocked) {
			return { success: false, message: `${targetBranch.name} is not blocked, nothing to approve` }
		}
		const blockageInfo = relevantEdge.pauseState.blockagePauseInfo as BlockagePauseInfo
		if (!blockageInfo || blockageInfo.change !== changeCl) {
			return { success: false, message: `Requested change CL "${changeCl}" does not match blockage change CL "${blockageInfo && blockageInfo.change}"` }
		}
		const conflict = this.conflicts.getConflictByChangeCl(changeCl, targetBranchName)
		if (!conflict || conflict.kind !== 'Approval required') {
			return { success: false, message: `CL ${changeCl} to ${targetBranch.name} is not awaiting approval` }
		}
		const alreadyMerged = this.blockageAlreadyMerged(relevantEdge, changeCl, targetBranch)
		if (alreadyMerged) {
			return { success: false, message: alreadyMerged }
		}

		// Resolve the approver to a P4 username. The web op passes a P4 username directly;
		// the Slack op passes a Slack handle plus the user's email, so map the email to a P4
		// user - the approver filters (userlist/allowlist/perforcegroup) are all P4-name based.
		let approver = owner
		if (ownerEmail) {
			const resolved = await this.p4.getUserByEmail(ownerEmail)
			if (!resolved) {
				return { success: false, message: `Could not resolve approver ${owner} (${ownerEmail}) to a Perforce user`, code: 'forbidden' }
			}
			approver = resolved
		}

		// Authorization denial is the only 403 case; everything above is a bad request. Only a
		// definite 'member' may commit; 'nonmember' and 'unknown' both fail here (the UI surfaces
		// distinguish them via getApprovalInfo, but the commit action itself needs a yes).
		if (await this.isApprover(approver, edgeProperties.approval, targetBranch, userTags) !== 'member') {
			return { success: false, message: `${approver} is not authorized to approve merges to ${targetBranch.name}`, code: 'forbidden' }
		}

		// again after the awaits above: another approve may have merged the CL meanwhile
		const mergedMeanwhile = this.blockageAlreadyMerged(relevantEdge, changeCl, targetBranch)
		if (mergedMeanwhile) {
			return { success: false, message: mergedMeanwhile }
		}

		this.nodeBotLogger.info(`Approve & Submit for CL ${changeCl} to ${targetBranch.name} by ${approver}, submitting through reconsider system`)
		const alreadyRequestedBy = this.reconsider(approver, changeCl, { additionalFlags: ['approved'], targetBranchName }, true)
		if (alreadyRequestedBy) {
			return sameUser(alreadyRequestedBy, approver)
				? { success: true, message: `Your approval of CL ${changeCl} to ${targetBranch.name} is already queued` }
				: { success: false, message: `${alreadyRequestedBy} already approved CL ${changeCl} to ${targetBranch.name}` }
		}

		// Post the "approved by" message to the all blockage threads. Done server-side so
		// the web and Slack approve paths both produce the same public notice.
		if (this.slackMessages) {
			this.slackMessages.postReplyToAll(changeCl, targetBranchName, {
				text: `:white_check_mark: CL ${changeCl} approved by ${approver} and queued for submit to ${targetBranch.name}.`,
				style: SlackMessageStyles.GOOD,
				channel: this.branchGraph.config.slackChannel,
				mrkdwn: true
			}).catch(err => this.nodeBotLogger.warn(`Approve thread reply failed for CL ${changeCl}: ${err}`))
		}

		return { success: true, message: 'Queued approve request' }
	}

	// Read-only companion to approveAndSubmit for the approve page: is `who` allowed to
	// approve merges to this edge, and a human description of who may. Returns null if the
	// edge has no approval gate. Does not require a current blockage (page is informational).
	async getApprovalInfo(who: string, targetBranchName: string, ownerEmail?: string, userTags?: string[]): Promise<{ membership: Membership, description: string } | null> {
		const targetBranch = this._getBranch(targetBranchName)
		if (!targetBranch) {
			return null
		}
		const edgeProperties = this.branch.edgeProperties.get(targetBranch.upperName)
		if (!edgeProperties || !edgeProperties.approval) {
			return null
		}
		const approval = edgeProperties.approval

		// Same identity resolution as approveAndSubmit: the Slack caller passes an email to
		// map to a P4 user; the web caller passes a P4 username directly (no email).
		let approver = who
		if (ownerEmail) {
			const resolved = await this.p4.getUserByEmail(ownerEmail)
			if (resolved) {
				approver = resolved
			}
		}
		// The approver decision is the single source of truth. 'unknown' (the filter couldn't
		// decide - e.g. tags needed but not supplied on the Slack path) surfaces as indeterminate
		// so the caller can send the user to the web page instead of saying "not authorized".
		const decision = await this.isApprover(approver, approval, targetBranch, userTags)

		// No approverFilter => the edge has not opted in; nobody is authorized and there is
		// nobody to name. With a filter, describe who it authorizes for the approve page.
		let description = ''
		const approverFilter = approval.approverFilter
		if (approverFilter && /^[a-z0-9_]+$/i.test(approverFilter.name)) {
			try {
				await import(`./changelistfilters/${approverFilter.name}.js`)
				const filter = changelistFilters.get(approverFilter.name)
				if (filter) {
					description = filter.describe(approverFilter.parameters)
				}
			}
			catch { /* keep the default description */ }
		}

		return { membership: decision, description }
	}

	// submit_shelf: someone (a person, or an automated resolver naming itself in resolvedBy)
	// integrated the CL this edge is blocked on, resolved it and shelved the result. Checks the
	// request, then queues a reconsider carrying the 'submitshelf' flag and returns: the edge
	// unshelves the shelf as its merge, checks it and submits through the normal submit path
	// (changelist filters), attributed to the change's author. Like a stomp, it skips the
	// reconsider-only asset block and the backout-stomp restore pass.
	async submitShelf(who: string, changeCl: number, targetBranchName: string, shelfCl: number, whoEmail?: string, userTags?: string[], resolvedBy?: string): Promise<ShelfSubmitResult> {
		const result = await this.submitShelfRequest(who, changeCl, targetBranchName, shelfCl, whoEmail, userTags, resolvedBy)
		// a queued request is logged once it finishes
		if (!result.success) {
			const behalf = resolvedBy ? ` for ${resolvedBy}` : ''
			this.nodeBotLogger.info(sanitizeError(`submit_shelf by ${who}${behalf}: CL ${changeCl} to ${targetBranchName}, shelf ${shelfCl}, refused: ${result.message}`))
		}
		return result
	}

	private async submitShelfRequest(who: string, changeCl: number, targetBranchName: string, shelfCl: number, whoEmail?: string, userTags?: string[], resolvedBy?: string): Promise<ShelfSubmitResult> {
		if (!who || !changeCl || !targetBranchName || !shelfCl) {
			return { success: false, message: 'Missing parameters for submit_shelf node operation' }
		}
		// goes into the CL description, so keep it to a plain name
		if (resolvedBy !== undefined && !/^(?=.*\w)[\w .()-]{1,64}$/.test(resolvedBy)) {
			return { success: false, message: 'resolvedBy must be 1-64 letters, digits, spaces or . _ - ( )' }
		}

		const targetBranch = this._getBranch(targetBranchName)
		if (!targetBranch) {
			return { success: false, message: `Unknown target branch ${targetBranchName}` }
		}

		const unavailable = this.shelfSubmitUnavailable(targetBranch)
		if (unavailable) {
			return { success: false, message: unavailable }
		}

		const edge = this.getImmediateEdge(targetBranchName)
		if (!edge) {
			return { success: false, message: `${this.fullName} has no edge to ${targetBranch.name}` }
		}
		const blockageInfo = edge.isBlocked ? edge.pauseState.blockagePauseInfo as BlockagePauseInfo : undefined
		const conflict = blockageInfo ? this.conflicts.getConflictByChangeCl(changeCl, targetBranchName) : undefined
		const blockageError = checkShelfSubmitBlockage({ cl: changeCl, target: targetBranch.name, blocked: edge.isBlocked,
			blockageCl: blockageInfo && blockageInfo.change, conflictKind: conflict ? conflict.kind : undefined })
		if (blockageError) {
			return { success: false, message: blockageError }
		}
		const alreadyMerged = this.blockageAlreadyMerged(edge, changeCl, targetBranch)
		if (alreadyMerged) {
			return { success: false, message: alreadyMerged }
		}

		// Authorization denial is the only 403 case
		if (!this.maySubmitShelf(userTags)) {
			return { success: false, message: `${who} may not act on blockages to ${targetBranch.name}`, code: 'forbidden' }
		}

		// A caller who will own the merge is mapped from an email to their Perforce user (an Okta user
		// name can itself be an email). A request naming its resolver doesn't make the caller the owner,
		// so the caller needn't have one.
		let resolver = who
		const email = resolvedBy === undefined && (whoEmail || (who.includes('@') ? who : undefined))
		if (email) {
			const resolved = await this.p4.getUserByEmail(email)
			if (!resolved) {
				return { success: false, message: `Could not resolve ${who} (${email}) to a Perforce user`, code: 'forbidden' }
			}
			resolver = resolved
		}

		let shelf: DescribeResult | null = null
		try {
			shelf = await this.p4.describe(shelfCl, { summaryOnly: true, includeShelved: true })
		}
		catch (err) {
			if (!/unknown|no such changelist/i.test(String(err))) {
				// not the p4 error: the CL could be anyone's
				this.nodeBotLogger.warn(sanitizeError(`submit_shelf could not describe shelf CL ${shelfCl}: ${err}`))
				return { success: false, message: `Could not read shelf CL ${shelfCl}` }
			}
		}
		const shelfError = checkShelfDescription(shelf, shelfCl, targetBranch.rootPath)
		if (shelfError) {
			return { success: false, message: shelfError }
		}
		// the merge's text, read now: a later edit to the shelf's description isn't seen by this request
		const shelfText = shelfAsMergeDescription(shelf!.description)

		// again after the awaits above: another request may have merged the CL meanwhile
		const mergedMeanwhile = this.blockageAlreadyMerged(edge, changeCl, targetBranch)
		if (mergedMeanwhile) {
			return { success: false, message: mergedMeanwhile }
		}

		const queued = this.queueRequest(resolver, changeCl, { additionalFlags: ['submitshelf'], targetBranchName, shelfCl, resolvedBy,
			...(shelfText ? { resolverDescription: shelfText } : {}) }, true)
		if (typeof queued === 'string') {
			return sameUser(queued, resolver)
				? { success: true, message: `Your submit of shelf ${shelfCl} for CL ${changeCl} to ${targetBranch.name} is already queued` }
				: { success: false, message: `${queued} already requested a submit of shelf ${shelfCl} for CL ${changeCl} to ${targetBranch.name}` }
		}
		const running = this.onRequestQueued(queued)
		if (!running) {
			this.removeQueuedRequest(queued)
			this.persistQueuedChanges()
			return { success: false, message: `${this.graphBotName} is not running, try again later` }
		}

		// Like a reconsider, the caller doesn't wait for the merge: the outcome goes on the conflict
		// for status and polling callers, and the requester is told by DM if it fails
		// a named automated resolver gets the credit, but who actually asked is always recorded
		const request = { shelfCl, by: resolvedBy || resolver, ...(resolvedBy ? { requestedBy: resolver } : {}) }
		this.conflicts.setShelfSubmitStatus(changeCl, targetBranch, { ...request, state: 'queued' })
		running.then(outcome => this.finishShelfSubmit(outcome, changeCl, targetBranch, request))
		return { success: true, message: `Shelf ${shelfCl} is queued to submit CL ${changeCl} to ${targetBranch.name}` }
	}

	// Why the edge to targetBranch never takes a submitted shelf, or null
	private shelfSubmitUnavailable(targetBranch: Branch): string | null {
		const edgeProperties = this.branch.edgeProperties.get(targetBranch.upperName)
		return shelfSubmitUnavailable({ target: targetBranch.name, disallowed: !!(edgeProperties && edgeProperties.disallowShelfSubmit),
			approval: !!(edgeProperties && edgeProperties.approval), crossServer: targetBranch.config.streamServer !== this.branch.config.streamServer })
	}

	// Anyone whose write tags let them see this node may submit a shelf, as they may acknowledge or skip
	private maySubmitShelf(userTags?: string[]) {
		return !!userTags && Status.includeBranch(this.branch.visibility, new Set(userTags), this.nodeBotLogger)
	}

	// For get_branch: whether this caller may submit a shelf for a blockage to targetBranchName
	canSubmitShelf(targetBranchName: string, userTags?: string[]): boolean {
		const targetBranch = this._getBranch(targetBranchName)
		return !!targetBranch && !this.shelfSubmitUnavailable(targetBranch) && this.maySubmitShelf(userTags)
	}

	// requester: told by DM (or email) if it failed, even when an automated resolver is named,
	// since the identity behind the request may still be able to receive it
	private async finishShelfSubmit(outcome: QueuedChangeOutcome, changeCl: number, targetBranch: Branch,
		request: { shelfCl: number, by: string, requestedBy?: string }) {
		const shelfCl = request.shelfCl
		const credit = request.requestedBy ? `${request.by} (requested by ${request.requestedBy})` : request.by
		try {
			const result = this.shelfSubmitOutcome(outcome, changeCl, targetBranch, shelfCl, credit)
			this.conflicts.setShelfSubmitStatus(changeCl, targetBranch, result.success
				? { ...request, state: 'submitted', submittedCl: result.submittedCl }
				: { ...request, state: 'refused', message: result.message })
			this.nodeBotLogger.info(sanitizeError(`submit_shelf by ${credit}: CL ${changeCl} to ${targetBranch.name}, shelf ${shelfCl}, ` +
				(result.success ? `submitted as CL ${result.submittedCl}` : `refused: ${result.message}`)))
			if (!result.success && !outcome.notified) {
				await this.sendErrorNotificationToUser(request.requestedBy || request.by, changeCl, `Shelf ${shelfCl} was not submitted for CL ${changeCl}`,
					`Shelf ${shelfCl} was not submitted to resolve CL ${changeCl} in ${targetBranch.name}:\n${result.message}`)
			}
		}
		catch (err) {
			this.nodeBotLogger.printException(err, `Failed to finish shelf submit of ${shelfCl} for CL ${changeCl}`)
		}
	}

	private shelfSubmitOutcome(outcome: QueuedChangeOutcome, changeCl: number, targetBranch: Branch, shelfCl: number, resolvedBy: string): ShelfSubmitResult {
		const edgeResult = outcome.mergeResult && outcome.mergeResult.edges.get(targetBranch.upperName)
		if (!edgeResult) {
			const errors = outcome.error ? [outcome.error] : (outcome.mergeResult ? outcome.mergeResult.errors : [])
			return { success: false, message: errors.length > 0 ? errors.join('\n') : `RoboMerge did not merge CL ${changeCl} to ${targetBranch.name}` }
		}
		switch (edgeResult.result) {
			case 'ok':
				break
			case 'error':
				return { success: false, message: edgeResult.message }
			case 'shelved':
				return { success: false, message: `The merge to ${targetBranch.name} needs approval; RoboMerge shelved it as CL ${edgeResult.cl}` }
			case 'nothing to do':
				return { success: false, message: edgeResult.message || `CL ${changeCl} has nothing to merge to ${targetBranch.name}` }
			default:
				return { success: false, message: `RoboMerge did not merge CL ${changeCl} to ${targetBranch.name} (${edgeResult.result}), try again` }
		}

		const message = `CL ${changeCl} resolved by ${resolvedBy} (shelf ${shelfCl}), submitted as CL ${edgeResult.cl}`
		if (this.slackMessages) {
			this.slackMessages.postReplyToAll(changeCl, targetBranch, {
				text: `:white_check_mark: ${message}`,
				style: SlackMessageStyles.GOOD,
				channel: this.branchGraph.config.slackChannel,
				mrkdwn: true
			}).catch(err => this.nodeBotLogger.warn(sanitizeError(`Shelf submit thread reply failed for CL ${changeCl}: ${err}`)))
		}
		return { success: true, message, submittedCl: edgeResult.cl }
	}

	// Tri-state authorization for an approver. 'member' = authorized; 'nonmember' = definitely
	// not; 'unknown' = couldn't decide (e.g. a tag filter with no tags supplied - the Slack path
	// has no session). With no approverFilter the edge has not opted in to Approve & Submit, so
	// nobody is authorized. Calls the filter's edge-independent isMember directly. userTags is
	// the caller's RoboMerge tags threaded from the web request (undefined = none supplied, which
	// is distinct from an empty set). Fails closed (nonmember) on any error.
	private isApprover(who: string, approval: ApprovalOptions, targetBranch: Branch, userTags?: string[]): Promise<Membership> {
		return filterMembership(who, approval.approverFilter, () => this.filterContext(who, targetBranch, userTags), this.nodeBotLogger, 'Approver')
	}

	private filterContext(who: string, targetBranch: Branch, userTags?: string[]): FilterContext {
		const p4 = PerforceContext.getServerContext(this.nodeBotLogger, targetBranch.config.streamServer)
		// Preserve "not supplied" (undefined) vs "supplied but empty" ([]) so a tag filter can
		// tell "can't check" (Slack) apart from "web user with no matching tag".
		let tags: Set<string> | undefined
		if (userTags !== undefined) {
			tags = new Set(userTags)
			Session.cacheUserTags(who, tags)
		}
		else {
			// Slack call (no tags supplied): fall back to tags cached from a prior web visit.
			// A miss stays undefined -> the filter reports 'unknown' -> web fallback.
			tags = Session.getCachedTags(who)
		}
		return { p4, logger: this.nodeBotLogger, userTags: tags }
	}

	async verifyUnlock(changeCl: number, targetBranchName: string) : Promise<UnlockVerification> {
		this._log_action(`Verifying unlock request of CL ${changeCl} to ${targetBranchName}`, "verbose")
		if (!changeCl || !targetBranchName) {
			return { success: false, message: "Missing parameters for unlock operation" }
		}

		const targetBranch = this._getBranch(targetBranchName)

		if (!targetBranch) {
			return { success: false, message: `Unable to retrieve branch infomation for "${targetBranchName}". Unable to unlock, please contact Robomerge support."` }
		}

		const edge = this.getImmediateEdge(targetBranch)

		if (!edge) {
			return { success: false, message: `This bot has no edge for specified branch "${targetBranch.name}" on ${this.fullName}`}
		}

		// Ensure we're paused on a non-manual pause blockage
		if (!edge.isBlocked) {
			return { success: false, message: "Branch needs to have conflict to unlock files." }
		}

		// Get the pause info of the edge
		const blockageInfo = edge.pauseState.blockagePauseInfo!

		// We've ensured we're on a blockage now. Make sure the CL is still valid.
		if (blockageInfo.change !== changeCl) {
			return { success: false, message: `Requested change CL "${changeCl}" does not match blockage change CL "${blockageInfo.change}"` }
		}

		let conflict = this.conflicts.getConflictByChangeCl(changeCl, targetBranch)

		if (!conflict) {
			return { success: false, message: `Unable to retrieve conflict for CL ${changeCl} merging to ${targetBranch.name}. Unable to unlock, please contact Robomerge support.` }
		}
		if (conflict.kind !== 'Exclusive check-out') {
			return { success: false, message: `Unlock only usable when edge is blocked by exclusive check-out ${targetBranch.name}. ` + 
				`If you think this is an error, contact Robomerge support.` }
		}

		// Verify that we have the client/user information for all locked files
		let lockedFiles: ExclusiveFileDetails[] = blockageInfo.additionalInfo.exclusiveFiles
		if (lockedFiles.length > RoboArgs.exclusiveLockOpenedsToRun) {
			lockedFiles = [...lockedFiles.slice(0,RoboArgs.exclusiveLockOpenedsToRun), ...(await this.p4.getOpenedDetails(lockedFiles.slice(RoboArgs.exclusiveLockOpenedsToRun)))]
		}

		const unknownClients = lockedFiles.filter((file) => file.client.length == 0)
		if (unknownClients.length > 0) {
			this.logger.warn(`Unable to determine owning client for locked files:\n${unknownClients.map((file) => file.client).join("\n")}`)
			return { success: false, message: "Unable to determine owning client for locked files" }
		}

		return { success: true, validRequest: true, message: "Unlock verified", lockedFiles}
	}

	// First, re-verify the unlock request
	// If verified, we should have a list of files to unlock
	async unlockChanges(owner: string, changeCl: number, targetBranchName: string): Promise<OperationResult> {
		// Ensure this is a valid request
		// Parameter validation (should not be blank)
		if (!owner || !changeCl || !targetBranchName) {
			return { success: false, message: "Missing parameters for unlockChanges node operation" }
		}

		const verifyResult = await this.verifyUnlock(changeCl, targetBranchName)

		if (!verifyResult.success) {
			return { success: false, message: `unlockChanges Request Failed Due to Bad Verification: ${verifyResult.message}` }
		}

		if (!verifyResult.validRequest) {
			return { success: false, message: `unlockChanges Request Cannot Be Completed: ${verifyResult.message}` }
		}

		this.nodeBotLogger.info(`Unlock Request for cl ${changeCl} by ${owner} validated, unlocking files`)

		let filesByClient = new Map<string,string[]>()
		let filesByUser = new Map<string,string[]>()
		for (const lockedFile of verifyResult.lockedFiles!) {
			filesByClient.set(lockedFile.client, [...(filesByClient.get(lockedFile.client) || []), lockedFile.depotPath])
			filesByUser.set(lockedFile.user, [...(filesByUser.get(lockedFile.user) || []), lockedFile.depotPath])
		}

		let results = await Promise.all(Array.from(filesByClient.entries()).map(async ([client,files]) => 
			{ 
				try { 
					await this.p4.revertFiles(files,client)
				} catch (reason) {
					return { success: false, message: reason }
				}
				return { success: true }
			}))
		results = results.filter(result => !result.success)
		
		if (results.length > 0) {
			return { success: false, message: results.map(result => result.message).join('\n') }
		}

		if (this.slackMessages) {
			
			filesByUser.forEach(async (files, author) => {

				let userToNotify = `@${author}`
				const emailAddress = await this.findEmail(author)
				if (emailAddress)
				{
					const user = await this.slackMessages!.getSlackUser(emailAddress)
					if (user) {
						userToNotify = `<@${user}>`
					}
				}
				const unlockMessage: SlackMessage = {
					text: `${userToNotify} - ${owner} has unlocked the following files:\n${files.join('\n')}`,
					style: SlackMessageStyles.DANGER,
					channel: this.branchGraph.config.slackChannel,
					mrkdwn: true
				}

				this.slackMessages!.postReplyToAll(changeCl, targetBranchName, unlockMessage)
			})
		}

		if (this.tickJournal) {
			// Add number of successful unlocks
			++this.tickJournal.unlockQueued
		}

		const targetBranch = this._getBranch(targetBranchName)

		if (!targetBranch) {
			return { success: false, message: `Unable to retrieve branch infomation for "${targetBranchName}". Unable to unlock, please contact Robomerge support."` }
		}

		const edge = this.getImmediateEdge(targetBranch)

		if (!edge) {
			return { success: false, message: `This bot has no edge for specified branch "${targetBranch.name}" on ${this.fullName}`}
		}

		edge.unblock("files unlocked")

		return { success: true, message: 'Queued unlock request' }
	}

	createEdgeBlockageInfo(edgeBranch: Branch, failure: Failure, pending: PendingChange): BlockagePauseInfo {
		// Check source node if it is currently tracking this conflict
		let existingConflict = this.getConflictByBranchAndSourceCl(edgeBranch, pending.change.source_cl)
		let pauseInfo = NodeBot._makeBlockageInfo(
			failure.kind,
			failure.description,
			<PendingChange> pending,
			existingConflict ? existingConflict.time : new Date,
			edgeBranch,
			failure.additionalInfo
		)

		// Check to see if this conflict has been acknowledged
		if (existingConflict && existingConflict.acknowledger) {
			pauseInfo.acknowledger = existingConflict.acknowledger
			pauseInfo.acknowledgedAt = existingConflict.acknowledgedAt
		}

		return pauseInfo
	}

	private static _makeBlockageInfo(errstr: string, errlong: string, arg: ChangeInfo | PendingChange, startedAt: Date, targetBranch?: Branch, additionalInfo?: any): BlockagePauseInfo {
		const MAX_LEN = 700
		if (errlong.length > MAX_LEN) {
			errlong = errlong.substring(0,MAX_LEN) + "..."
		}

		const maybePendingChange = arg as PendingChange
		const info = maybePendingChange.change || (arg as ChangeInfo)
		const owner = (maybePendingChange.action ? getIntegrationOwner(maybePendingChange) : info.owner) || info.author

		const pauseInfo: BlockagePauseInfo = {
			startedAt, owner, type: 'branch-stop',
			change: info.cl,
			sourceCl: info.source_cl,
			source: info.source,
			message: `${errstr}:\n${errlong}`,
			additionalInfo
		}

		if (maybePendingChange.change) {
			pauseInfo.targetBranchName = maybePendingChange.action.branch.name

			if (maybePendingChange.action.branch.stream) {
				pauseInfo.targetStream = maybePendingChange.action.branch.stream
			}
		}
		else if (targetBranch) {
			pauseInfo.targetBranchName = targetBranch.name

			if (targetBranch.stream) {
				pauseInfo.targetStream = targetBranch.stream
			}
		}

		if (info.author) {
			pauseInfo.author = info.author;
		}

		pauseInfo.ops = computeBlockageOps({ kind: errstr as FailureKind, hasAction: !!pauseInfo.targetBranchName })

		return pauseInfo;
	}

	// Edges pass their target, so only that edge's conflict is (un)acknowledged
	acknowledgeConflict(acknowledger: string, changeCl: number, pauseState: PauseState, blockageInfo: BlockagePauseInfo, targetBranch?: Branch) : OperationResult {
		const where = targetBranch ? `${this.fullName} -> ${targetBranch.name}` : this.fullName
		if (this.conflicts.acknowledgeConflict(acknowledger, changeCl, targetBranch)) {
			const message = `${acknowledger} acknowledges blockage specified by CL ${changeCl} on ${where}`
			this.nodeBotLogger.info(message)

			// If our current pause state corresponds to this conflict, update the pause info for the website
			if (blockageInfo.change === changeCl) {
				pauseState.acknowledge(acknowledger)
			}

			return { success: true, message }
		} 
		else {
			const message = `Cannot acknowledge for ${acknowledger} -- No conflict found on ${where} with CL ${changeCl}.`
			this.nodeBotLogger.error(message)
			return { success: false, message }
		}
	}
	unacknowledgeConflict(changeCl: number, pauseState: PauseState, blockageInfo: BlockagePauseInfo, targetBranch?: Branch) : OperationResult {
		const where = targetBranch ? `${this.fullName} -> ${targetBranch.name}` : this.fullName
		if (this.conflicts.unacknowledgeConflict(changeCl, targetBranch)) {
			const message = `The blockage specified by CL ${changeCl} in ${where} has been unacknowledged.`
			this.nodeBotLogger.info(message)

			// If our current pause state corresponds to this conflict, update the pause info for the website
			if (blockageInfo.change === changeCl) {
				pauseState.unacknowledge()
			}

			return { success: true, message }
		} 
		else {
			const message = `Cannot unacknowledge -- No conflict found on ${where} with CL ${changeCl}.`
			this.nodeBotLogger.error(message)
			return { success: false, message }
		}
	}

	/* Used by robo.ts */
	pauseAllEdges(reason: string, user: string): number {
		for (const [, edge] of this.edges) {
			edge.pause(reason, user)
		}
		return this.edges.size
	}

	async applyStatus(status: BranchStatus) {
		status.display_name = this.displayName
		status.last_cl = this.lastCl
		status.serverID = this.p4.serverID
		status.swarmURL = this.p4.swarmURL

		status.is_active = this.isActive
		status.is_available = this.isAvailable
		status.is_blocked = this.isBlocked
		status.is_paused = this.isManuallyPaused
		
		status.queue = this.queuedChanges
		if (this.headCL !== -1) {
			status.headCL = this.headCL
		}

		if (status.is_active)
		{
			status.status_msg = this.lastAction
			status.status_since = this.actionStart.toISOString()
		}

		if (!status.is_available) {
			this.pauseState.applyStatus(status)
		}

		if (this.lastBlockage > 0) {
			status.lastBlockage = this.lastBlockage
		}

		if (this.deferredCl !== null) {
			status.deferred_cl = this.deferredCl
			// Brief deferrals (one tick of phase drift) are normal; only surface on
			// the dashboard once the bot has been stuck for 3 tick intervals.
			if (this.deferredSince !== null) {
				const ageMs = Date.now() - this.deferredSince.getTime()
				const thresholdMs = 2 * this.branchGraph.config.checkIntervalSecs * 1000
				if (ageMs > thresholdMs) {
					status.deferred_visible = true
				}
			}
		}

		status.conflicts = [] as any[]
		await this.conflicts.applyStatus(status.conflicts, this.slackMessages, targetBranchName => {
			const targetBranch = this._getBranch(targetBranchName)
			return !!targetBranch && !this.shelfSubmitUnavailable(targetBranch)
		})

		status.tick_count = this.tickCount

		const edgeObj: { [key: string]: any } = {}
		for (const [branchName, edgeBot] of this.edges) {
			const edgeStatus = edgeBot.createStatus()
			if (this.headCL !== -1) {
				edgeStatus.headCL = this.headCL
			}
			edgeObj[branchName] = edgeStatus
		}
		status.edges = edgeObj
	}

	getNumConflicts() {
		return this.conflicts.getUnresolvedConflicts().length
	}

	private collectAvailableEdges(): Map<string, EdgeBot> {
		const availableEdges = new Map<string, EdgeBot>()
		for (const edgeBot of this.edges.values()) {
			if (edgeBot.isAvailable) {
				availableEdges.set(edgeBot.targetBranch.upperName, edgeBot)
			}
		}
		return availableEdges
	}

	// Reparse each outstanding no-target syntax-error conflict against current P4 state.
	private async reparseOutstandingSyntaxErrors(availableEdges: Map<string, EdgeBot>): Promise<number> {
		const syntaxConflicts = this.conflicts.getUnresolvedConflicts()
			.filter(c => c.kind === 'Syntax error' && !c.targetBranchName)
		if (syntaxConflicts.length === 0) {
			return 0
		}
		let count = 0
		for (const conflict of syntaxConflicts) {
			const change = await this._getChange(conflict.cl)
			if (typeof change === 'string') {
				// p4 describe failed (e.g. CL obliterated, transient p4 outage). The original
				// block from handleSyntaxError is still armed (no auto-expiry), so just skip —
				// re-blocking with a new message would churn the Slack thread on every retry.
				this.nodeBotLogger.warn(`Couldn't fetch CL ${conflict.cl} for syntax-error reparse: ${change}`)
				continue
			}
			await this._createChangeInfo(change, availableEdges)
			count++
		}
		return count
	}

	async reparseOutstandingSyntaxErrorsForRetry(): Promise<number> {
		return this.reparseOutstandingSyntaxErrors(this.collectAvailableEdges())
	}

	getConflictByBranchAndSourceCl(branch: Branch, sourceCl: number) {
		return this.conflicts.find(branch, sourceCl)
	}

	getBotUrl() {
		return `${this.externalRobomergeUrl}#${this.graphBotName}`
	}

	disallowSkipForBlockage(blockage: Blockage): boolean {
		if (blockage.action && this.hasEdge(blockage.action.branch)) {
			const targetEdge = this.getImmediateEdge(blockage.action.branch)

			if (targetEdge) {
				return targetEdge.disallowSkip
			}
		}

		// Throw Error? We shouldn't get here from getBlockageUrls...
		return false
	}

	getBlockageUrls(blockage: Blockage, hasSocketMode = false, skipReason?: string) {
		const externalUrl = this.externalRobomergeUrl
		const botname = this.graphBotName
		const branchname = this.branch.name
		const cl = String(blockage.change.cl)
		const disallowSkip = this.disallowSkipForBlockage(blockage)

		// Call static method so we can centralize the logic (see Notifications.sendTestMessage())
		return NodeBot.getBlockageUrls(blockage, externalUrl, botname, branchname, cl, disallowSkip, hasSocketMode, skipReason)
	}

	static getBlockageUrls(blockage: Blockage, externalUrl: string, botname: string, branchname: string, cl: string, disallowSkip: boolean, hasSocketMode = false, skipReason?: string) {
		const actionBranchName = blockage.action ? blockage.action.branch.name : undefined
		const ops = computeBlockageOps({ kind: blockage.failure.kind, hasAction: !!blockage.action, disallowSkip })
		let urls : BlockageNodeOpUrls = {
			acknowledgeUrl: OperationUrlHelper.createAcknowledgeUrl(
				externalUrl,
				botname,
				branchname,
				cl,
				actionBranchName
			),
			params: hasSocketMode ? {
				bot: botname,
				branch: branchname,
				cl: parseInt(cl, 10),
				host: externalUrl,
				edge: actionBranchName,
				target: actionBranchName,
				targetStream: blockage.action ? blockage.action.branch.stream : undefined
			} : undefined
		}

		if (blockage.action) {
			if (ops.shelf) {
				urls.createShelfUrl = OperationUrlHelper.createCreateShelfUrl(
					externalUrl,
					botname,
					branchname,
					cl,
					blockage.action.branch.name,
					blockage.action.branch.stream
				)
			}

			if (ops.stomp) {
				urls.stompUrl = OperationUrlHelper.createStompUrl(
					externalUrl,
					botname,
					branchname,
					cl,
					blockage.action.branch.name
				)
			}

			if (ops.unlock) {
				urls.unlockUrl = OperationUrlHelper.createUnlockUrl(
					externalUrl,
					botname,
					branchname,
					cl,
					blockage.action.branch.name
				)
			}

			if (ops.skip) {
				urls.skipUrl = OperationUrlHelper.createSkipUrl(
					externalUrl,
					botname,
					branchname,
					cl,
					blockage.action.branch.name,
					skipReason
				)
			}

			if (blockage.approval && blockage.approval.settings.approverFilter) {
				urls.approveUrl = OperationUrlHelper.createApproveUrl(
					externalUrl,
					botname,
					branchname,
					cl,
					blockage.action.branch.name
				)
			}
		}

		return urls
	}

	private onGlobalChange(info: ChangeInfo) {
		if (info.branch === this.branch) {
			return; // ignore our own changes
		}

		this.conflicts.onGlobalChange(info)

		// check for auto-unpause after a resolve
		if (this.isBlocked) {
			const blockageInfo = this.pauseState.blockagePauseInfo!;

			const branchName = blockageInfo.targetBranchName

			// see if this change matches our stop CL
			if (branchName && branchName.toUpperCase() === info.branch.upperName && blockageInfo.sourceCl === info.source_cl)
			{
				// Unblock
				this.unblock(`finding CL ${info.source_cl} merged to ${info.branch.name} in CL ${info.cl}`);
			}
		}
	}

	onAlreadyIntegrated(event: AlreadyIntegrated) {
		this.conflicts.onAlreadyIntegrated(event)

		if (event.change.userRequest && event.change.owner) {
			const clName = `Change ${event.change.cl}`
			const swarmLink = this.p4.swarmURL
				? `<${this.p4.swarmURL}/changes/${event.change.cl}|${clName}>`
				: clName
			const explanation = event.reason === 'no_files'
				? `contains no files in ${event.change.branch.name} that map to ${event.action.branch.name}. Verify the changelist is from the correct stream.`
				: `was not necessary in ${event.action.branch.name}`

			this.notifyUser({
				who: event.change.owner,
				cl: event.change.cl,
				subject: `${clName} ${event.reason === 'no_files' ? 'has no files for' : 'was not needed in'} ${event.action.branch.name}`,
				slackText: `${swarmLink} ${explanation}`,
				slackStyle: SlackMessageStyles.WARNING,
				emailIntro: `${clName} ${explanation}`,
				emailBody: `Reconsider requested on ${this.fullName}.` +
					(this.p4.swarmURL ? `\n${this.p4.swarmURL}/changes/${event.change.cl}` : '')
			}).catch(err => this.nodeBotLogger.printException(err, `Error notifying ${event.change.owner} that CL ${event.change.cl} was already integrated`))
		}
	}

	onEndIntegratingToGate(event: EndIntegratingToGateEvent) {
		if (event.context.from === this.branch) {
			this.nodeBotLogger.info(`Gate closed info:
	to: ${event.context.to.upperName}
	edgeLastCl: ${event.context.edgeLastCl}
	targetCl: ${event.targetCl}
`)
		}
	}

	findEmail = (user: string) => {
		return this.p4.getEmail(user);
	}

	// Called by BotNotifications for a new blockage on this node when no Slack DM to the owner was
	// confirmed. Emails the owner if the branch is configured to.
	async emailBlockageCulprit(blockage: Blockage) {
		// Get branch referenced by blockage object
		const conflictBranch : Branch = blockage.change.branch

		if (this.branch.name !== conflictBranch.name) {
			return
		}
		if (!conflictBranch.emailOnBlockage) {
			this.nodeBotLogger.verbose(sanitizeError(`Skipping sending email for ${blockage.failure.kind} blockage in "${this.fullName}": CL "${blockage.change.cl}" due to branch configuration.`))
			return
		}

		this.nodeBotLogger.info(sanitizeError(`No Slack DM confirmed, sending email for ${blockage.failure.kind} blockage in "${this.fullName}": CL "${blockage.change.cl}" to ${blockage.owner}.`))

		await this._sendBlockageEmail(blockage)
	}

	async notifyShelfRequester(pendingChange: PendingChange) {
		// Get branch referenced by blockage object
		const shelfBranch : Branch = pendingChange.change.branch

		// Only notify for our branch, if the branch is configured to receive notifications
		if (this.branch.name !== shelfBranch.name) {
			return
		}

		const owner = pendingChange.change.owner || pendingChange.change.author
		// Should never happen
		if (!owner) {
			this.nodeBotLogger.warn(`Unable to send shelf creation notification for source CL ${pendingChange.change.source_cl} in branch ${shelfBranch.name} because there was no owner.`)
			return
		}

		this.nodeBotLogger.info(`Sending shelf creation (shelf CL ${pendingChange.newCl}) notification to ${pendingChange.change.owner} for source CL ${pendingChange.change.source_cl}`)

		let showStillBlockedMessage = pendingChange.change.forceCreateAShelf && pendingChange.action.mergeMode !== 'manual'
			&& !pendingChange.change.skipAfterShelf

		const created = `Robomerge has created shelf CL ${pendingChange.newCl} in workspace ${pendingChange.change.targetWorkspaceForShelf} ` +
			`for merging source CL ${pendingChange.change.source_cl} (${this.fullName}).`
		const stillBlocked = 'Creating a shelf does not skip or unblock robomerge. It is still time sensitive that you resolve the conflict and submit, or skip the conflict.'

		await this.notifyUser({
			who: owner,
			cl: pendingChange.newCl,
			subject: `Robomerge created Shelf CL ${pendingChange.newCl} in ${pendingChange.change.targetWorkspaceForShelf}`,
			// a backtick run in the description would end the code block early and let it inject Slack markup
			slackText: `${created}\n\`\`\`\n${slackEscape(pendingChange.change.description).replace(/`{3,}/g, "'''")}\n\`\`\`` +
				(showStillBlockedMessage ? `\n\n*${stillBlocked}*` : ''),
			emailIntro: created + (showStillBlockedMessage ? `\n\n${stillBlocked}` : ''),
			emailBody: `${pendingChange.change.source_cl}:\n${pendingChange.change.description}`
		})
	}

	// Called by the edge bot when a 'Shelve & Skip' request could not create its shelf. The skip
	// is deliberately NOT performed (the edge stays blocked) so the user can retry.
	async notifyShelveAndSkipFailed(pendingChange: PendingChange) {
		const shelfBranch: Branch = pendingChange.change.branch
		if (this.branch.name !== shelfBranch.name) {
			return
		}

		const owner = pendingChange.change.owner || pendingChange.change.author
		if (!owner) {
			this.nodeBotLogger.warn(`Unable to send 'Shelve & Skip' failure notification for source CL ${pendingChange.change.source_cl} in branch ${shelfBranch.name} because there was no owner.`)
			return
		}

		const targetName = pendingChange.action.branch.name
		this.nodeBotLogger.info(`Sending 'Shelve & Skip' failure notification to ${owner} for source CL ${pendingChange.change.source_cl} -> ${targetName}`)

		const text = (bold: (s: string) => string) =>
			`Robomerge could not create a shelf for source CL ${pendingChange.change.source_cl} merging to ${bold(targetName)} (${this.fullName}), ` +
			`so the merge was ${bold('not')} skipped and the edge to ${targetName} remains blocked.\n` +
			`Please retry, resolve the conflict manually, or contact Robomerge support.`

		await this.sendErrorNotificationToUser(
			owner,
			pendingChange.change.source_cl,
			`Robomerge could not Shelve & Skip CL ${pendingChange.change.source_cl} to ${targetName}`,
			text(s => `*${s}*`),
			text(s => s)
		)
	}

	// emailText only needs passing when messageText has Slack markup
	private async sendErrorNotificationToUser(who: string, cl: number, emailSubject: string, messageText: string, emailText = messageText) {
		await this.notifyUser({
			who,
			cl,
			subject: emailSubject,
			slackText: messageText,
			slackStyle: SlackMessageStyles.DANGER,
			emailIntro: ERROR_EMAIL_INTRO,
			emailBody: emailText
		})
	}

	// Tell a user something. BotNotifications picks Slack DM or email; this never throws.
	// It returns after the email lookup and hand-off; delivery (up to the 2 minute DM timeout) is not awaited.
	async notifyUser(notification: Omit<UserNotificationEvent, 'sourceBranch' | 'whoEmail'>) {
		let whoEmail: string | null = null
		try {
			whoEmail = (await this.findEmail(notification.who)) || null
		}
		catch (err) {
			this.nodeBotLogger.printException(err, `Failed to look up email for ${notification.who}`)
		}
		this.eventTriggers.reportUserNotification({ ...notification, sourceBranch: this.branch, whoEmail })
	}

	// Email half of notifyUser, called by BotNotifications when no Slack DM was confirmed
	async emailUserNotification(notification: UserNotificationEvent) {
		const recipients = new Recipients(notification.who)
		const body = notification.details ? `${notification.emailBody}\n\n${notification.details}` : notification.emailBody
		await this._sendGenericEmail(recipients, notification.subject, notification.emailIntro, body)
	}

	private async getChangeAuthor(change: Change) {
		const descriptionParser = this.branch.changelistParser && descriptionParsers.get(this.branch.changelistParser)
		if (descriptionParser) {
			const actualAuthor = await descriptionParser.getAuthor(change, this.nodeBotLogger)
			if (actualAuthor) {
				return actualAuthor
			}
		}

		// If the user of the CL is robomerge, lookup the actual author from the tag
		if (change.user === "robomerge") {
			for (const line of change.desc.split('\n')) {
				const authorMatch = line.match("#ROBOMERGE-AUTHOR: (.*)")
				if (authorMatch) {
					return authorMatch[1]
				}
			}
			this.nodeBotLogger.warn(`Processing change ${change.change} by user robomerge. Now: ${Math.floor(Date.now() / 1000)} Change time: ${change.time}`)
		}

		return change.user
	}

	private async _processListOfChanges(availableEdges: Map<string, EdgeBot>, minCL: number, changes: Change[]) {

		const startTime = Date.now()

		for (let changeIndex = 0; changeIndex < changes.length; ++changeIndex) {
			const change = changes[changeIndex]
			
			if (change.change < minCL) {
				continue
			}

			change.user = await this.getChangeAuthor(change)
			
			// If this is a change submitted via swarm on behalf of someone don't process the
			// change for a few minutes to give the change owner command time to be processed
			if (change.client.startsWith("swarm-")) {
				// TODO: Use the Swarm API to lookup the actual author
				if ((Date.now() - ((change.time || 0) * 1000)) < 120000) {
					this.nodeBotLogger.info(`Delaying processing of ${change.change} to give swarm time to change owner.  Now: ${Math.floor(Date.now() / 1000)} Change time: ${change.time}`)
					return
				}
			}

			GraphBot.checkCrashRequest(this.graphBotName)

			const changeResult = await this._processAndMergeCl(availableEdges, change, false)

			if (changeResult.deferred) {
				if (this.deferredCl !== change.change) {
					this.deferredSince = new Date()
				}
				this.deferredCl = change.change
				this.persistDeferralState()
				return
			}

			// Exit immediately on syntax errors or merge conflicts
			if (this.isBlocked) {
				this.deferredCl = null
				this.deferredSince = null
				this.persistDeferralState()
				return
			}

			this.deferredCl = null
			this.deferredSince = null
			this.persistDeferralState()

			if (change.change > this.lastCl) {
				this.lastCl = change.change
			}

			// Every edge that was available at the start of the tick that is still available had the chance to receive this change, even if they weren't a target
			// Count this as processed to keep them up-to-date
			for (const edgeBot of availableEdges.values()) {
				edgeBot.onNodeProcessedChange(changes, changeIndex, changeResult)
			}

			const duration = Math.round((Date.now() - startTime) / 1000);
			if (this.branchGraph.config.checkIntervalSecs < duration) {
				this.nodeBotLogger.info(`${this.fullName} yielding after ${duration}s`)
				return
			}

			// If we've been paused (or blocked?) while the previous change was being processed, stop now
			// seems either very rare on impossible in practice
			if (!this.isAvailable) {
				this.nodeBotLogger.info(`Node is no longer available to process further changes. Revisions processed: ${changeIndex}`)
				return
			}
		}
	}

	/**
	 * Emulates previous versions of "_processCl()" which would automatically create the ChangeInfo and merge.
	 */
	private async _processAndMergeCl(
		availableEdges: Map<string, EdgeBot>, change: Change, ignoreEdgePauseState: boolean,
		optOwnerOverride?: string, optWorkspaceOverride?: RoboWorkspace, optTargetBranch?: Branch | null
	) : Promise<EdgeMergeResults> {
		const result = await this._createChangeInfo(change, availableEdges, optOwnerOverride, optWorkspaceOverride, optTargetBranch)
		if (result.defer) {
			const emResult = new EdgeMergeResults()
			emResult.deferred = true
			return emResult
		}
		if (!result.info) {
			const emResult = new EdgeMergeResults()
			emResult.errors = result.errors
			emResult.syntaxError = result.syntaxError === true
			return emResult
		}

		// Pick the workspace + edge-server that the shelf(es) should be hosted on. Tricky bit:
		// edgeServerToHostShelf is shared across all targets via the shallow copy in _mergeClViaEdges,
		// so we have to land on a single edge for the whole change.
		//   - exactly one manual target: anchor on it (works even when auto siblings are present —
		//     this is the "auto-flow plus a ~target projection" case)
		//   - no manual targets, single overall target: fall back to that one (the existing
		//     forceCreateAShelf / userRequest single-target behavior)
		//   - multiple manual targets: per-target edge lookup. If they all resolve to the same
		//     edge (or none), use it. If they diverge, surface an explicit error rather than
		//     silently picking one and crashing later in editChange.
		const targets = result.info.targets || []
		const numTargets = targets.length
		const manualTargets = targets.filter(t => t.mergeMode === 'manual')
		const numManualTargets = manualTargets.length
		const isManualChange = numManualTargets > 0
		if (change.forceCreateAShelf || (change.isUserRequest && !change.forceStompChanges && !change.resolverShelf) || isManualChange) {
			let anchorTarget: MergeAction | undefined
			if (numManualTargets === 1) {
				anchorTarget = manualTargets[0]
			}
			else if (numManualTargets === 0 && numTargets === 1) {
				anchorTarget = targets[0]
			}

			if (!optWorkspaceOverride && anchorTarget) {
				const targetServerP4 = PerforceContext.getServerContext(this.logger, anchorTarget.branch.config.streamServer)
				const targetStream = anchorTarget.branch.stream ? anchorTarget.branch.stream.toLowerCase() : undefined
				const targetWorkspaceDef = await p4util.chooseBestWorkspaceForUser(targetServerP4, result.info.owner||result.info.author, targetStream)
				if (targetWorkspaceDef) {
					result.info.targetWorkspaceForShelf = targetWorkspaceDef.client
					result.info.targetWorkspaceStream = targetWorkspaceDef.Stream
				}
				optWorkspaceOverride = result.info.targetWorkspaceForShelf
				if (optWorkspaceOverride) {
					if (targetWorkspaceDef && targetWorkspaceDef.Stream && targetWorkspaceDef.Stream.toLowerCase() != targetStream) {
						this.nodeBotLogger.info(`Chose workspace ${optWorkspaceOverride} (${targetWorkspaceDef!.Stream}) as a partial match for ${targetStream}`)
					}
					else {
						this.nodeBotLogger.info(`Chose workspace ${optWorkspaceOverride}`)
					}
				}
			}
			if (optWorkspaceOverride) {
				if (!anchorTarget && numTargets > 1) {
					const emResult = new EdgeMergeResults()
					emResult.errors = ["Specifying a workspace override with multiple targets does not make sense"]
					return emResult
				}
				const lookupBranch = anchorTarget ? anchorTarget.branch : (numTargets > 0 ? targets[0].branch : undefined)
				const targetServerP4 = lookupBranch ? PerforceContext.getServerContext(this.logger, lookupBranch.config.streamServer) : this.p4
				// see if we need to talk to an edge server to create the shelf
				const edgeServer = await targetServerP4.getWorkspaceEdgeServer(
					coercePerforceWorkspace(optWorkspaceOverride)!.name)
				if (edgeServer) {
					result.info.edgeServerToHostShelf = edgeServer
				}
			}
			else if (numManualTargets > 1) {
				// Multi-manual without an external workspace override: look up each manual
				// target's user workspace and verify they all want the same edge server.
				const owner = result.info.owner || result.info.author
				const lookups = await Promise.all(manualTargets.map(async t => {
					const tp4 = PerforceContext.getServerContext(this.logger, t.branch.config.streamServer)
					const stream = t.branch.stream ? t.branch.stream.toLowerCase() : undefined
					const ws = await p4util.chooseBestWorkspaceForUser(tp4, owner, stream)
					if (!ws) {
						return { branch: t.branch, edge: undefined as EdgeServer | undefined }
					}
					const edge = await tp4.getWorkspaceEdgeServer(ws.client)
					return { branch: t.branch, edge: edge ? edge : undefined }
				}))
				const firstEdgeId = lookups[0].edge ? lookups[0].edge.id : undefined
				const allSame = lookups.every(l => (l.edge ? l.edge.id : undefined) === firstEdgeId)
				if (!allSame) {
					const detail = lookups.map(l => `${l.branch.name}=${l.edge ? l.edge.id : 'commit'}`).join(', ')
					const emResult = new EdgeMergeResults()
					emResult.errors = [
						`Multiple manual targets resolve to different edge servers (${detail}); ` +
						`cannot host all shelves on a single edge. Please request these manual integrations one at a time.`
					]
					return emResult
				}
				if (lookups[0].edge) {
					result.info.edgeServerToHostShelf = lookups[0].edge
				}
				// Intentionally not setting targetWorkspaceForShelf — each edge bot will pick its
				// own per-stream workspace lazily inside shelveChangelist.
			}
		}

		return await this._mergeClViaEdges(availableEdges, result.info, ignoreEdgePauseState)
	}

	private async _createChangeInfo(
		change: Change,
		availableEdges: Map<string, EdgeBot>,
		optOwnerOverride?: string,
		optWorkspaceOverride?: RoboWorkspace,
		optTargetBranch?: Branch | null) : Promise<InfoResult> {
		this._log_action(`Analyzing CL ${change.change}`, "verbose")

		// parse the change
		const info : ChangeInfo = await this.parseChange(change, optTargetBranch)

		if (info.defer) {
			return { errors: [], defer: true }
		}

		if (optOwnerOverride) {
			info.owner = optOwnerOverride
		}

		if (optWorkspaceOverride) {
			info.targetWorkspaceForShelf = typeof optWorkspaceOverride === "string" ? optWorkspaceOverride : optWorkspaceOverride.name
		}

		const blockedActionsToRemoveFromTargets = new Set<MergeAction>()

		if (info.targets && availableEdges.size > 0) {
			// check if we need to block a change containing assets
			const blockAssetEdges: [EdgeBot, MergeAction][] = []
			for (const action of info.targets) {
				if (action.mergeMode === 'normal' && !action.flags.has('disregardassetblock')) {

					for (const [blockTargetName, blockType] of this.branch.blockAssetTargets) {
						if (this._getBranch(blockTargetName) === action.branch) {

							const edge = availableEdges.get(action.branch.upperName)
							if (edge) {
								const autoFlow = (blockType == 'all' && info.cl > edge.lastCl)
								if (autoFlow || (info.userRequest && (blockType == 'all' || (!info.forceStompChanges && !info.forceCreateAShelf && !info.resolverShelf)))) {
									blockAssetEdges.push([edge, action])
								}
							}
							break
						}
					}
				}
			}

			if (blockAssetEdges.length > 0) {

				const [uasset, umap] = await Promise.all([
					this.p4.sizes(`${this.branch.rootPath}.uasset@=${change.change}`, true),
					this.p4.sizes(`${this.branch.rootPath}.umap@=${change.change}`, true)
				])
				const assetExts: string[] = []
				if (uasset[0].fileCount > 0) assetExts.push('uasset')
				if (umap[0].fileCount > 0) assetExts.push('umap')

				if (assetExts.length > 0) {
					for (const [edge, action] of blockAssetEdges) {
						if (!(await edge.assetsWouldIntegrate(change.change, assetExts))) {
							continue
						}

						const failure: Failure = {kind: 'Disallowed files', description: 'Changelist contains assets which are not allowed on this route'}
						const pending: PendingChange = {change: info, action, newCl: -1}

						if (!change.isUserRequest) {
							await edge.block(this.createEdgeBlockageInfo(action.branch, failure, pending))
						}

						// ... then let node do facilitate notification handling
						await this.handleMergeFailure(failure, pending)

						// remove action from targets after onChangeParsed
						blockedActionsToRemoveFromTargets.add(action)
					}
				}
			}
		}

		// stop on errors and e-mail interested parties
		if (info.errors) {
			this.nodeBotLogger.debug(`Errors during createChangeInfo():\n${info.errors.join('\n')}`)
			this.handleSyntaxError(change.desc!, info)
			return { errors: info.errors, syntaxError: true }
		}

		// Reparsed cleanly — if there was a prior syntax-error blockage for this source CL,
		// the description has been corrected. Resolve directly so we don't have to wait for
		// every edge to tick past, which may never happen if one is stuck on its own conflict.
		if (this.conflicts.resolveSyntaxErrorConflict(info.source_cl, info.owner || info.author)) {
			this.unblock(`syntax error in CL ${info.source_cl} resolved by description edit`)
		}

		// Only notify each change once, even though we reparse changes due to edges handling the same change at different times
		if (info.cl > this.lastCl) {
			this.conflicts.onChangeParsed(info, optTargetBranch)
		}

		if (blockedActionsToRemoveFromTargets.size > 0) {
			info.targets = info.targets!.filter(a => !blockedActionsToRemoveFromTargets.has(a))
		}

		// If there are any targets, start a merge to them
		if (!info.targets) {
			const nothingToDoMesasage = `Nothing to do for ${info.cl}`
			this.nodeBotLogger.silly(nothingToDoMesasage)
			return { errors:  [ nothingToDoMesasage ] }
		}

		return { info, errors: [] }
	}

	private createEmailLinkButton(buttonText: string, buttonLink: string, buttonDescription: string, textColor: string, buttonColor: string): string {
		// Keeping it simple for now
		const borderColor = textColor

		let buttonHtml = '<div>'

		buttonHtml += `<table width="100%" cellspacing="0" cellpadding="0">
<tr>
	<td>
		<table cellspacing="0" cellpadding="0">
			<tr>
				<td style="border-radius: 5px" bgcolor="${buttonColor}" >
					<a href="${buttonLink}" target="_blank" style="padding: 8px 10px; border: 1px solid ${borderColor}; ` +
						`border-radius: 5px;font-family: Helvetica, Arial, sans-serif;font-size: 14px; color: ${textColor}; ` +
						`text-decoration: none;font-weight:bold;display: inline-block; text-align: center; width: 150px">
						${buttonText}
					</a>
				</td>
				<td style="text-align: left; vertical-align: middle; padding: 5px;"> - ${buttonDescription}</td>
			</tr>
		</table>
	</td>
</tr>
</table>`

		buttonHtml += `</div><br />`

		return buttonHtml
	}
	private _sendGenericEmail(recipients: Recipients, subject: string, intro: string, message: string) {
		// intro and message can quote CL descriptions, so they must be escaped
		const params : MailParams = { intro: { value: intro }, message: { value: message }, botname: this.graphBotName,
			robomergeRootUrl: { value: this.externalRobomergeUrl, noEscape: true } }
		return this.mailer.sendEmail('generic-email-template', recipients, subject, params, this.findEmail)
	}
	private _sendBlockageEmail(blockage: Blockage) {
		const recipients = new Recipients(blockage.owner)
		const subject = `Change ${blockage.change.cl} caused blockage in ${this.fullName}`
		const intro = `Robomerge encountered an error merging change ${blockage.change.cl} from branch ${blockage.change.branch.name}.`
		const urls = this.getBlockageUrls(blockage)

		// Begin contructing email message
		let emailPreformattedText = `${blockage.failure.kind}!\n\nCL #${blockage.change.cl}: ${blockage.change.description}`
		if (blockage.failure.description) {
			emailPreformattedText += `\n\n${blockage.failure.description}`
		}

		const params : MailParams = { intro, message: emailPreformattedText, botname: this.graphBotName, 
			robomergeRootUrl: { value: this.externalRobomergeUrl, noEscape: true } }

		// The conflict CL lives on this node's own server, so link to that server's Swarm.
		const conflictSwarmURL = this.p4.swarmURL
		const conflictCLLabel = `${blockage.failure.kind} CL #${blockage.change.cl}`
		const conflictCLUrl = conflictSwarmURL
			? `<a href="${conflictSwarmURL}/changes/${blockage.change.cl}">${conflictCLLabel}</a>`
			: conflictCLLabel
		// Should never actually see 'the target branch' string
		const targetBranch = blockage.action ? blockage.action.branch.name : "the target branch"

		// Create list of action links
		let resolutionOptionsStr = ""

		const acknowledgeText = blockage.action ? `merge ${conflictCLUrl} to ${targetBranch}` : `resolve ${conflictCLUrl}`
		resolutionOptionsStr += this.createEmailLinkButton("Acknowledge Conflict", urls.acknowledgeUrl, 
			`"I will ${acknowledgeText} myself."`, '#228B22', '#ffffff') // 'Forest Green' on White
		if (urls.createShelfUrl) {
			resolutionOptionsStr += this.createEmailLinkButton("Create Shelf", urls.createShelfUrl, 
				`"I want Robomerge to create a shelf for me containing the conflict merging ${conflictCLUrl} to ${targetBranch}."`, '#228B22', '#ffffff') // 'Forest Green' on White
		}
		/*if (urls.skipUrl) {
			resolutionOptionsStr += this.createEmailLinkButton("Skip Changes", urls.skipUrl, 
				`"Robomerge should ignore ${conflictCLUrl} and not attempt to merge it to ${targetBranch}."`, '#FF8C00', '#ffffff') // Dark Orange on White
		}*/
		if (urls.stompUrl) {
			resolutionOptionsStr += this.createEmailLinkButton("Stomp Changes", urls.stompUrl, 
				`"Robomerge should attempt to stomp changes in ${targetBranch} with the content in ${conflictCLUrl}."`, '#B22222', '#ffffff') // 'Firebrick' on White)
		}

		
		// Add list to email parameters
		params.resolutionOptions = { value: resolutionOptionsStr, noEscape: true }

		return this.mailer.sendEmail('new-blockage', recipients, subject, params, this.findEmail)
	}

	// Email-only: just the blockage nag now; everything else goes through notifyUser
	private sendErrorEmail(recipients: Recipients, subject: string, message: string): void {
		// Subject only: the body can quote CL descriptions and p4 output
		this.nodeBotLogger.error(subject);
		this._sendGenericEmail(recipients, subject, ERROR_EMAIL_INTRO, message)
			.catch(err => this.nodeBotLogger.printException(err, 'Error sending nag email'))
	}

	private async parseChange(change: Change, optTargetBranch?: Branch | null): Promise<ChangeInfo> {

		// parse the description
		if (change.desc && typeof(change.desc.split) !== 'function') {
			this.nodeBotLogger.warn(`Unrecognised description type: ${typeof(change.desc)}, CL#${change.change}`)
			change.desc = '<description not available>'
		}

		const combinedMacros = combineMacros(this.branch.macros, this.branchGraph.config.macros)

		const parseDescCommonParams = {
			isDefaultBot: this.branch.isDefaultBot,
			graphBotName: this.graphBotName,
			cl: change.change,
			aliasesUpper: this.branchGraph.config.aliases.map(s => s.toUpperCase()),
			macros: combinedMacros,
			logger: this.nodeBotLogger
		}

		const parsedLines = parseDescription(change.desc, {parser: this.branch.changelistParser, ...parseDescCommonParams})

		const commandOverride = (change.commandOverride || '').trim()
		if (commandOverride) {

			// When commandOverride comes from the reconsider box (a user request), the user is
			// explicitly targeting this bot, so bare #robomerge directives should be accepted
			// regardless of whether this is the default bot for the source node.
			const parsedOverride = parseDescription(commandOverride, {lineEnd: '|', ...parseDescCommonParams, isDefaultBot: parseDescCommonParams.isDefaultBot || !!change.isUserRequest})
			if (change.accumulateCommandOverride) {
				parsedLines.append(parsedOverride)
			}
			else {
				parsedLines.override(parsedOverride)
			}
		}

		// Author is always CL user
		const author = (change.user || 'robomerge').toLowerCase()

		let source_cl = change.change

		// make the end description (without any robomerge tags or 'at' references)
		const description = parsedLines.descFinal.join('\n').replace(/@/g, '[at]').trim()

		// default source to current
		if (!parsedLines.source) {
			parsedLines.source = `CL ${change.change} in ${this.branch.rootPath}`
		}
		else {
			let m = parsedLines.source.match(/^CL (\d+)/)
			let num = m ? (parseInt(m[1]) || 0) : 0
			source_cl = num > 0 ? num : change.change
		}

		// By default, we should perform any submit that comes from a change.
		// If the change is setup to be forcibly shelved, honor it
		let forceCreateAShelf = !!change.forceCreateAShelf
		let skipAfterShelf = !!change.skipAfterShelf
		let sendNoShelfNotification = !!change.sendNoShelfNotification

		let forceStompChanges = !!change.forceStompChanges
		let forceApproved = !!change.forceApproved
		let additionalDescriptionText = change.additionalDescriptionText

		const info: ChangeInfo = {
			branch: this.branch,
			cl: change.change,
			source_cl: source_cl,
			author,
			source: parsedLines.source,
			description,
			propagatingNullMerge: parsedLines.propagatingNullMerge,
			forceCreateAShelf, skipAfterShelf, sendNoShelfNotification,

			forceStompChanges, forceApproved, additionalDescriptionText,
			resolverShelf: change.resolverShelf,
			overriddenCommand: commandOverride,
			macros: parsedLines.expandedMacros
		}

		if (change.isUserRequest) {
			info.userRequest = optTargetBranch ? 'edge-reconsider' : 'node-reconsider'
		}

		if (parsedLines.authorTag) {
			info.authorTag = parsedLines.authorTag
		}

		if (parsedLines.owner) {
			info.owner = parsedLines.owner
		}

		if (parsedLines.isBackout) {
			info.isBackout = true
			if (parsedLines.backoutSourceCl !== null) {
				info.backoutSourceCl = parsedLines.backoutSourceCl
			}
		}

		// For non-default bots on a shared stream: stay strictly behind the default bot
		if (!this.branch.isDefaultBot && !commandOverride) {
			const state = this._checkDefaultBotState(change.change)
			if (state === 'defer') {
				info.defer = true
				return info
			}
			if (state === 'no-default-bot' && parsedLines.hasDefaultBotDirective) {
				if (!ignoreUnknownTargetsFor(this.branch)) {
					info.errors = [`Default bot #ROBOMERGE directive found but this node has no default bot — use #ROBOMERGE[${this.graphBotName}] to target this bot explicitly`]
					return info
				}
				// Slim test mode: the default bot for this stream simply isn't in the loaded
				// graph. Treat the directive as if it targeted an unknown target and proceed.
			}
		}

		if (parsedLines.errors.length > 0) {
			info.errors = parsedLines.errors
			return info
		}

		// compute targets if list is not empty
		const defaultTargets = commandOverride ? [] :
								parsedLines.useDefaultFlow ? this.branch.defaultFlow :
								this.branch.forceFlowTo

		const args = parsedLines.arguments
		if (optTargetBranch || (args.length + defaultTargets.length) > 0) {
			const computeResult = computeTargets(this.branch, this.ubergraph, change.change, info, args, defaultTargets, this.nodeBotLogger, optTargetBranch)
			if (computeResult) {
				const [computedMergeActions, flags] = computeResult

				if (computedMergeActions.length > 0) {

					const mergeActions: MergeAction[] = []

					for (const action of computedMergeActions) {
						const edgeProperties = this.branch.edgeProperties.get(action.branch.upperName)

						if (edgeProperties) {
							// let ignore and disregard cancel each other out here, but don't honour ignore here so we can validate it at the bottom of the function
							const authorIsExcluded = !info.userRequest && edgeProperties.excludeAuthors && edgeProperties.excludeAuthors.indexOf(info.author) >= 0

							if (authorIsExcluded && (!flags.has('disregardexcludedauthors') || flags.has('ignore'))) {
								// skip this one
								const skipMessage = `Skipping CL ${info.cl} due to excluded author '${info.author}'`
								this.nodeBotLogger.info(skipMessage)
								continue
							}

							if (edgeProperties.excludeDescriptions && !info.userRequest) {
								let descriptionIsExcluded = false
								for (const pattern of edgeProperties.excludeDescriptions) {
									if (info.description.search(new RegExp(pattern,"s")) >= 0) {
										//skip this one
										const skipMessage = `Skipping CL ${info.cl} due to excluded description pattern '${pattern}'`
										this.nodeBotLogger.info(skipMessage)
										descriptionIsExcluded = true
										break
									}
								}
								if (descriptionIsExcluded) { //TODO: consider disregard flag
									continue
								}
							}
							
							if (edgeProperties.changelistFilter) {
								const changelistFilter = changelistFilters.get(edgeProperties.changelistFilter.name)
								if (changelistFilter && !changelistFilter.submitPhase) {
									const filterResult = await changelistFilter.shouldFilter(info, action, edgeProperties, this.nodeBotLogger)
									switch(filterResult.result) {
										case 'allow':
											action.flags.add('#filter_approved#')
											break
										case 'block':
											action.flags.add('#filter_blocked#')
											break
										case 'skip':
											continue
										default:
											// 'approve' is a submit-phase-only outcome; a pre-integration
											// filter should never return it. Log and treat as no-op.
											this.nodeBotLogger.warn(`Filter '${edgeProperties.changelistFilter.name}' returned unexpected pre-integration result '${filterResult.result}'`)
									}
									if (filterResult.message) {
										action.flags.add(`#filter_reason_${filterResult.message}`)
									}
								}
							}

							if (info.forceApproved) {
								action.flags.add('#approval_bypassed#')
							}
						}
						mergeActions.push(action)
					}

					if (mergeActions.length > 0) {
						info.targets = mergeActions
					}

					if (info.targets && flags.has('ignore')) {
						if (this.branch.config.disallowDeadend) {
							info.errors = ['deadend (ignore) disabled for this stream']
						}
						else {
							delete info.targets
						}
					}
				}
			}

		}

// try doing all of disallowDeadend, exludedAuthor and disregaredExlcuded here
//	disallowDeadend is by source node, others
//	only complain about disallowDeadend if any targets remaining 
// recreate target list, excluding 

	// if (ri.flags.has('ignore')) {
	// 	return { computeResult: null, errors: allowIgnore ? [] : ['deadend (ignore) disabled for this stream'] }
	// }



		if (!info.errors) {
			const errors: string[] = []
			const actions = info.targets || []
			processOtherBotTargets(parsedLines, this.branch, this.ubergraph, actions, errors)
			if (actions.length > 0) {
				info.targets = actions
			}
			if (errors.length > 0) {
				info.errors = errors
			}
		}
		return info
	}

	private _getBranch(name: string) {
		return this.branchGraph.getBranch(name) || null;
	}

	private async _mergeClViaEdge(target: MergeAction, availableEdges: Map<string, EdgeBot>, info: ChangeInfo, ignoreEdgePauseState: boolean, mergedChanges: EdgeMergeResults) {
		if (!this.hasEdge(target.branch)) {
			const err = new Error(`No edge exists for target branch "${target.branch.name}"\nCurrent Edges: ${this.printEdges()}`)
			this.nodeBotLogger.printException(err)
			return err
		}

		const targetEdge = availableEdges.get(target.branch.upperName)

		// If the edge requested is currently not available this tick, simply log that we skipped it and move on
		if (!targetEdge) {
			this.nodeBotLogger.verbose(`No available edges can serve CL ${info.cl} -> ${target.branch.name} this tick.`)
			return
		}

		// Check the edge's state only once we hold its client, so a queued request that ran first is accounted for
		return targetEdge.withExclusiveClient(() => this._mergeClViaEdgeExclusive(target, targetEdge, availableEdges, info, ignoreEdgePauseState, mergedChanges))
	}

	private async _mergeClViaEdgeExclusive(target: MergeAction, targetEdge: EdgeBot, availableEdges: Map<string, EdgeBot>, info: ChangeInfo, ignoreEdgePauseState: boolean, mergedChanges: EdgeMergeResults) {
		// Gate problem: say gate is 15, last integrated on edge was 12, incoming is 17. Edge is available because 12 < 15
		// Note: good thing about using availability (in theory) - will not fetch loads of revisions repeatedly

		// assuming ignoreEdgePauseState is false only in the regular flow, so we're good updating edge last CLs
		if (!ignoreEdgePauseState) {

			// give edge a chance to take its gate into account
			targetEdge.preIntegrate(info.cl)

			// If this edge is paused, skip it but we'll have to report it so the node doesn't advance its lastCl
			if (!targetEdge.isAvailable) {
				mergedChanges.markSkipped(target.branch)
				availableEdges.delete(targetEdge.targetBranch.upperName)
				return
			}
		}

		// If this is not a manual change, ensure we don't tell an edge that has moved past this point to redo work
		if (!info.userRequest && info.cl <= targetEdge.lastCl) {
			this.nodeBotLogger.debug(`${info.cl} is behind ${targetEdge.displayName} lastCL: ${targetEdge.lastCl}`)
			return
		}

		if (this.tickJournal) {
			++this.tickJournal.merges
		}

		const additionalDescription = 
		targetEdge.implicitCommands
			.map(s => s + '\n')
			.join('')

		const integrationResult = await targetEdge.performMerge(info, target, additionalDescription)

		// wake up target nodebot, so look for further merges or conflict resolutions
		const targetNodebot = target.branch.bot as NodeBot
		if (targetNodebot) {
			targetNodebot.ticksSinceLastNewP4Commit = 0
			targetNodebot.skipTickCounter = 0
		}

		// If the target edge is now blocked after the merge attempt, remove it from future merges this tick
		if (targetEdge.isBlocked) {
			this.nodeBotLogger.info(`${targetEdge.displayName} is blocked after attempting to merge ${info.cl}, removing edge from merges this tick.`)
			availableEdges.delete(targetEdge.targetBranch.upperName)
		}

		mergedChanges.addIntegrationResult(target, integrationResult)

		return integrationResult
	}

	private async _mergeClViaEdges(availableEdges: Map<string, EdgeBot>, info: ChangeInfo, ignoreEdgePauseState: boolean) : Promise<EdgeMergeResults> {

		const mergedChanges = new EdgeMergeResults()
		// allSettled: a failure must not return while sibling targets still hold their edge client locks
		const mergeResults = await allSettledOrThrow(info.targets!.map(async (target) => this._mergeClViaEdge(target, availableEdges, {...info}, ignoreEdgePauseState, mergedChanges)))

		for (const mergeResult of mergeResults) {
			if (mergeResult instanceof Error) {
				throw mergeResult
			}
		}

		return mergedChanges
	}

	handleRoboShelveError(failure: Failure, toShelve: PendingChange) {
		const owner = getIntegrationOwner(toShelve) || toShelve.change.author
		const ownerEmail = this.p4.getEmail(owner)
		const blockage: Blockage = {change: toShelve.change, failure, owner, ownerEmail,
										time: new Date, action: toShelve.action}
		this.eventTriggers.reportBlockage(blockage, true)
	}

	private _checkDefaultBotState(cl: number): 'defer' | 'no-default-bot' | 'proceed' {
		// Find default bots monitoring the same stream as this non-default bot.
		// We cannot rely on 'general'-flagged edges because a default bot with flowsTo:[]
		// creates no edges at all, so we iterate all known branch graphs instead.
		const myStream = this.branch.stream
		const seenGraphs = new Set<BranchGraphInterface>()
		let foundDefaultBot = false

		for (const branchGraph of this.ubergraph.graph.branchGraphAliases.values()) {
			if (branchGraph === this.branchGraph) continue     // skip our own bot
			if (seenGraphs.has(branchGraph)) continue          // aliases may point to same graph
			seenGraphs.add(branchGraph)

			for (const branch of branchGraph.branches) {
				if (branch.stream !== myStream || !branch.isDefaultBot) continue

				foundDefaultBot = true
				const defaultNodeBot = branch.bot
				if (!defaultNodeBot) continue

				// Default bot hasn't processed this CL yet (including if blocked on a syntax error) — defer
				if (defaultNodeBot.lastCl < cl) {
					this.nodeBotLogger.info(`CL ${cl}: deferring — default bot (${branchGraph.botname}) has not yet processed this CL (lastCl=${defaultNodeBot.lastCl})`)
					return 'defer'
				}
			}
		}

		return foundDefaultBot ? 'proceed' : 'no-default-bot'
	}

	private async handleSyntaxError(originalCommitMessage: string, change: ChangeInfo) {
		const shortMessage = `Syntax error in CL ${change.cl}`
		let message = `CL ${change.cl} in ${this.branch.rootPath} contained one or more RoboMerge syntax errors (see below).\n\n`
		for (const err of change.errors!) {
			message += `* ${err}\n`
		}

		const owner: string = change.owner || change.author

		if (change.userRequest) {
			this.nodeBotLogger.info(shortMessage + ` (reconsider triggered by ${change.owner})`)
			await this.notifyUser({
				who: owner,
				cl: change.cl,
				subject: shortMessage,
				slackText: message,
				slackStyle: SlackMessageStyles.DANGER,
				emailIntro: ERROR_EMAIL_INTRO,
				emailBody: `${message}\nFull CL description:\n\n${originalCommitMessage}`
			})
		}
		else {
			// see if we've already sent a notification for this one
			const existingBlockage = this.conflicts.find(null, change.source_cl)
			const blockageOccurred = existingBlockage ? existingBlockage.time : new Date

			if (!existingBlockage) {
				const ownerEmail = this.p4.getEmail(owner)
				const triager = this.getBranchProperty("triager")
				const triagerEmail = triager && this.p4.getEmail(triager)
				this.conflicts.onBlockage({action: null, change, failure: {kind: 'Syntax error', description: message}, owner,
					ownerEmail, triager, triagerEmail, time: blockageOccurred})
			}
			else {
				// The CL description may have been edited since the original blockage. Compare
				// the new error text against the persisted snapshot.
				const newSnapshot = normalizeForFingerprint(message)
				const oldSnapshot = existingBlockage.detailsSnapshot && existingBlockage.detailsSnapshot[0]
				if (newSnapshot !== oldSnapshot) {
					const ownerEmail = this.p4.getEmail(owner)
					const triager = this.getBranchProperty("triager")
					const triagerEmail = triager && this.p4.getEmail(triager)
					this.conflicts.updateBlockage({action: null, change, failure: {kind: 'Syntax error', description: message}, owner,
						ownerEmail, triager, triagerEmail, time: blockageOccurred})
				}
			}

			// Stay blocked until the per-tick reparse comes back clean
			const pauseInfo = NodeBot._makeBlockageInfo(shortMessage, message, change, blockageOccurred)
			this.block(pauseInfo)
		}
	}

	/** return true if this is a new flow blockage (excludes reconsiders) */
	async handleMergeFailure(failure: Failure, pending: PendingChange, postIntegrate?: boolean) {
		const targetBranch = pending.action.branch
		const shortMessage = `${failure.kind} while merging CL ${pending.change.cl} to ${targetBranch.name}`

		const owner = getIntegrationOwner(pending) || pending.change.author
		if (pending.change.userRequest) {
			this.nodeBotLogger.info(shortMessage + ` (reconsider triggered by ${pending.change.owner})`)

			// Slack gets mrkdwn links and bold, the email gets plain text
			const compose = (slack: boolean) => {
				const link = slack ? makeClLink : makePlainClLink
				let message = `While reconsidering ${link(pending.change.cl, swarmURLForBranch(pending.change.branch), `Change ${pending.change.cl}`)}`

				// details are sent separately, so still say what kind of failure it was
				message += '\n' + (failure.details ? `${failure.kind} merging to ${targetBranch.name}` : failure.description)

				if (postIntegrate && pending.change.targetWorkspaceForShelf) {
					const workspace = pending.change.targetWorkspaceForShelf
					message += `\n\nShelved ${link(pending.newCl, swarmURLForBranch(pending.action.branch))} in workspace ${workspace}`

					const workspaceStream = pending.change.targetWorkspaceStream
					const targetStream = targetBranch.stream
					if (workspaceStream && targetStream && workspaceStream.toLowerCase() != targetStream.toLowerCase()) {
						const note = `NOTE: The shelved files are for ${targetStream}, but ${workspace} is on ${workspaceStream}. ` +
							`The files are likely outside that workspace's view, so unshelving there may fail. Switch ` +
							`${workspace} to ${targetStream}, or create a workspace on ${targetStream} and reconsider again.`
						message += `\n\n${slack ? `*${note}*` : note}`
					}
				}
				return message
			}

			await this.notifyUser({
				who: owner,
				cl: pending.newCl,
				subject: shortMessage,
				slackText: compose(true),
				slackStyle: SlackMessageStyles.WARNING,
				emailIntro: ERROR_EMAIL_INTRO,
				emailBody: compose(false),
				details: failure.details
			})
			return false
		}

		return this.findOrCreateBlockage(failure, pending, shortMessage)
	}

	findOrCreateBlockage(failure: Failure, pending: PendingChange, shortMessage: string, approval?: {settings: ApprovalOptions, shelfCl: number}) {
		const owner = getIntegrationOwner(pending) || pending.change.author

		// see if we've already created a notification for this one
		const existingBlockage = this.conflicts.find(pending.action.branch, pending.change.source_cl)
		const blockageOccurred = existingBlockage ? existingBlockage.time : new Date

		const ownerEmail = this.p4.getEmail(owner)
		const triager = this.getBranchProperty({targetBranchName: pending.action.branch.upperName, property: "triager"})
		const triagerEmail = triager && this.p4.getEmail(triager)
		const blockage: Blockage = {change: pending.change, action: pending.action, failure, owner, ownerEmail, triager, triagerEmail, time: blockageOccurred, approval}

		if (existingBlockage) {
			this.nodeBotLogger.info(shortMessage + ' (already notified)')

			this.conflicts.updateBlockage(blockage)
			return false
		}
		if (this.tickJournal && (failure.kind === 'Merge conflict' || failure.kind === 'Exclusive check-out')) {
			++this.tickJournal.conflicts;
		}

		this.conflicts.onBlockage(blockage)
		return true
	}

	async reportApprovalRequired(approval: ApprovalOptions, pending: PendingChange) {
		if (this.slackMessages) {
			const authorEmail = await this.p4.getEmail(pending.change.author)
			const slackAuthor = authorEmail ? await this.slackMessages.getSlackUser(authorEmail) : null
			const ownerEmail = pending.change.owner && pending.change.owner != pending.change.author ? await this.p4.getEmail(pending.change.owner) : null
			const slackOwner = ownerEmail ?  await this.slackMessages.getSlackUser(ownerEmail) : null

			const fields: SlackMessageField[] = [
				{title: 'Shelved Change', short: true, value: makeClLink(pending.newCl, swarmURLForBranch(pending.action.branch))}
			]

			let message = (slackAuthor ? `<@${slackAuthor}>` : `@${pending.change.author}`) +
						  "'s change " +
						  (ownerEmail ? "owned by " + (slackOwner ? `<@${slackOwner}> ` : `@${pending.change.owner} `) : "") +
						  `in ${pending.action.branch.name} needs to be approved.\n\n` +
						  approval.description

			const opts: SlackMessage = {
				title:'',
				text: message,
				style: SlackMessageStyles.DANGER,
				fields,
				mrkdwn: true,
				channel: approval.channelId,
				cl: pending.change.cl,
				target: pending.action.branch.upperName
			}

			this.slackMessages.postNonConflictMessage(opts)
		}
	}
	private getBranchProperty(property: string): any
	private getBranchProperty(args: {targetBranchName?: string, property: string}): any
	private getBranchProperty(property_or_args: string | {targetBranchName?: string, property: string}) {
		const isArgs = typeof(property_or_args) !== 'string'
		const {targetBranchName, property} = (isArgs ? property_or_args : {targetBranchName: undefined, property: property_or_args})
		
		const configKey = property as keyof BotConfig
		const edgeKey   = property as keyof EdgeOptions
		const nodeKey   = property as keyof NodeOptions

		let prop: any | null = this.branchGraph.config[configKey]
		if (targetBranchName) {
			const targetBranch = this.branchGraph.getBranch(targetBranchName)
			if (targetBranch && targetBranch.config[nodeKey] !== undefined)
			{
				prop = targetBranch.config[nodeKey]
			}

			const edgeProperties = this.branch.edgeProperties.get(targetBranchName)
			if (edgeProperties && edgeProperties[edgeKey] !== undefined) {
				prop = edgeProperties[edgeKey]
			}
		}
		else if (this.branch.config[nodeKey] !== undefined)
		{
			prop = this.branch.config[nodeKey]
		}
		return prop
	}

	private async sendNagNotifications() {
		let naggedSomeone = false
		const now = Date.now()
		for (const conflict of this.conflicts.getConflicts()) {

			const blockedEdge = conflict.targetBranchName ? this.getImmediateEdge(conflict.targetBranchName) : null
			if (blockedEdge && blockedEdge.isManuallyPaused) {
				continue
			}

			const getNagProperty = (property: string) => {
				return this.getBranchProperty({targetBranchName: conflict.targetBranchName, property})
			}
			
			const nagWhenBlocked = getNagProperty("nagWhenBlocked")
			
			if (nagWhenBlocked) {
				const ageMinutes = ((now - conflict.time.getTime()) / 1000) / 60

				if (this.slackMessages) {

					const nagSchedule = (conflict.acknowledger && (getNagProperty("nagAcknowledgedSchedule") || DEFAULT_ACKNOWLEDGED_NAG_SCHEDULE))
											|| getNagProperty("nagSchedule") || DEFAULT_NAG_SCHEDULE

					const nagDelay = conflict.lastNagTime ? ((now - conflict.lastNagTime.getTime()) / 1000) / 60 : ageMinutes
					const nagWait = nagSchedule[Math.min(conflict.nagCount, nagSchedule.length - 1)]
					const nagLeeway = getNagProperty("nagAcknowledgedLeeway") || DEFAULT_ACKNOWLEDGED_NAG_LEEWAY
					const giveLeeway = conflict.acknowledgedAt && (nagLeeway > ((now - conflict.acknowledgedAt.getTime()) / 1000) / 60)

					if (nagDelay > nagWait && !giveLeeway) {
						conflict.nagCount++ 
						conflict.lastNagTime = new Date(now)
						naggedSomeone = true
						const triager = getNagProperty("triager")
						this.eventTriggers.nagBlockage({
							sourceBranch: this.branch,
							conflict,
							triager,
							triagerEmail: triager && this.findEmail(triager),
							ownerEmail: this.findEmail(conflict.owner),
							acknowledgerEmail: conflict.acknowledger ? this.findEmail(conflict.acknowledger) : undefined,
							retryDisabledReason: blockedEdge?.pauseState.blockagePauseInfo?.retryDisabledReason
						})
					}
				}
				else if (conflict.nagCount == 0) // for now we'll maintain the email only once behavior
				{
					if (ageMinutes > NAG_EMAIL_MIN_TIME_MINUTES) {

						conflict.nagCount = 1
						naggedSomeone = true

						this.sendErrorEmail(new Recipients(conflict.owner),
							`${this.graphBotName} RoboMerge blocked for more than ${NAG_EMAIL_MIN_TIME_DESCRIPTION}`,
							`Please check robomerge page for more details`
						)
					}
				}
			}
		}

		if (naggedSomeone) {
			this.conflicts.persist()
		}
	}

	
}
