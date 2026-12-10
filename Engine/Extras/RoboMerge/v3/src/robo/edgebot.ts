// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import * as p4util from '../common/p4util';
import { allSettledOrThrow } from '../common/helper';

import { ContextualLogger, sanitizeError } from "../common/logger";
import { Change, coercePerforceWorkspace, ConflictedResolveNFile, EdgeServer, EditChangeOpts, ExclusiveFileDetails, EXCLUSIVE_CHECKOUT_REGEX } from "../common/perforce";
import { getRootDirectoryForBranch, IntegrationSource, IntegrationTarget, isExecP4Error, PerforceContext } from "../common/perforce";
import { VersionReader } from "../common/version";
import { applyBackoutStompRestore, BackoutRestoreParams } from "./backout-restore";
import { recordBackoutRestoreDecision } from "./backout-restore-log";
import { recordIntegrationCollision } from "./integration-collision-log";
import { EdgeBotInterface, IPCControls, ReconsiderArgs } from "./bot-interfaces";
import { AlreadyIntegrated, Branch, ChangeInfo, ConflictingFile, Failure, GetStompVerificationResult, MergeAction, MergeConflictAdditionalInformation, PendingChange, ResolveResultAdditionalInfo } from "./branch-interfaces";
import { EdgeOptions, IntegrationMethod } from "./branchdefs";
import { PersistentConflict } from "./conflict-interfaces";
import { BotEventTriggers } from "./events";
import { Gate } from "./gate";
import { ERROR_EMAIL_INTRO, NodeBot } from "./nodebot";
import { isUserAKnownBot, postMessageToChannel } from "./notifications";
import { PerforceStatefulBot } from "./perforce-stateful-bot";
import { RoboArgs } from "./roboargs";
import { Context } from "./settings";
import { SlackMessageStyles } from "./slack";
import { PauseState } from "./state-interfaces";
import { BlockagePauseInfo, BlockagePauseInfoMinimal, EdgeStatusFields } from "./status-types";
import { getIntegrationOwner, changelistFilters, ChangelistFilterResult } from "./targets";
import { checkShelfDescription, checkUnshelvedShelf, listPaths, perforceRefusal, refusedFiles } from "./shelf-submit";

const FAILED_CHANGELIST_PAUSE_TIMEOUT_SECONDS = 5 * 60
const JIRA_REGEX = /^\s*#jira\s+(.*)/i
const UE_JIRA_REGEX = /(?:^|[^a-z0-9])((?:ue)-\d+)(?=$|[^a-z0-9])/gi

// Keyed by client name rather than edge, so edges whose names collide also queue up
const clientQueues = new Map<string, Promise<unknown>>()

// type ResolveResultDetail = 'quick' | 'detailed'

type EdgeIntegrationResult = 'ok' | 'shelved' | 'nothing to do' | 'skipped' | 'error'

export class EdgeIntegrationDetails {
	result: EdgeIntegrationResult
	message = ''
	cl = -1 // either submitted or shelved cl (may need Change in shelved case, let's see)

	constructor(result: EdgeIntegrationResult, arg?: string | number) {
		this.result = result
		switch (typeof arg) {
			case 'string': this.message = arg as string; break
			case 'number': this.cl = arg as number; break
		}
	}
}

/** results from integrating along available outgoing edges */
export class EdgeMergeResults {
	addIntegrationResult(action: MergeAction, result: EdgeIntegrationDetails) {
		this.edges.set(action.branch.upperName, result)
	}

	allChanges() {
		return [...this.edges].map(([_, v]) => v.cl).filter(n => n > 0)
	}

	markSkipped(target: Branch) {
		this.edges.set(target.upperName, new EdgeIntegrationDetails('skipped'))
	}

	wasSkipped(target: Branch) {
		return this.edges.has(target.upperName) && this.edges.get(target.upperName)!.result === 'skipped'
	}

	/** shelved or committed cl */
	getTargetCl(target: Branch) {
		const val = this.edges.get(target.upperName)
		return val && val.cl
	}

	// tuples of target name, result, opt change
	edges = new Map<string, EdgeIntegrationDetails>()
	// accumulated errors for all edges
	errors: string[] = []
	deferred = false
	// errors were RoboMerge syntax errors (handleSyntaxError already DM'd the user)
	syntaxError = false
}


class EdgeBotImpl extends PerforceStatefulBot {
	readonly graphBotName: string
	readonly branch: Branch
	readonly sourceBranch: Branch
	private readonly edgeBotLogger: ContextualLogger

	// These are the quality control gates, usually driven by CI systems
	// and inside //GamePlugins/Main/Programs/Robomerge/gates/
	private gate: Gate

	// would like to encapsulate this in EdgeBot, but resolution is currently done by node bot
	private currentIntegrationStartTimestamp = -1

	// Catch-up progress: count of changes the edge actually integrated during the
	// current tick, and the count from the previous tick (snapshotted on each
	// tick boundary so the UI has a stable nonzero number to display between ticks).
	private currentTickIntegrations = 0
	private lastTickIntegrations = 0

	/**
	 * Returns true if bot is currently merging a change
	 */
	private activity = ''
	private activeCount = 0 // ideally we'd only do one thing at a time, but verifyStomp runs in parallel
	get isActive() { return this.activeCount > 0 }

	// a request merged this blockage CL; kept after the unblock so integrating the CL again can't block on it
	blockageMerged?: {cl: number, by: string}

	block(blockageInfo: BlockagePauseInfoMinimal, pauseDurationSeconds?: number) {
		// a new blockage, even on the same CL, has not been merged yet
		if (!this.isBlocked) {
			this.blockageMerged = undefined
		}
		super.block(blockageInfo, pauseDurationSeconds)
	}

	constructor(private sourceNode: NodeBot, targetBranch: Branch, defaultLastCl: number, 
		private options: EdgeOptions,
		private readonly eventTriggers: BotEventTriggers, 
		private createEdgeBlockageInfo: (failure: Failure, pending: PendingChange) => BlockagePauseInfo, 
		settings: Context,
		matchingNodeConflict?: PersistentConflict) 
	{
		super(settings, reason => {
			this.edgeBotLogger.info('Queueing unblock, because ' + reason)
			this.queueUnblock()
		}, options.initialCL || defaultLastCl)

		this.sourceBranch = sourceNode.branch
		this.branch = targetBranch
		this.graphBotName = sourceNode.graphBotName
		this.edgeBotLogger = new ContextualLogger(this.fullNameForLogging, undefined,
			{ bot: this.graphBotName, node: this.sourceBranch.name, edge: this.branch.name })

		this.p4 = PerforceContext.getServerContext(this.edgeBotLogger, sourceNode.branch.config.streamServer)
		this.eventTriggers.onChangeParsed((info: ChangeInfo) => this.onGlobalChange(info))
		this.gate = new Gate(
			{ from: this.sourceBranch
			, to: this.branch
			, edgeLastCl: this.lastCl
			, eventTriggers: this.eventTriggers
			},
			{options, p4: this.p4, logger: this.edgeBotLogger.createChild('gate')},
			this.settings
		)

		// Ensure edge's pause state isn't active but the parent node has a conflict assigned
		if (!this.pauseState.isBlocked() && matchingNodeConflict && matchingNodeConflict.cl < this.lastCl) {
			// If this is the case, we somehow lost our pause info. Back up our lastCl to ensure we hit it again
			// (We don't actually need to provide a culprit or reason)
			this.forceSetLastClWithContext(matchingNodeConflict.cl - 1, this.fullName, "Setting edge back to encounter conflict again")
		}
		
		this.start()
	}

	get targetBranch() {
		return this.branch
	}
	get fullName() {
		return `${this.sourceNode.fullName} -> ${this.targetBranch.name}`
	}
	get fullNameForLogging() {
		return `${this.sourceNode.fullNameForLogging}=>${this.targetBranch.name}`
	}
	get displayName() {
		return `${this.sourceNode.displayName} -> ${this.targetBranch.displayName}`
	}
	get incognitoMode() {
		return !!this.options.incognitoMode
	}
	get disallowSkip() {
		return !!this.options.disallowSkip
	}
	get implicitCommands() {
		return this.options.implicitCommands || []
	}

	get resolver() {
		return this.options.resolver
	}

	get isTerminal() {
		return !!this.options.terminal
	}
	get excludedAuthors() {
		return this.options.excludeAuthors || []
	}
	get excludedDescriptions() {
		return this.options.excludeDescriptions || []
	}
	protected get logger() {
		return this.edgeBotLogger
	}

	async setBotToLatestCl(): Promise<void> {
		this.gate.numChangesRemaining = 0
		return PerforceStatefulBot.setBotToLatestClInBranch(this, this.sourceBranch)
	}

	protected _forceSetLastCl_NoReset(value: number) {
		this.gate.numChangesRemaining = 0
		this.gate.setEdgeLastCl(value)
		return super._forceSetLastCl_NoReset(value)
	}

	/**
	 return value ignored
	 want to separate out edge bot's tick from Bot hierarchy
	 (truthy tick not really part of bot interface)
	 */
	async tick() {
		// Snapshot last tick's integration count so the UI has a stable display
		// across the gap between ticks; reset the counter for the new tick.
		this.lastTickIntegrations = this.currentTickIntegrations
		this.currentTickIntegrations = 0

		// Update the Last Good Change from the gate file in Perforce
		this.gate.tick()
		if (this.sourceNode.previewMode) {
		    return true
		}
		// Add any actions that should occur only if not in preview mode here
		return true
	}

	// isAvailable override to take account of gates
	get isAvailable() {
		// if paused on a gate, normally this.lastGoodCL === this.lastCl
		// (while C=this.lastGoodCL was being integrated, this.lastCl was still set to the previous CL. When
		// the integration completes, this.lastCl gets set to C and isAvailable becomes false)
		return super.isAvailable && this.gate.isGateOpen()
	}

	preIntegrate(cl: number) {
		const newLastCl = this.gate.preIntegrate(cl)
		if (newLastCl) {
			// do not call updateLastCl, since this request came from the gate object
			this.lastCl = newLastCl
		}

	}

	private updateLastCl(changesFetched: Change[], changeIndex: number, targetCl?: number) {
		this.gate.updateLastCl(changesFetched, changeIndex, targetCl)
		this.logger.verbose(`updating last cl to ${this.gate.lastCl} (${changesFetched.length}, ${changeIndex}, ${targetCl})`)
		super._forceSetLastCl_NoReset(this.gate.lastCl)
	}

	onNodeProcessedChange(changesFetched: Change[], changeIndex: number, results: EdgeMergeResults) {
		const change = changesFetched[changeIndex]
		if (this.isAvailable && this.lastCl < change.change && !results.wasSkipped(this.targetBranch)) {
			const targetCl = results.getTargetCl(this.targetBranch)
			this.updateLastCl(changesFetched, changeIndex, targetCl)
			++this.currentTickIntegrations
		}
		else {
			this.gate.numChangesRemaining = this.gate.calcNumChangesRemaining(changesFetched, changeIndex)
		}
	}

	get lastTickIntegrationCount() {
		return this.lastTickIntegrations
	}

	private analyzeConflict(unresolved: ConflictedResolveNFile[]) {
		const results: ConflictingFile[] = []

		for (const file of unresolved) {
			if (file.resolveType.toLowerCase() === "branch") {
				results.push({name: file.fromFile, kind: "branch"})
			}
			else if (file.resolveType.toLowerCase() === "delete") {
				results.push({name: file.fromFile, kind: "delete"})
			}
			else if (file.resolveType.toLowerCase() === "content") {
				results.push({name: file.fromFile, kind: "merge"})
			} else {
				// We really shouldn't get this kind, but it's better to display unknown than skip displaying the file
				results.push({name: file.fromFile, kind: "unknown"})
			}
		}
		return results
	}

	private async analyzeIntegrationError(errors: string[]) {
		
		let results: ExclusiveFileDetails[] = []
		let paths = []
		for (const err of errors) {
			const match = err.match(EXCLUSIVE_CHECKOUT_REGEX)
			if (match) {
				if (paths.length < RoboArgs.exclusiveLockOpenedsToRun) {
					paths.push({depotPath: match[1] + match[2], name: match[2]})
				} else {
					results.push({depotPath: match[1] + match[2], name: match[2], user: "", client: ""})
				}
			}
		}

		if (paths.length > 0) {
			results = [...(await this.p4.getOpenedDetails(paths)),...results]
		}

		return results
	}

	private describeDuration(seconds: number) {
		return seconds < 60 ? `${Math.round(seconds)}s` : `${Math.round(seconds / 60)}m`
	}

	private slowMergeNoRetryThreshold(): number {
		const levels = [
			this.options.slowMergeNoRetrySeconds,
			this.sourceBranch.config.slowMergeNoRetrySeconds,
			this.sourceBranch.parent.config.slowMergeNoRetrySeconds
		]
		for (const value of levels) {
			if (value !== undefined && value !== null) {
				return Number(value)
			}
		}
		return Number(RoboArgs.slowMergeNoRetrySeconds)
	}

	private blockAfterFailedMerge(failure: Failure, pending: PendingChange, pauseDurationSeconds: number) {
		const threshold = this.slowMergeNoRetryThreshold()
		const elapsedSeconds = this.currentIntegrationStartTimestamp > 0
			? (Date.now() - this.currentIntegrationStartTimestamp) / 1000
			: 0

		if (!Number.isFinite(threshold) || threshold <= 0 || elapsedSeconds < threshold) {
			this.block(this.createEdgeBlockageInfo(failure, pending), pauseDurationSeconds)
			return
		}

		const note = `RoboMerge will not retry this merge on its own. Once the conflict is resolved, hit Retry on the RoboMerge page.`
		failure.description = `${note}\n\n${failure.description}`
		if (failure.details) {
			failure.details = `${note}\n\n${failure.details}`
		}

		const reason = `merge took ${this.describeDuration(elapsedSeconds)} before failing`
		const blockageInfo = this.createEdgeBlockageInfo(failure, pending)
		blockageInfo.retryDisabledReason = reason
		this.edgeBotLogger.info(`Blocking ${this.fullName} with no retry: ${reason} (threshold ${threshold}s)`)
		this.block(blockageInfo)
	}

	/** Handle any failures after a successful integration, e.g. conflicts or submit errors */
	private async handlePostIntegrationFailure(failure: Failure, pending: PendingChange) {
		const logMessage = `Post-integration failure while integrating CL ${pending.change.cl} to ${this.branch.name}`

		if (pending.change.userRequest) {
			const owner = getIntegrationOwner(pending) || pending.change.author
			const shelfMsg = `${owner}, please merge this change by hand.\nMore info at ${this.sourceNode.getBotUrl()}\n\n` + failure.description
			pending.change.additionalDescriptionText = `#ROBOMERGE-CONFLICT from-shelf\n`
			await this.shelveChangelist(pending, {reason: shelfMsg})
			this.edgeBotLogger.info(`${logMessage}. Shelved CL ${pending.newCl} for ${owner} to resolve manually (from reconsider).`)
			return
		}

		this.edgeBotLogger.info(`${logMessage}. Reverting ${pending.newCl}.`)
		const edgeServerAddress = pending.change.edgeServerToHostShelf && pending.change.edgeServerToHostShelf.address
		await this.p4.revertAndDelete(coercePerforceWorkspace(pending.change.targetWorkspace)!.name, pending.newCl, edgeServerAddress)

		let pauseDurationSeconds = FAILED_CHANGELIST_PAUSE_TIMEOUT_SECONDS
		// if we have a target, make sure pause duration is at least 2x duration of failed integration
		if (this.currentIntegrationStartTimestamp > 0) {
			const integrationDurationSeconds = (Date.now() - this.currentIntegrationStartTimestamp) / 1000
			if (pauseDurationSeconds! < integrationDurationSeconds * 2) {
				this.logger.info(`Increasing initial pause duration, since failed integration took ${integrationDurationSeconds}s`)
				pauseDurationSeconds = integrationDurationSeconds * 2
			}
		}

		// pause this bot for a while or until manually unpaused
		this.blockAfterFailedMerge(failure, pending, pauseDurationSeconds)
	}

	performMerge(info: ChangeInfo, target: MergeAction, additionalDescription: string): Promise<EdgeIntegrationDetails> {
		// make sure we come back in here afterwords
		this._log_action(`Merging CL ${info.cl} via ${this.fullName} (${target.mergeMode})`)

		// build our change description
		let description = ''
		if (target.mergeMode === 'null') {
			description += '[NULL MERGE]\n'
		}

		// a resolver's shelf brings its own text for the merge (its description), in place of the source change's
		const sourceDescription = info.resolverShelf && info.resolverShelf.description || info.description

		// sanitise description for incognito mode
		if (this.incognitoMode) {
			for (const line of sourceDescription.split('\n')) {

				// strip non UE- Jira tags
				const jiraTagMatch = line.match(JIRA_REGEX)

				if (jiraTagMatch) {
					const ueJiras = Array.from(jiraTagMatch[1].matchAll(UE_JIRA_REGEX)).map(m => m[1])

					if (ueJiras.length > 0) {
						description += `#jira ${ueJiras.join(" ")}\n`
					}
				}
				else {
					description += line + "\n"
				}
			}
		}
		else {
			description += sourceDescription
		}
		description += '\n\n' // description has been trimmed

		// if the owner is specifically overridden (can be by reconsider, resolver or manual tag)
		let overriddenOwner = getIntegrationOwner(this.branch, info.branch, info.owner)

		if (overriddenOwner) {
			// Need to avoid swarm notifying same named groups
			if (overriddenOwner.startsWith('@')) {
				overriddenOwner = `@ ${overriddenOwner.substring(1)}`
			}
			else if (overriddenOwner.startsWith('<')) {
				const subteamMatch = overriddenOwner.match(/<!subteam\^\w+\|([^>]+)>/)
				if (subteamMatch) {
					overriddenOwner = `@ ${subteamMatch[1]}`
				}
			}
			description += `#ROBOMERGE-OWNER: ${overriddenOwner}\n`
		}

		// keep track of author in a tag in case transfering ownership of the changelist fails
		const authorTag = info.authorTag || info.author
		if (authorTag !== 'robomerge') {
			description += `#ROBOMERGE-AUTHOR: ${authorTag}\n`
		}

		if (this.isTerminal) {
			description += '#robomerge #ignore\n'
		}

		if (!this.incognitoMode) {
			if (info.overriddenCommand) {
				// probably no need to remove #s, but feels safer
				description += `#ROBOMERGE-COMMAND: ${info.overriddenCommand.replace(/#/g, '_')}\n`
			}
			if (info.macros.length > 0) {
				description += `#ROBOMERGE-COMMAND: ${info.macros.join(', ')}\n`	
			}
		}
		let source = info.source
		if (this.incognitoMode) {
			// e.g. #ROBOMERGE-SOURCE: CL 12740994 in //Depot/Release-1.0/... via CL 12741005 via CL 12741374
			// to 						CL 12740994 via CL 12741005 via CL 12741374
			const viaIndex = source.indexOf(' via ')
			source = 'CL ' + info.source_cl + (viaIndex === -1 ? '' : source.substring(viaIndex))
		}

		description += `#ROBOMERGE-SOURCE: ${source}\n`

		const srcName = this.sourceNode.branch.config.streamName || this.sourceNode.branch.name
		const dstName = this.branch.config.streamName || this.branch.name

		// Add Robomerge bot and version information 
		if (!this.incognitoMode) {
			description += `#ROBOMERGE-BOT: ${this.graphBotName} (${srcName} -> ${dstName}) (v${VersionReader.getShortVersion()})\n`
		} else {
			description += `#ROBOMERGE-BOT: (v${VersionReader.getShortVersion()})\n`
		}

		if (info.forceStompChanges) {
			description += `#ROBOMERGE-CONFLICT stomped\n`
		}
		else if (info.forceCreateAShelf) {
			description += `#ROBOMERGE-CONFLICT from-shelf\n`
		}
		else if (info.resolverShelf) {
			description += `#ROBOMERGE-CONFLICT resolved by ${info.resolverShelf.resolvedBy}\n`
		}

		if (target.flags.has('disregardexcludedauthors')) {
			description += '#ROBOMERGE[ALL]: #DISREGARDEXCLUDEDAUTHORS\n'
		}

		if (target.flags.has('disregardassetblock')) {
			description += '#ROBOMERGE[ALL]: #DISREGARDASSETBLOCK\n'
		}

		let flags = '' // not all flags propagate, build them piecemeal

		const thisBotMergeCommands = target.furtherMerges
			.filter(target => !target.otherBot)
			.map(target => (
				target.mergeMode === 'skip'   ? '-' :
				target.mergeMode === 'null'   ? '!' :
				target.mergeMode === 'manual' ? '~' : '') + target.branchName)

		if (flags || thisBotMergeCommands.length !== 0) {
			const botAliases = this.sourceNode.branchGraph.config.aliases
			const thisBotname = this.incognitoMode && botAliases.length > 0 ? botAliases[0] :
				this.graphBotName

			description += `#ROBOMERGE[${thisBotname}]: ${thisBotMergeCommands.join(' ')}${flags}\n`
		}

		for (const other of target.furtherMerges) {
			// slight hack here: mergemode is always normal and branchName is all the original commands/flags unaltered
			if (other.otherBot) {
				const otherPrefix = other.mergeMode === 'skip'   ? '-' :
				                    other.mergeMode === 'null'   ? '!' :
				                    other.mergeMode === 'manual' ? '~' : ''
				description += `#ROBOMERGE[${other.otherBot}]: ${otherPrefix}${other.branchName}\n`
			}
		}

		target.description = description + additionalDescription

		if (info.resolverShelf) {
			return this.integrateResolverShelf(info, target)
		}

		if (target.branch.config.streamServer != this.sourceBranch.config.streamServer) {
			return this.transfer(info, target)
		}
		else {
			// do the integration
			return this.integrate(info, target)
		}
	}

	// Runs fn once every earlier caller for this edge's client has finished. Ticks and queued
	// requests run in parallel, and p4 work on one client must never overlap.
	async withExclusiveClient<T>(fn: () => Promise<T>): Promise<T> {
		const key = this.clientName(this.p4)
		const previous = clientQueues.get(key) || Promise.resolve()
		const run = previous.then(fn)
		const tail = run.catch(() => {})
		clientQueues.set(key, tail)
		try {
			return await run
		}
		finally {
			if (clientQueues.get(key) === tail) {
				clientQueues.delete(key)
			}
		}
	}

	public resetIntegrationTimestamp() {
		this.currentIntegrationStartTimestamp = -1
	}

	public bypassGateWindow(sense: boolean) {
		this.gate.bypass = sense
		this.gate.persist()
	}

	pause(message: string, owner: string) {
		if (this.isManuallyPaused) {
			return
		}

		super.pause(message, owner)
		this.eventTriggers.reportPause({message, owner, 
			nodeOrEdgeName: this.displayName,
			sourceBranchUpperName: this.sourceBranch.upperName, 
			targetBranchUpperName: this.branch.upperName
		})
	}

	unpause(requester: string) {
		if (!this.isManuallyPaused) {
			return
		}

		super.unpause(requester)
		this.eventTriggers.reportUnpause({
			message: "",
			owner: requester, 
			nodeOrEdgeName: this.displayName,
			sourceBranchUpperName: this.sourceBranch.upperName, 
			targetBranchUpperName: this.branch.upperName
		})
	}

	queueUnblock() {
		this.sourceNode.queueEdgeUnblock(this.targetBranch.upperName)
	}

	// The edge's client name, before any edge-server suffix
	private clientName(p4: PerforceContext) {
		let workspaceName = this.options.workspaceNameOverride || ['ROBOMERGE', this.targetBranch.parent.botname, this.targetBranch.name].join('_');
		if (!this.options.workspaceNameOverride) {
			let fromName = `_FROM_${(this.targetBranch.parent == this.sourceBranch.parent ? '' : this.sourceBranch.parent.botname)}_${this.sourceBranch.name}`
			if (this.incognitoMode) {
				const hashCode = (s: string) => s.split('').reduce((a,b)=>{a=((a<<5)-a)+b.charCodeAt(0);return a&a},0)
				workspaceName += '_' + hashCode(fromName)
			}
			else {
				workspaceName += fromName
			}
		}
		const p4username = p4.username
		if (p4username !== 'robomerge') {
			workspaceName = [p4username!.toUpperCase(), process.platform.toUpperCase(), workspaceName].join('_')
		}
		return workspaceName.replace(/[\/\.-\s]/g, "_").replace(/_+/g,"_");
	}

	public async getWorkspace(edgeServer?: EdgeServer, p4? : PerforceContext) {

		p4 = p4 || this.p4
		const edgeServerAddress: string | undefined = edgeServer && edgeServer.address

		let workspaceName = this.clientName(p4)
		if (edgeServer) {
			workspaceName += '_' + edgeServer.id.toUpperCase()
		}

		const path = getRootDirectoryForBranch(workspaceName);

		// do we already have a workspace?
		const existingWorkspaceInfo = await p4.find_workspace_by_name(workspaceName, {edgeServerAddress, includeUnloaded: true})
		if (existingWorkspaceInfo.length > 0) {
			if (existingWorkspaceInfo[0].IsUnloaded) {
				await p4.reloadWorkspace(workspaceName, edgeServerAddress)
			}
			await p4util.cleanWorkspace(this.logger, p4, this.graphBotName, {name: workspaceName, directory: path}, this.targetBranch.rootPath, edgeServerAddress)
		}
		else {
			const params: any = {};
			if (this.targetBranch.stream) {
				params['Stream'] = this.targetBranch.stream;
			}
			else {
				params['View'] = [
					`${this.targetBranch.rootPath} //${workspaceName}/...`
				];
			}

			await p4.newGraphBotWorkspace(workspaceName, params, edgeServer);

			// if we're on linux, remove the directory whenever we create the workspace for the first time
			if (process.platform === "linux") {
				const dir = '/src/' + workspaceName;
				this.logger.info(`Cleaning ${dir}...`);

				// delete the directory contents (but not the directory)
				require('child_process').execSync(`rm -rf ${dir}/*`);
			}
			else {
				await p4.clean(workspaceName, edgeServer?.address);
			}
		}
		
		return workspaceName
	}

	// Which of these asset types actually map onto this edge's route? Preview integrate per type.
	async assetsWouldIntegrate(cl: number, exts: string[]): Promise<boolean> {
		// cross-server can't preview the target view; transfer() blocks on what actually lands
		if (this.targetBranch.config.streamServer !== this.sourceBranch.config.streamServer) {
			return false
		}

		const workspace = await this.getWorkspace()
		const branchSpecToTarget = this.sourceBranch.branchspec.get(this.targetBranch.upperName)
		// one at a time, so a failure can't release the client lock while another preview runs
		for (const ext of exts) {
			const source: IntegrationSource = {
				branchspec: branchSpecToTarget,
				changelist: cl,
				depot: this.sourceBranch.depot,
				path_from: this.sourceBranch.rootPath,
				stream: this.sourceBranch.stream
			}
			const target: IntegrationTarget = {
				depot: this.targetBranch.depot,
				path_to: this.targetBranch.rootPath + '.' + ext,
				stream: this.targetBranch.stream
			}
			const [mode, files] = await this.p4.integrate(workspace, source, target, {preview: true, maxFiles: 1})
			if (mode === 'integrated' && files.length > 0) {
				return true
			}
		}
		return false
	}

	private async SkipIntegration(pending: PendingChange, edgeServerAddress: string|undefined, msg: string, reason?: AlreadyIntegrated['reason'], targetServerP4?: PerforceContext) {
		const event: AlreadyIntegrated = {change: pending.change, action: pending.action, reason}
		this.sourceNode.onAlreadyIntegrated(event)

		// integration not necessary
		this.edgeBotLogger.info(msg)
		if (pending.newCl > 0) {
			// revert before delete: change -d refuses a CL with open files (the
			// 'redundant' backout-restore path can reach here with files still open).
			const p4 = targetServerP4 || this.p4
			await p4.revert(pending.change.targetWorkspace, pending.newCl, [], edgeServerAddress)
			await p4.deleteCl(pending.change.targetWorkspace, pending.newCl, edgeServerAddress)
		}
		return new EdgeIntegrationDetails('nothing to do', msg)
	}

	private async cleanupIntegrationCl(workspace: string | undefined, cl: number, edgeServerAddress?: string, p4?: PerforceContext) {
		if (!workspace || cl <= 0) {
			return
		}
		try {
			await (p4 || this.p4).revertAndDelete(workspace, cl, edgeServerAddress)
		}
		catch (err) {
			this.edgeBotLogger.printException(err, `Failed to clean up integration CL ${cl} after an error`)
		}
	}

	private async logPendingClDiagnostic(workspace: string | undefined, p4: PerforceContext, context: string) {
		if (!workspace) {
			return
		}
		try {
			const pending = await p4.get_pending_changes(workspace) as Change[]
			if (pending.length === 0) {
				this.edgeBotLogger.info(sanitizeError(`[integrate-diag] ${context}: no pending changelists on ${workspace}`))
				return
			}
			this.edgeBotLogger.warn(sanitizeError(`[integrate-diag] ${context}: ${pending.length} pending changelist(s) on ${workspace} (a stranded one wedges this edge):`))
			for (const cl of pending) {
				let openCount: number | string = '?'
				try {
					openCount = (await p4.opened(workspace, cl.change)).length
				}
				catch (openErr) {
					openCount = `unknown (${openErr})`
				}
				this.edgeBotLogger.warn(sanitizeError(`[integrate-diag]   CL ${cl.change}: ${openCount} open file(s)`))
			}
		}
		catch (err) {
			this.edgeBotLogger.printException(err, sanitizeError(`[integrate-diag] ${context}: failed to enumerate pending changelists on ${workspace}`))
		}
	}

	// Reclaim stranded pending changelists on this edge's client -- the cause of an
	// 'already integrated in pending changelist' collision. Revert+delete each (other
	// than our own current attempt CL, cleaned up separately) so the merge can re-run
	// cleanly next tick, and record each to the admin collision audit so the swallow is
	// visible and investigable. Best-effort; never throws.
	private async reclaimStrandedIntegrationCls(pending: PendingChange, edgeServerAddress?: string) {
		const workspace = pending.change.targetWorkspace
		if (!workspace) {
			return
		}
		let strandedCls: Change[] = []
		try {
			strandedCls = await this.p4.get_pending_changes(workspace, edgeServerAddress) as Change[]
		}
		catch (err) {
			this.edgeBotLogger.printException(err, sanitizeError(`Could not enumerate stranded changelists on ${workspace} while swallowing an integration collision`))
			return
		}
		for (const cl of strandedCls) {
			if (cl.change === pending.newCl) {
				continue // our own just-created attempt CL; cleaned up by the caller
			}
			let fileCount = -1
			try {
				fileCount = (await this.p4.opened(workspace, cl.change)).length
			}
			catch (openErr) { /* count is best-effort */ }

			let outcome: 'reclaimed-retry-pending' | 'reclaim-failed' = 'reclaimed-retry-pending'
			try {
				await this.p4.revertAndDelete(workspace, cl.change, edgeServerAddress)
				this.edgeBotLogger.warn(sanitizeError(`Reclaimed stranded CL ${cl.change} (${fileCount} open file(s)) that was wedging ${this.sourceBranch.name} -> ${this.targetBranch.name}; merge of CL ${pending.change.cl} will retry`))
			}
			catch (revertErr) {
				outcome = 'reclaim-failed'
				this.edgeBotLogger.printException(revertErr, sanitizeError(`Failed to reclaim stranded CL ${cl.change} on ${workspace}`))
			}

			recordIntegrationCollision({
				edge: `${this.sourceBranch.name} -> ${this.targetBranch.name}`,
				sourceCl: pending.change.cl,
				collidingCl: cl.change,
				fileCount,
				outcome,
				detail: ('' + (cl.desc || '')).split('\n')[0],
				swarmURL: this.p4.swarmURL,
			})
		}
	}

	private async integrate(info: ChangeInfo, target: MergeAction) : Promise<EdgeIntegrationDetails> {
		const to_integrate = info.cl
		this._log_action(`Integrating CL ${to_integrate} to ${this.targetBranch.name}`)

		// if required, add author review here so they're not in target.description, which is used for shelf description in case of conflict
		const desc = target.description! // target.description always ends in newline

		info.targetWorkspace = await this.getWorkspace(info.edgeServerToHostShelf)

		const edgeServerAddress = info.edgeServerToHostShelf && info.edgeServerToHostShelf.address

		// create a new CL
		const changenum = await this.p4.new_cl(info.targetWorkspace, desc, undefined, edgeServerAddress)

		try {
			// try to integrate
			const branchSpecToTarget = this.sourceBranch.branchspec.get(this.targetBranch.upperName)
			const source : IntegrationSource = {
				branchspec: branchSpecToTarget,
				changelist: to_integrate,
				depot: this.sourceBranch.depot,
				path_from: this.sourceBranch.rootPath,
				stream: this.sourceBranch.stream
			}
			const integTarget : IntegrationTarget = {
				depot: this.targetBranch.depot,
				path_to: this.targetBranch.rootPath,
				stream: this.targetBranch.stream
			}

			// We want to do a virtual merge unless the change is going to be (or could be
			// in userRequest/reconsider case) handed off to the user
			const doVirtualMerge =
				   info.forceStompChanges
				|| info.sendNoShelfNotification
			    || (!info.userRequest && !info.forceCreateAShelf && target.mergeMode !== 'manual')

			this.currentIntegrationStartTimestamp = Date.now()
			await this.p4.sync(info.targetWorkspace, this.targetBranch.rootPath + '#0', {edgeServerAddress})
			const [mode, results] = await this.p4.integrate(info.targetWorkspace, source, integTarget, {changelist: changenum, edgeServerAddress, virtual: doVirtualMerge, nullMerge: target.mergeMode === 'null'})

			const pending: PendingChange = {change: info, action: target, newCl: changenum}

			// note: treating 'integration_already_in_progress' as an error
			switch (mode) {
				case 'integrated':
					// resolve this CL
					return await this._resolveChangelist(pending)

				case 'already_integrated':
					return await this.SkipIntegration(
						pending,
						edgeServerAddress,
						`Change ${to_integrate} was not necessary in ${this.targetBranch.name}`,
						'already_integrated'
					)
				case 'no_files':
					return await this.SkipIntegration(
						pending,
						edgeServerAddress,
						`Change ${to_integrate} has no files in ${this.sourceBranch.name} that map to ${this.targetBranch.name}`,
						'no_files'
					)
			}

			// 'integration_already_in_progress': a prior integration is still OPEN in a
			// pending changelist on this client (a stranded CL) 
			// By default, swallow it: reclaim the stranded CL(s)
			// and retry next tick instead of blocking and paging people over a false
			// positive. Each swallow is recorded to the admin collision audit so it is
			// visible, never silent. Returning 'skipped' (not 'nothing to do') leaves
			// lastCl unadvanced, so the change re-integrates next tick rather than being
			// dropped. Kill switch: disableIntegrationCollisionSwallow reverts to blocking.
			if (mode === 'integration_already_in_progress') {
				if (!RoboArgs.disableIntegrationCollisionSwallow) {
					await this.reclaimStrandedIntegrationCls(pending, edgeServerAddress)
					// abandon our own (empty) attempt CL; the change re-integrates next tick
					await this.cleanupIntegrationCl(info.targetWorkspace, changenum, edgeServerAddress)
					return new EdgeIntegrationDetails('skipped')
				}
				// Swallow disabled: fall through to the block path below, but still capture
				// the stranded changelist so the (now user-facing) block is diagnosable.
				await this.logPendingClDiagnostic(info.targetWorkspace, this.p4,
					`integrate CL ${to_integrate} -> ${this.targetBranch.name} hit 'already integrated in pending changelist'`)
			}

			// A request already merged this CL, e.g. a resolver's shelf for a move p4 won't integrate
			if (this.blockageMerged && this.blockageMerged.cl === info.cl) {
				return await this.SkipIntegration(pending, edgeServerAddress,
					`CL ${info.cl} was already merged to ${this.targetBranch.name} by ${this.blockageMerged.by}`, 'already_integrated')
			}

			const errors = results as string[]
			const exclusiveFiles = await this.analyzeIntegrationError(errors)

			const description = errors.join('\n')
			let failure: Failure | null = null

			if (exclusiveFiles.length > 0) {
				// will need to store the exclusive file if we want to @ people in Slack
				const exclusiveLockUsers = Array.from(new Set(exclusiveFiles.map(exc => `${exc.user.toLowerCase()}`))).map(user => ({user, userEmail: this.p4.getEmail(user)}))
				failure = { kind: 'Exclusive check-out', description, additionalInfo: {exclusiveLockUsers,exclusiveFiles} }
			}
			else {
				failure  = { kind: 'Integration error', description }
			}

			// Revert attempt
			if (pending.newCl > 0) {
				await this.p4.revertAndDelete(info.targetWorkspace, pending.newCl, edgeServerAddress)
				pending.newCl = -1
			}
			
			if (!pending.change.userRequest) {
				// Pause Edge
				this.blockAfterFailedMerge(failure, pending, FAILED_CHANGELIST_PAUSE_TIMEOUT_SECONDS)
			}

			// Send to source node to facilitate notification handling
			if (await this.sourceNode.handleMergeFailure(failure, pending)) {
				this.gate.onBlockage()
			}
			return new EdgeIntegrationDetails('error', description)
		}
		catch (err) {
			this.edgeBotLogger.printException(err, sanitizeError(`Integration of CL ${to_integrate} to ${this.targetBranch.name} threw after opening CL ${changenum}; reverting so it cannot strand and wedge the edge`))
			await this.logPendingClDiagnostic(info.targetWorkspace, this.p4, `after integrate threw for CL ${to_integrate} -> ${this.targetBranch.name} (own CL ${changenum})`)
			await this.cleanupIntegrationCl(info.targetWorkspace, changenum, edgeServerAddress)
			throw err
		}
	}

	private async transfer(info: ChangeInfo, target: MergeAction) : Promise<EdgeIntegrationDetails> {
		const to_integrate = info.cl
		this._log_action(`Integrating CL ${to_integrate} to ${this.targetBranch.name}`)

		// if required, add author review here so they're not in target.description, which is used for shelf description in case of conflict
		const desc = target.description! // target.description always ends in newline

		const targetServerP4 = PerforceContext.getServerContext(this.logger, target.branch.config.streamServer)
		info.targetWorkspace = await this.getWorkspace(undefined, targetServerP4)

		// create a new CL
		const changenum = await targetServerP4.new_cl(info.targetWorkspace, desc)

		try {
			// try to integrate
			const branchSpecToTarget = this.sourceBranch.branchspec.get(this.targetBranch.upperName)
			const source : IntegrationSource = {
				branchspec: branchSpecToTarget,
				changelist: to_integrate,
				depot: this.sourceBranch.depot,
				path_from: this.sourceBranch.rootPath,
				stream: this.sourceBranch.stream
			}
			const integTarget : IntegrationTarget = {
				depot: this.targetBranch.depot,
				path_to: this.targetBranch.rootPath,
				stream: this.targetBranch.stream
			}

			this.currentIntegrationStartTimestamp = Date.now()
			await targetServerP4.sync(info.targetWorkspace, this.targetBranch.rootPath + '#0')
			const failures = await this.p4.transfer(targetServerP4, info.targetWorkspace, source, changenum, integTarget, info.forceCreateAShelf)

			const pending: PendingChange = {change: info, action: target, newCl: changenum}

			let description = failures.join('\n')
			let failure: Failure | null = null

			if (info.forceCreateAShelf) {
				// the user requested manual merge
				await this.shelveNotifyAndSkip(pending, {targetServerP4})
				
				return new EdgeIntegrationDetails('shelved', pending.newCl)			
			}
			else if (failures.length == 0) {
				// Nothing opened on the target: every file mapped outside the target view,
				// or every op was a no-op (e.g. a delete of a file not on the client)
				const opened = await targetServerP4.opened(info.targetWorkspace, changenum)
				if (opened.length === 0) {
					return await this.SkipIntegration(
						pending,
						undefined,
						`Change ${to_integrate} has no files in ${this.sourceBranch.name} that map to ${this.targetBranch.name}`,
						'no_files',
						targetServerP4
					)
				}

				// Submit-phase filter (e.g. all-or-nothing) for cross-server edges: describe the
				// source on this.p4, count opened on targetServerP4. There is no cross-server approval
				// workflow (that lives only in the same-server _resolveChangelist path), so an
				// 'approve' outcome degrades to a plain block here -- a human is still paged, they just
				// don't get the one-click Approve & Submit.
				const submitFilter = await this.evaluateSubmitPhaseFilter(pending, this.p4, targetServerP4)
				if (submitFilter && submitFilter.result !== 'allow') {
					if (submitFilter.result === 'skip') {
						return await this.SkipIntegration(pending, undefined,
							submitFilter.message || `Skipping ${to_integrate}: filtered by ${this.options.changelistFilter!.name}`,
							undefined, targetServerP4)
					}
					// 'block' or 'approve' -> block (revert first so the CL can't strand)
					await targetServerP4.revertAndDelete(info.targetWorkspace, changenum)
					pending.newCl = -1
					const filterFailure: Failure = { kind: 'Blocked',
						description: submitFilter.message || 'Change does not include all source files' }
					if (!info.userRequest) {
						this.blockAfterFailedMerge(filterFailure, pending, FAILED_CHANGELIST_PAUSE_TIMEOUT_SECONDS)
					}
					await this.sourceNode.handleMergeFailure(filterFailure, pending)
					return new EdgeIntegrationDetails('error', `${filterFailure.kind}: ${filterFailure.description}`)
				}

				// disallowed files: cross-server can't preview, so check what actually opened
				const blockType = this.sourceBranch.blockAssetTargets.get(this.targetBranch.upperName)
				const assetBlock = !!blockType && target.mergeMode === 'normal' && !target.flags.has('disregardassetblock')
					&& (blockType === 'all' || (info.userRequest && !info.forceStompChanges && !info.forceCreateAShelf))
				if (assetBlock && opened.some(f => /\.(uasset|umap)$/i.test(f.depotFile))) {
					await targetServerP4.revertAndDelete(info.targetWorkspace, changenum)
					pending.newCl = -1
					const assetFailure: Failure = {kind: 'Disallowed files', description: 'Changelist contains assets which are not allowed on this route'}
					if (!info.userRequest) {
						this.blockAfterFailedMerge(assetFailure, pending, FAILED_CHANGELIST_PAUSE_TIMEOUT_SECONDS)
					}
					await this.sourceNode.handleMergeFailure(assetFailure, pending)
					return new EdgeIntegrationDetails('error', `${assetFailure.kind}: ${assetFailure.description}`)
				}

				// Cross-server transfer edges deliberately skip the backout-stomp restore
				// pre-pass. There is no shared integration history across the server
				// boundary for the analysis to anchor to -- it can never locate the
				// original's integration on the target and would always block -- so a
				// backout transfers like any other change.
				const result = await this.submitChangelist(pending, 0, targetServerP4)
				if (result.result !== 'error') {
					return result
				}

				let details: string | undefined
				const match = result.message.match(/.*STDERR:([^]*)STDOUT:/)
				if (match)
				{
					details = match[1].trim()
				}

				failure = { kind: 'Commit failure', description: result.message, details }
				description = `${failure.kind}: ${failure.description}`
			}
			else {
				failure  = { kind: 'Transfer error', description }
			}

			// Revert attempt
			if (pending.newCl > 0) {
				await targetServerP4.revertAndDelete(info.targetWorkspace, pending.newCl)
				pending.newCl = -1
			}

			if (!pending.change.userRequest) {
				// Pause Edge
				this.blockAfterFailedMerge(failure, pending, FAILED_CHANGELIST_PAUSE_TIMEOUT_SECONDS)
			}

			// Send to source node to facilitate notification handling
			if (await this.sourceNode.handleMergeFailure(failure, pending)) {
				this.gate.onBlockage()
			}
			return new EdgeIntegrationDetails('error', description)
		}
		catch (err) {
			this.edgeBotLogger.printException(err, sanitizeError(`Transfer of CL ${to_integrate} to ${this.targetBranch.name} threw after opening CL ${changenum}; reverting so it cannot strand and wedge the edge`))
			await this.logPendingClDiagnostic(info.targetWorkspace, targetServerP4, `after transfer threw for CL ${to_integrate} -> ${this.targetBranch.name} (own CL ${changenum})`)
			await this.cleanupIntegrationCl(info.targetWorkspace, changenum, undefined, targetServerP4)
			throw err
		}
	}

	async revertPendingCLWithShelf(client: string, change: number, userContext: string) {
		this._log_action(` ${userContext} - Deleting shelf from and reverting ${change}`)
		try {
			this.edgeBotLogger.info(await this.p4.delete_shelved(client, change))
			await this.p4.revertAndDelete(client, change)
		}
		catch (err) {
			this.edgeBotLogger.printException(err, `${userContext} - Error reverting ${change}`)
		}
	}

	// Run the edge's submit-phase changelist filter (e.g. all-or-nothing), if any. Returns the
	// filter result, or null when there's no submit-phase filter or the outcome is already decided
	// (#filter_approved# from a pre-integration filter, or #approval_bypassed# from an approved
	// reconsider -- no point re-checking, and it saves the describe/opened round trips). Never
	// throws: a P4 error fails open (allow) so a transient blip can't wedge the edge -- we only
	// reach here after a successful integrate anyway. sourceP4/targetP4 differ only on cross-server
	// edges (source describe vs target opened).
	private async evaluateSubmitPhaseFilter(pending: PendingChange, sourceP4: PerforceContext, targetP4: PerforceContext): Promise<ChangelistFilterResult | null> {
		const cfg = this.options.changelistFilter
		if (!cfg?.name
			|| pending.action.flags.has('#filter_approved#')
			|| pending.action.flags.has('#approval_bypassed#')) {
			return null
		}
		const filter = changelistFilters.get(cfg.name)
		if (!filter?.submitPhase) {
			return null
		}
		try {
			return await filter.shouldFilterAtSubmit({
				sourceP4,
				targetP4,
				logger: this.edgeBotLogger,
				sourceCl: pending.change.cl,
				targetWorkspace: pending.change.targetWorkspace!,
				targetCl: pending.newCl,
				mode: cfg.mode,
				parameters: cfg.parameters,
				maxFiles: RoboArgs.maxStompFileCount
			})
		}
		catch (err) {
			this.edgeBotLogger.printException(err, sanitizeError(`Submit-phase filter '${cfg.name}' threw for CL ${pending.change.cl}; allowing`))
			return { result: 'allow' }
		}
	}

	// A merge conflict is about to block this change. If the edge also has a submit-phase filter
	// (e.g. all-or-nothing) that would still reject the change once the conflict is cleared, say so
	// now: otherwise whoever resolves it finds out only after a stomp/resolve that the filter routes
	// the merge to approval/block/skip anyway. No-op when there's no submit-phase filter or the merge
	// is complete ('allow'). evaluateSubmitPhaseFilter fails open, so this never throws.
	private async annotatePartialMergeConflict(failure: Failure, pending: PendingChange): Promise<void> {
		const cfg = this.options.changelistFilter
		if (!cfg?.name) {
			return
		}
		const submitFilter = await this.evaluateSubmitPhaseFilter(pending, this.p4, this.p4)
		if (!submitFilter || submitFilter.result === 'allow') {
			return
		}
		const routing = submitFilter.result === 'block' ? 'block the merge'
			: submitFilter.result === 'skip' ? 'skip the merge'
			: 'route the merge to approval'
		const reason = submitFilter.message ? ` (${submitFilter.message})` : ''
		const note = `Partial merge: the '${cfg.name}' filter will ${routing} even after this conflict is resolved${reason}. `
			+ `Resolving or stomping this conflict alone will not submit the change.`
		failure.description = `${note}\n\n${failure.description}`
		failure.details = failure.details ? `${note}\n\n${failure.details}` : note
	}

	// submit_shelf checked the blockage when it queued the request; check again once the request
	// holds this edge's client, as a request that ran first may have merged or moved it.
	private resolverShelfStale(info: ChangeInfo) {
		const blockage = this.pauseState.isBlocked() ? this.pauseState.blockagePauseInfo : undefined
		if (!blockage || blockage.change !== info.cl) {
			return `${this.targetBranch.name} is no longer blocked on CL ${info.cl}`
		}
		if (this.blockageMerged && this.blockageMerged.cl === info.cl) {
			return `CL ${info.cl} was already merged to ${this.targetBranch.name} by ${this.blockageMerged.by}`
		}
		return null
	}

	// submit_shelf: the resolver integrated the CL itself, so its shelf is the merge, taken as
	// presented: unshelved into this edge's own changelist, checked for what only RoboMerge knows,
	// then submitted as it is, with no resolve of RoboMerge's own (Perforce's refusal is the answer).
	private async integrateResolverShelf(info: ChangeInfo, target: MergeAction): Promise<EdgeIntegrationDetails> {
		this._log_action(`Taking shelf ${info.resolverShelf!.cl} as the merge of CL ${info.cl} to ${this.targetBranch.name}`)
		const stale = this.resolverShelfStale(info)
		if (stale) {
			return new EdgeIntegrationDetails('error', stale)
		}

		info.targetWorkspace = await this.getWorkspace()
		const changenum = await this.p4.new_cl(info.targetWorkspace, target.description!)
		try {
			const pending: PendingChange = {change: info, action: target, newCl: changenum}
			this.currentIntegrationStartTimestamp = Date.now()
			const refusal = await this.unshelveResolverShelf(pending)
			if (refusal) {
				// the edge stays blocked on the CL as it was, and its next retry starts clean
				await this.cleanupIntegrationCl(info.targetWorkspace, changenum)
				return new EdgeIntegrationDetails('error', refusal)
			}
			return await this._resolveChangelist(pending)
		}
		catch (err) {
			this.edgeBotLogger.printException(err, sanitizeError(`Taking shelf ${info.resolverShelf!.cl} for CL ${info.cl} to ${this.targetBranch.name} threw after opening CL ${changenum}; reverting`))
			await this.cleanupIntegrationCl(info.targetWorkspace, changenum)
			throw err
		}
	}

	// Unshelves the resolver's shelf into the edge's changelist and checks it integrates everything
	// p4 would (a preview integrate opens nothing more) and that every shelved file was opened.
	// Whether it's resolved and current against the target is Perforce's to say at submit.
	// Returns why not, or null. Never throws: a throw here would stop the whole bot.
	private async unshelveResolverShelf(pending: PendingChange): Promise<string | null> {
		const cl = pending.change.cl
		const shelfCl = pending.change.resolverShelf!.cl
		const workspace = pending.change.targetWorkspace!
		try {
			const shelf = await this.p4.describe(shelfCl, { summaryOnly: true, includeShelved: true })
			const shelfError = checkShelfDescription(shelf, shelfCl, this.targetBranch.rootPath)
			if (shelfError) {
				return shelfError
			}

			await this.p4.sync(workspace, this.targetBranch.rootPath + '#0')
			await this.p4.unshelve(workspace, shelfCl, pending.newCl)

			const source: IntegrationSource = {
				branchspec: this.sourceBranch.branchspec.get(this.targetBranch.upperName),
				changelist: cl,
				depot: this.sourceBranch.depot,
				path_from: this.sourceBranch.rootPath,
				stream: this.sourceBranch.stream
			}
			const integTarget: IntegrationTarget = {
				depot: this.targetBranch.depot,
				path_to: this.targetBranch.rootPath,
				stream: this.targetBranch.stream
			}
			// Every file open under the target root, not just the merge's: the preview below counts files open in
			// any changelist as integrated, so one left open by an earlier failure would pass for part of the shelf
			const opened = await this.p4.fstat(workspace, ['-Ro', this.targetBranch.rootPath]) as any[]
			const otherCls = new Set(opened.map(file => file.change).filter(change => Number(change) !== pending.newCl))
			if (otherCls.size > 0) {
				this.edgeBotLogger.warn(sanitizeError(`Could not check shelf ${shelfCl} against CL ${cl}: ${workspace} has files open in CL(s) ${[...otherCls].join(', ')}`))
				return `Could not check shelf ${shelfCl} against CL ${cl}: RoboMerge's workspace has files open in another changelist (see the RoboMerge log)`
			}

			const [mode, preview] = await this.p4.integrate(workspace, source, integTarget, { preview: true, pendingExpected: true })
			// 'split_move': p4 won't integrate a move/delete whose move/add is outside the target's view, and
			// only says so when nothing else in the CL is left to integrate. As when it drops one from a
			// CL with other files to merge, the shelf is taken as made.
			if (mode !== 'integrated' && mode !== 'integration_already_in_progress' && mode !== 'already_integrated' && mode !== 'no_files'
				&& mode !== 'split_move') {
				this.edgeBotLogger.warn(sanitizeError(`Could not check shelf ${shelfCl} against CL ${cl} (${mode}): ${listPaths(preview as string[])}`))
				return `Could not check shelf ${shelfCl} against CL ${cl} (see the RoboMerge log)`
			}
			const notIntegrated = mode === 'integrated' ? (preview as unknown as { depotFile: string }[]).map(file => file.depotFile) : []

			return checkUnshelvedShelf({ cl, shelfCl, notIntegrated, unshelvedCount: opened.length, shelvedCount: shelf.entries.length })
		}
		catch (err) {
			// the p4 error goes to the log, not the conflict status anyone who can see the branch reads
			this.edgeBotLogger.warn(sanitizeError(`Could not take shelf ${shelfCl} into CL ${pending.newCl}: ${err}`))
			return `Could not take shelf ${shelfCl} into the merge (see the RoboMerge log)`
		}
	}

	// Perforce's refusal of a resolver's shelf, naming the files behind it, from this edge's changelist before it's cleaned up
	private async resolverShelfRefusal(pending: PendingChange, output: string) {
		const workspace = coercePerforceWorkspace(pending.change.targetWorkspace)?.name
		let files = {}
		try {
			const opened = await this.p4.fstat(pending.change.targetWorkspace, ['-Ro', '-e', pending.newCl.toString(), this.targetBranch.rootPath]) as any[]
			const unresolved = await this.p4.fstat(pending.change.targetWorkspace, ['-Ro', '-Ru', '-e', pending.newCl.toString(), this.targetBranch.rootPath]) as any[]
			files = refusedFiles(opened, unresolved.map(file => file.depotFile as string))
		}
		catch (err) {
			this.edgeBotLogger.warn(sanitizeError(`Could not list the files behind the refusal of shelf ${pending.change.resolverShelf!.cl}: ${err}`))
		}
		return perforceRefusal(pending.change.resolverShelf!.cl, output, workspace, files)
	}

	// The number a changelist was submitted under, found by its original number, or 0 if it wasn't submitted
	private async submittedAs(changenum: number) {
		try {
			const change: any = await this.p4.describe(changenum, { summaryOnly: true, originalNumber: true })
			return change.status === 'submitted' ? Number(change.change) || 0 : 0
		}
		catch (err) {
			this.edgeBotLogger.warn(sanitizeError(`Could not look up changelist ${changenum} by its original number: ${err}`))
			return 0
		}
	}

	// The resolver's shelf is submitted now. Deleting another user's shelf needs admin, so a
	// failure is only logged.
	private async deleteResolverShelf(info: ChangeInfo, submittedCl: number) {
		const shelfCl = info.resolverShelf!.cl
		try {
			// A promoted shelf made in a workspace on an edge server can only be deleted on that edge.
			// RoboMerge uses its own workspace there: the owner's may be locked or tied to a host.
			const shelfClient = (await this.p4.getChange(shelfCl)).client as string
			const edgeServer = await this.p4.getWorkspaceEdgeServer(shelfClient)
			if (edgeServer) {
				await this.p4.delete_shelved(await this.getWorkspace(edgeServer), shelfCl, edgeServer.address)
			}
			else {
				await this.p4.delete_shelved(info.targetWorkspace, shelfCl)
			}
		}
		catch (err) {
			this.edgeBotLogger.warn(sanitizeError(`Submitted CL ${submittedCl}, but could not delete shelf ${shelfCl}: ${err}`))
		}
	}

	/**
	 * Perform a resolve of the change described by pending
	 * @param {PendingChange} pending Pending change to resolve and submit
	 * @param {number} [submitRetries = 3] number of times 'targetEdge.submitChangelist' can fail gracefully and come back to this method
	 */
	async _resolveChangelist(pending: PendingChange, submitRetries  = 3) : Promise<EdgeIntegrationDetails> {
		// do a resolve with P4
		this._log_action(`Resolving CL ${pending.change.cl} against ${this.targetBranch.name}`)

		const edgeServerAddress = pending.change.edgeServerToHostShelf && pending.change.edgeServerToHostShelf.address

		// A resolver's shelf is the resolution, submitted as handed over: no resolve of RoboMerge's own
		let result = pending.change.resolverShelf ? null : await this.p4.resolve(
			pending.change.targetWorkspace,
			pending.newCl,
			(pending.change.forceStompChanges || pending.action.mergeMode === 'manual') ? 'normal' : pending.action.mergeMode,
			false, // detail === 'quick',
			edgeServerAddress
		)

		if (result && pending.change.forceStompChanges && result.hasConflict()) {
			const additionalInfo: MergeConflictAdditionalInformation = {
				resolveResult: new ResolveResultAdditionalInfo(result),
				describeResult: await this.p4.describe(pending.newCl),
				client: pending.change.targetWorkspace
			}
			const verifyResult = await this.sourceNode._evaluateConflictForStomp(pending.newCl, this.targetBranch, additionalInfo)
			const operationResult = GetStompVerificationResult(verifyResult)
			if (!operationResult.success) {
				const failure: Failure = {
					kind: 'Integration error',
					description: operationResult.message
				}
				await this.sourceNode.handleMergeFailure(failure, pending, true)
				return new EdgeIntegrationDetails('error', `${failure.kind}: ${failure.description}`)
			}
			result = await this.p4.resolve(
				pending.change.targetWorkspace,
				pending.newCl,
				'clobber',
				false, // detail === 'quick',
				edgeServerAddress
			)
		}

		if (pending.action.mergeMode === 'manual' || pending.change.forceCreateAShelf) {
			// the user requested manual merge (~BranchName, #manual flag, or forceCreateAShelf)
			await this.shelveNotifyAndSkip(pending)
			
			return new EdgeIntegrationDetails('shelved', pending.newCl)
		}

		let failure: Failure | null = null
		if (result && result.hasConflict()) {
			failure = {
				kind: 'Merge conflict', description: result.getConflictsText(),
				additionalInfo: {
					resolveResult: new ResolveResultAdditionalInfo(result),
					describeResult: await this.p4.describe(pending.newCl),
					client: pending.change.targetWorkspace
				}
			}
			if (failure.additionalInfo.describeResult.entries.length > RoboArgs.maxStompFileCount) {
				failure.additionalInfo.limitedInfoMode = true
				failure.additionalInfo.describeResult = undefined
			}

			const conflicts = this.analyzeConflict(result.getConflicts())
			if (conflicts.length > 0) {
				failure.details = conflicts
					.map(({name, kind}) => `${name} (${kind} conflict)`)
					.join('\n')
			}

			// A 'Merge conflict' here can be a backout of a previously-stomped file:
			// the rewrite pass clears the conflict by reverting and re-opening at
			// Vb_pre, making the CL submittable. Fall through to the normal shelve
			// only when it doesn't apply ('proceed'/'failed').
			const restorePass = await applyBackoutStompRestore(this.backoutRestoreParams(pending))
			if (restorePass.outcome === 'redundant') {
				return await this.SkipIntegration(pending, edgeServerAddress,
					`Backout of CL ${pending.change.source_cl} already restored on ${this.targetBranch.name}; skipping redundant re-integration`)
			}
			if (restorePass.outcome === 'restored') {
				const submitResult = await this.submitChangelist(pending, submitRetries)
				if (submitResult.result !== 'error') {
					return submitResult
				}
				let details: string | undefined
				const match = submitResult.message.match(/.*STDERR:([^]*)STDOUT:/)
				if (match) {
					details = match[1].trim()
				}
				failure = { kind: 'Commit failure', description: submitResult.message, details }
			}
			else if (restorePass.outcome === 'failed') {
				// Rewrite threw mid-loop -> CL is half-rewritten. Revert and delete
				// rather than shelve a partial conflict; surface a 'Commit failure'.
				this.edgeBotLogger.printException(restorePass.error, `Backout restore: rewrite failed inside merge-conflict path for CL ${pending.newCl}; reverting`)
				try {
					await this.p4.revertAndDelete(coercePerforceWorkspace(pending.change.targetWorkspace)!.name, pending.newCl, edgeServerAddress)
					pending.newCl = -1
				}
				catch (revertErr) {
					this.edgeBotLogger.printException(revertErr, `Backout restore: revertAndDelete failed after 'failed' outcome on CL ${pending.newCl}`)
				}
				failure = {
					kind: 'Commit failure',
					description: `Backout-stomp restore failed: ${restorePass.error.message}`,
					details: restorePass.error.stack
				}
			}
		}
		else
		{
			if (this.options.integrationMethod === IntegrationMethod.SKIP_IF_UNCHANGED) {
				const opened = await this.p4.opened(pending.change.targetWorkspace, pending.newCl)

				const PARALLEL_CHECKS = 25
				let foundDiff = opened.some(x => x.action !== 'edit' && x.action !== 'integrate')
				if (!foundDiff) {
					let checkFailed = false
					const checkUnchanged = async (startIndex: number) => {
						try {
							for (let i=startIndex; i < opened.length && !foundDiff && !checkFailed; i += PARALLEL_CHECKS) {
								if (await this.p4.hasDiff(pending.change.targetWorkspace, opened[i].depotFile)) {
									foundDiff = true
								}
								else if (!foundDiff) { // abort if another parallel check found a diff to avoid unnecessary work
									const fstat = (await this.p4.fstat(pending.change.targetWorkspace, opened[i].depotFile, {quiet: true}))[0]
									if (fstat.headType != fstat.type) {
										foundDiff = true
									}
								}
							}
						}
						catch (err) {
							// stop the other checks early; the error is rethrown once they have
							checkFailed = true
							throw err
						}
					}
					// the caller reverts this CL on error, so every check must have stopped first
					await allSettledOrThrow(Array.from(Array(PARALLEL_CHECKS).keys()).map(n => checkUnchanged(n)))
				}
				
				if (!foundDiff) {
					// SkipIntegration reverts the CL's open files before deleting it.
					return await this.SkipIntegration(
						pending,
						edgeServerAddress,
						`Skipping ${pending.change.cl} as all files are unchanged.`
					)
				}
			}

			const submitFilter = await this.evaluateSubmitPhaseFilter(pending, this.p4, this.p4)
			if (submitFilter) {
				switch (submitFilter.result) {
					case 'allow':
						pending.action.flags.add('#filter_approved#')
						break
					case 'approve':
						// leave flags untouched; the approval gate below handles it
						break
					case 'block':
						pending.action.flags.add('#filter_blocked#')
						if (submitFilter.message) {
							pending.action.flags.add(`#filter_reason_${submitFilter.message}`)
						}
						break
					case 'skip':
						return await this.SkipIntegration(pending, edgeServerAddress,
							submitFilter.message || `Skipping ${pending.change.cl}: filtered by ${this.options.changelistFilter!.name}`)
				}
			}

			if (this.options.approval && !pending.action.flags.has('#filter_approved#') && !pending.action.flags.has('#approval_bypassed#')) {
				const approval = this.options.approval

				// shelve
				await this.shelveChangelist(pending, {forApproval: true})
	
				// still notify as a 'failure' to trigger normal blockage mechanism
				failure = { kind: 'Approval required', description: approval.description }
	
				if (pending.change.userRequest || approval.block === false) {
					this.sourceNode.reportApprovalRequired(approval, pending) 
				}
				else {
					// pause this bot
					this.block(this.createEdgeBlockageInfo(failure, pending))
					this.sourceNode.findOrCreateBlockage(failure, pending,
						`Integration of CL#${pending.change.cl} to ${pending.action.branch.name} needs approval: ${approval.description}`,
						{
							settings: approval,
							shelfCl: pending.newCl
						});
				}
				return new EdgeIntegrationDetails('shelved', pending.newCl)
			}
			else if (pending.action.flags.has('#filter_blocked#')) {

				const blockedMessage = [...pending.action.flags].filter(flag => flag.startsWith('#filter_reason_')).map(flag => flag.slice('#filter_reason_'.length))?.[0]
										|| "Blocked by filter" 

				// still notify as a 'failure' to trigger normal blockage mechanism
				failure = { kind: 'Blocked', description: blockedMessage, details: blockedMessage }
			}
			else {
				// Backout-stomp restore pre-pass: rewrite each stomped file back to
				// its pre-stomp content before submit. See applyBackoutStompRestore
				// for the failed/redundant outcomes handled below. Not over a resolver's
				// shelf: its content is the resolution.
				const restorePass = pending.change.resolverShelf ? { outcome: 'proceed' as const }
					: await applyBackoutStompRestore(this.backoutRestoreParams(pending))
				if (restorePass.outcome === 'redundant') {
					return await this.SkipIntegration(pending, edgeServerAddress,
						`Backout of CL ${pending.change.source_cl} already restored on ${this.targetBranch.name}; skipping redundant re-integration`)
				}
				if (restorePass.outcome === 'failed') {
					// CL may be half-rewritten; revert now so handlePostIntegrationFailure
					// doesn't shelve partial content on a userRequest reconsider.
					try {
						await this.p4.revertAndDelete(coercePerforceWorkspace(pending.change.targetWorkspace)!.name, pending.newCl, edgeServerAddress)
						pending.newCl = -1
					}
					catch (revertErr) {
						this.edgeBotLogger.printException(revertErr, `Backout restore: revertAndDelete failed after 'failed' outcome on CL ${pending.newCl}`)
					}
					failure = {
						kind: 'Commit failure',
						description: `Backout-stomp restore failed: ${restorePass.error.message}`,
						details: restorePass.error.stack
					}
				}
				else {
					// no conflicts, try to submit
					const result = await this.submitChangelist(pending, submitRetries)
					if (result.result !== 'error') {
						return result
					}

					let details: string | undefined
					const match = result.message.match(/.*STDERR:([^]*)STDOUT:/)
					if (match)
					{
						details = match[1].trim()
					}

					failure = { kind: 'Commit failure', description: result.message, details }
				}
			}
		}

		// A surviving merge conflict is about to notify. If the edge's submit-phase filter
		// (e.g. all-or-nothing) will still reject this change once the conflict is cleared,
		// annotate the failure now so the human doesn't resolve/stomp only to hit the filter.
		if (failure && failure.kind === 'Merge conflict') {
			await this.annotatePartialMergeConflict(failure, pending)
		}

		// A shelf submit that failed after applying the shelf (e.g. the submit itself) is not
		// shelved for anyone: revert, so the edge stays blocked on the CL and retries clean
		if (failure && pending.change.resolverShelf) {
			if (pending.newCl > 0) {
				await this.cleanupIntegrationCl(pending.change.targetWorkspace, pending.newCl, edgeServerAddress)
				pending.newCl = -1
			}
			// a refused submit already says what refused it (Perforce)
			return new EdgeIntegrationDetails('error', failure.kind === 'Commit failure' && failure.description.startsWith('Perforce ')
				? failure.description : `${failure.kind}: ${failure.description}`)
		}

		// no failure set means the change needs approval
		if (failure && failure.kind !== 'Approval required') {
			// If pending.newCl is -1, the failure path already reverted the CL
			// (e.g. backout-stomp restore 'failed' outcome). Skip the post-
			// integration handler so it doesn't try to shelve or delete a CL
			// that no longer exists. The blockage/notification path still runs.
			if (pending.newCl > 0) {
				await this.handlePostIntegrationFailure(failure, pending)
			}
			else {
				// Pre-reverted path still needs to pause the edge so the
				// failure isn't silently swallowed.
				this.blockAfterFailedMerge(failure, pending, FAILED_CHANGELIST_PAUSE_TIMEOUT_SECONDS)
			}
			await this.sourceNode.handleMergeFailure(failure, pending, true)
		}

		// For user-initiated reconsiders, handlePostIntegrationFailure creates a shelf
		// which is the desired outcome and not an 'error.
		if (failure && pending.change.userRequest && pending.newCl > 0) {
			return new EdgeIntegrationDetails('shelved', pending.newCl)
		}

		return new EdgeIntegrationDetails('error', `${failure.kind}: ${failure.description}`)
	}

	/**
	 * Attempt to submit changelist as described by incoming PendingChange.
	 * @param pending Change to submit
	 * @param {Number} [resolveRetries=3] Number of times to catch non-fatal errors and attempt the resolve -> submit chain again.
	 * @todo In a perfect world, parameter 'resolveRetries' wouldn't exist and an orchastration method would handle this in a loop.
	 */
	async submitChangelist(pending: PendingChange, resolveRetries = 3, targetServerP4?: PerforceContext): Promise<EdgeIntegrationDetails> {
		const info = pending.change
		const target = pending.action
		const changenum = pending.newCl
		const edgeServerAddress = pending.change.edgeServerToHostShelf && pending.change.edgeServerToHostShelf.address

		const p4 = targetServerP4 || this.p4

		// try to submit
		this._log_action(`Submitting CL ${changenum} by ${info.author}`)
		// A resolver's shelf goes in as it is: if the target moved on, Perforce's refusal is reported, not resolved again
		const result = await p4.submit(
			pending.change.targetWorkspace,
			changenum,
			edgeServerAddress,
			info.resolverShelf ? { reportConflicts: true } : undefined)

		if (typeof result === "string") {
			// an error occurred while submitting
			return new EdgeIntegrationDetails('error', info.resolverShelf ? await this.resolverShelfRefusal(pending, result) : result);
		}
		// 0 for a shelf: the changelist is gone, which after a dropped connection usually means the submit went in
		const finalCl = result === 0 && info.resolverShelf ? await this.submittedAs(changenum) : result;
		if (finalCl === 0 && info.resolverShelf) {
			return new EdgeIntegrationDetails('error', `Perforce did not submit shelf CL ${info.resolverShelf.cl}: changelist ${changenum} has nothing to submit or no longer exists (see the RoboMerge log)`)
		}
		if (finalCl === 0) {
			if (resolveRetries >= 1) {
				// we need to resolve again
				this.edgeBotLogger.info(`Detected concurrent changes. Re-resolving CL ${changenum}`)
				return await this._resolveChangelist(pending, --resolveRetries)
			}
			else {
				const msg = `Hit maximum number of retries when trying to submit changelists for pending change ${pending.change.cl}`
				this.edgeBotLogger.warn(msg)
				return new EdgeIntegrationDetails('error', msg)
			}
		}

		this.eventTriggers.reportCommit({change: info, action: target, newCl: finalCl})

		const integrationDurationSeconds = Math.round((Date.now() - this.currentIntegrationStartTimestamp) / 1000);
		this.edgeBotLogger.info(`Integration time: ${integrationDurationSeconds}s`)
		this.resetIntegrationTimestamp()

		// log that this was done
		this.edgeBotLogger.info(`Submitted CL ${finalCl} to ${this.targetBranch.name}`);

		if (info.resolverShelf) {
			await this.deleteResolverShelf(info, finalCl)
		}

		// A request (e.g. stomp, approve) merged the CL we're blocked on. The edge stays blocked until
		// the target node parses the merge; until then a late stomp or approve is refused.
		if (this.pauseState.isBlocked() && this.pauseState.blockagePauseInfo!.change === info.cl) {
			this.blockageMerged = {cl: info.cl, by: getIntegrationOwner(pending) || info.author}
		}

		if (pending.backoutRestoreApplied) {
			recordBackoutRestoreDecision({
				target: this.targetBranch.name,
				sourceCl: info.cl,
				newCl: finalCl,
				outcome: 'restored',
				fileCount: pending.backoutRestoreFileCount ?? 0,
				swarmURL: this.p4.swarmURL,
			})
		}

		if (info.author != 'robomerge') {
			// change owner, so users can edit change descriptions later for reconsideration
			this.edgeBotLogger.info(`Setting owner of CL ${finalCl} to author of change: ${info.author}`);
			try {
				await p4.editOwner(info.targetWorkspace, finalCl, info.author, {changeSubmitted: true, edgeServerAddress})
			}
			catch (reason) {
				let errPreface = 'Error changing owner'
				let exception = reason

				if (isExecP4Error(reason)) {
					const [err, output] = reason
					exception = err

					const userNonexistenceMatches = output.match(/User (.+) doesn't exist/)
					if (userNonexistenceMatches) {
						let msg = `Couldn't change changelist owner for change ${finalCl}: Perforce reports user ${userNonexistenceMatches[0]} doesn't exist`
						this.edgeBotLogger.warn(msg + `:\n${output}`)
						msg += `. User will *remain* as Robomerge:\n\`\`\`${output}\`\`\``
						if (!this.targetBranch.config.postMessagesToAdditionalChannelOnly) {
							postMessageToChannel(msg, this.sourceNode.branchGraph.config.slackChannel, SlackMessageStyles.WARNING)
						}
						if (this.targetBranch.config.additionalSlackChannelForBlockages) {
							postMessageToChannel(msg, this.targetBranch.config.additionalSlackChannelForBlockages, SlackMessageStyles.WARNING)
						}
						return new EdgeIntegrationDetails('ok', finalCl)
					}
					else if (output.match(/You don't have permission for this operation/)) {
						errPreface += ' (This error is expected in non-prod instances.)'
					}
				} 

				this.edgeBotLogger.printException(exception, errPreface);
			}
		}
		return new EdgeIntegrationDetails('ok', finalCl)
	}

	// Build the params backout-restore.ts needs from this edge. targetServerP4
	// routes target ops cross-server; undefined means same-server.
	private backoutRestoreParams(pending: PendingChange, targetServerP4?: PerforceContext): BackoutRestoreParams {
		return {
			pending,
			p4Source: this.p4,
			p4Target: targetServerP4 || this.p4,
			srcRoot: this.sourceBranch.rootPath,
			tgtRoot: this.targetBranch.rootPath,
			tgtName: this.targetBranch.name,
			enabled: !RoboArgs.stompBackoutRestoreGloballyDisabled,
			maxFiles: RoboArgs.stompBackoutRestoreMaxFiles,
			logger: this.edgeBotLogger,
			knownStreamRoots: this.sourceNode.branchGraph.branches.map(b => b.rootPath).filter(r => !!r),
		}
	}

	private async shelveChangelist(pending: PendingChange, shelveOpts?: {forApproval?: boolean, reason?: string, targetServerP4?: PerforceContext}) {

		const forApproval: boolean = shelveOpts?.forApproval || false
		const reason: string | undefined = shelveOpts?.reason
		const p4 = shelveOpts?.targetServerP4 || this.p4

		const changenum = pending.newCl
		const owner = getIntegrationOwner(pending) || pending.change.author
		this._log_action(`Shelving CL ${changenum} (change owned by ${owner})`)

		// make final edits to the desc
		let final_desc = ""
		if (reason) {
			final_desc += `\n${reason}\n`
		}
		final_desc += pending.action.description

		if (pending.change.additionalDescriptionText) {
			final_desc += pending.change.additionalDescriptionText
		}

		const edgeServerAddress = pending.change.edgeServerToHostShelf && pending.change.edgeServerToHostShelf.address
		const destRoboWorkspace = pending.change.targetWorkspace

		// abort shelve if this is a buildmachine / robomerge change (unless we are forcing the shelf)
		let failed = false
		if (isUserAKnownBot(owner) && !pending.change.forceCreateAShelf && !forApproval) {
			// revert the changes locally
			this._log_action(`Reverting shelf due to '${owner}' being a known bot`)
			await p4.revert(destRoboWorkspace, changenum, undefined, edgeServerAddress)
			failed = true
		}
		else {
			// edit the CL description
			await p4.editDescription(destRoboWorkspace, changenum, final_desc, edgeServerAddress)

			// shelve the files as we see them (should trigger a codereview email)
			if (!await p4.shelve(destRoboWorkspace, changenum, edgeServerAddress)) {
				failed = true
			}
		}

		if (failed && !forApproval) {
			// abort abort!
			// delete the cl
			this._log_action(`Deleting CL ${changenum}`)
			await p4.deleteCl(destRoboWorkspace, changenum, edgeServerAddress)

			pending.newCl = -1

			// Shelve & Skip sends its own failure notification (notifyShelveAndSkipFailed), so skip
			// the generic shelve-failure email in that mode to avoid a duplicate.
			if (!pending.change.skipAfterShelf) {
				const subject = `Error merging ${pending.change.source_cl} to ${this.targetBranch.name}`
				const message = `Robomerge could not create a shelf for source CL ${pending.change.source_cl} (${this.fullName}).`
				await this.sourceNode.notifyUser({
					who: owner,
					cl: pending.change.source_cl,
					subject,
					slackText: message,
					slackStyle: SlackMessageStyles.DANGER,
					emailIntro: ERROR_EMAIL_INTRO,
					emailBody: message,
					details: final_desc
				})
			}
			return
		}

		// revert the changes locally
		this._log_action(`Reverting CL ${changenum} locally. (conflict owner: ${owner})`)
		await p4.revert(destRoboWorkspace, changenum, [], edgeServerAddress)

		// figure out what workspace to put it in
		const branch_stream = this.targetBranch.stream ? this.targetBranch.stream.toLowerCase() : undefined
		let targetWorkspace: string | undefined = undefined
		// Check for specified workspace from createShelf operation
		if (pending.change.targetWorkspaceForShelf) {
			targetWorkspace = pending.change.targetWorkspaceForShelf
		}
		// Find a suitable workspace from one of the owner's workspaces
		else if (!forApproval) {
			// use p4.find_workspaces to find a workspace (owned by the user) for this change if this is a stream branch
			const targetWorkspaceDef = await p4util.chooseBestWorkspaceForUser(p4, owner, branch_stream)
			if (targetWorkspaceDef) {
				targetWorkspace = targetWorkspaceDef.client
				pending.change.targetWorkspaceStream = targetWorkspaceDef.Stream
				if (targetWorkspaceDef.Stream && targetWorkspaceDef.Stream.toLowerCase() != branch_stream) {
					this.edgeBotLogger.info(`Chose workspace ${targetWorkspace} (${targetWorkspaceDef.Stream}) as a partial match for ${branch_stream}`)
				}
				else {
					this.edgeBotLogger.info(`Chose workspace ${targetWorkspace}`)
				}
			}
			else {
				targetWorkspace = undefined
				this.edgeBotLogger.error(`Unable to find workspace for ${branch_stream}`)
			}
			pending.change.targetWorkspaceForShelf = targetWorkspace
		}

		// log if we couldn't find a workspace
		const opts: EditChangeOpts = {edgeServerAddress}

		if (targetWorkspace) {
			this.edgeBotLogger.info(`Moving CL ${changenum} to workspace '${targetWorkspace}'`)
			opts.newWorkspace = targetWorkspace
		}
		else if (!forApproval) {
			this.edgeBotLogger.warn(`Unable to find appropriate workspace for ${owner} ` + (branch_stream || this.targetBranch.name))
		}

		// edit the owner to the author so they can resolve and submit themselves
		let shelfOwner = forApproval ? pending.change.author : owner
		await p4.editOwner(destRoboWorkspace, changenum, shelfOwner, opts)
	}

	onGlobalChange(info: ChangeInfo) {
		if (info.branch !== this.targetBranch) {
			return; // only be concerned with our target branch
		}

		if (this.pauseState.isBlocked()) {
			// see if this change matches our stop CL
			if (info.source_cl === this.pauseState.blockagePauseInfo!.sourceCl) {
				this.edgeBotLogger.info(`Queueing unblock due to finding CL ${info.source_cl} merged to ${info.branch.name} in CL ${info.cl}`)
				this.queueUnblock()
			}
		}
	}

	setActivity(func?: string) {
		if (func) {
			if (this.isActive) {
				console.log(`Bot already doing ${this.activity}, but told to ${func}`)
			}
			this.activity = func
			++this.activeCount
		}
		else {
			if (this.activeCount < 0) {
				throw new Error('wtf')
			}
			else if (this.activeCount === 1) {
				this.activity = ''
			}
			--this.activeCount			
		}
	}

	createStatus() {
		const status: Partial<EdgeStatusFields> = {}

		status.name = this.fullName
		status.display_name = this.displayName

		status.target = this.targetBranch.name
		if (this.targetBranch.stream) {
			status.targetStream = this.targetBranch.stream
		}

		status.rootPath = this.targetBranch.rootPath

		status.last_cl = this.lastCl
		status.serverID = this.p4.serverID
		status.swarmURL = this.p4.swarmURL
		
		status.is_active = this.isActive
		status.is_available = this.isAvailable
		status.is_blocked = this.isBlocked
		status.is_paused = this.isManuallyPaused

		this.gate.applyStatus(status)

		if (this.sourceNode.isInCatchupMode) {
			// In catch-up mode we have two useful signals depending on phase:
			//  - if the edge has been integrating recently (lastTickIntegrationCount > 0),
			//    show that count with "K+" — the operator sees concrete forward progress
			//    on each refresh.
			//  - otherwise (NodeBot still warming up below this edge, or first tick of
			//    catch-up), fall back to the depot-head gap with "<= N" as an honest
			//    upper bound that decreases as the edge eventually advances.
			const lastBatch = this.lastTickIntegrationCount
			if (lastBatch > 0) {
				status.num_changes_remaining = lastBatch
				status.num_changes_remaining_bound = 'lower'
			}
			else {
				const depotHeadCl = this.sourceNode.depotHeadCl
				if (depotHeadCl !== null) {
					const gap = depotHeadCl - this.lastCl
					if (gap > 0) {
						status.num_changes_remaining = gap
						status.num_changes_remaining_bound = 'upper'
					}
				}
			}
		}

		if (this.lastBlockage > 0) {
			status.lastBlockage = this.lastBlockage
		}

		if (status.is_active)
		{
			status.status_msg = this.lastAction
			status.status_since = this.actionStart.toISOString()
		}

		if (!this.pauseState.isAvailable()) {
			this.pauseState.applyStatus(status)
		}

		if (this.options.resolver) {
			status.resolver = this.options.resolver
		}
		status.disallowSkip = this.options.disallowSkip
		status.incognitoMode = this.options.incognitoMode
		status.excludeAuthors = this.options.excludeAuthors
		status.excludeDescriptions = this.options.excludeDescriptions

		return status as EdgeStatusFields
	}

	public forceSetLastClWithContext(value: number, culprit: string, reason: string, unblock?: boolean, isSkip?: boolean, skipReasonCode?: string) {
		const prevValue = this._forceSetLastCl_NoReset(value)

		if (unblock) {
			this.unblock(`Also unblocking when skipping to cl ${value}`)
		}

		// trigger events
		this.sourceNode.onForcedLastCl(this.displayName, this.targetBranch.upperName, value, prevValue, culprit, reason, isSkip, skipReasonCode)

		return prevValue
	}

	// Shelf pipeline tail: create the shelf, perform the gated Shelve & Skip, then best-effort
	// notify. A shelve exception or a notification failure must not skip on a failed shelf or halt
	// the bot.
	private async shelveNotifyAndSkip(pending: PendingChange, shelveOpts?: {targetServerP4?: PerforceContext}) {
		if (pending.change.skipAfterShelf) {
			try {
				await this.shelveChangelist(pending, shelveOpts)
			}
			catch (err) {
				this.edgeBotLogger.printException(err, `Shelve & Skip: shelve threw for CL ${pending.change.source_cl}; leaving edge blocked`)
				// The shelf may have been created before the throw; best-effort clean it up so no
				// orphaned shelved CL is left behind.
				const orphanCl = pending.newCl
				if (orphanCl > 0) {
					const p4 = shelveOpts?.targetServerP4 || this.p4
					const edgeServer = pending.change.edgeServerToHostShelf && pending.change.edgeServerToHostShelf.address
					try {
						await p4.delete_shelved(pending.change.targetWorkspace, orphanCl)
						await p4.revertAndDelete(coercePerforceWorkspace(pending.change.targetWorkspace)!.name, orphanCl, edgeServer)
					}
					catch (cleanupErr) {
						this.edgeBotLogger.printException(cleanupErr, `Shelve & Skip: failed to clean up orphaned shelf CL ${orphanCl}`)
					}
				}
				pending.newCl = -1
			}
		}
		else {
			await this.shelveChangelist(pending, shelveOpts)
		}

		// Skip before notifying so a notification failure cannot prevent it; no-op for non-skip
		// changes. performSkipAfterShelf notifies the requester when the shelve failed.
		await this.performSkipAfterShelf(pending)

		const shelveAndSkipFailed = pending.change.skipAfterShelf && pending.newCl <= 0
		if (!pending.change.sendNoShelfNotification && !shelveAndSkipFailed) {
			try {
				await this.sourceNode.notifyShelfRequester(pending)
			}
			catch (err) {
				this.edgeBotLogger.printException(err, `Failed to notify shelf requester for CL ${pending.change.source_cl}`)
			}
		}
	}

	// 'Shelve & Skip' follow-through. Called immediately after a shelf has been created for a
	// change tagged with skipAfterShelf. The skip is performed here (and ONLY here) so that it
	// is gated on real shelve success: if shelving failed (newCl <= 0) we leave the edge blocked
	// and notify the user instead of skipping. On success we perform exactly the same operation
	// as a standalone skip: advance lastCl past the conflicting CL and unblock the edge.
	private async performSkipAfterShelf(pending: PendingChange) {
		if (!pending.change.skipAfterShelf) {
			return
		}

		if (pending.newCl <= 0) {
			this.edgeBotLogger.warn(`'Shelve & Skip' for CL ${pending.change.cl} -> ${this.targetBranch.name}: shelf creation failed, NOT skipping; edge stays blocked.`)
			try {
				await this.sourceNode.notifyShelveAndSkipFailed(pending)
			}
			catch (err) {
				this.edgeBotLogger.printException(err, `Failed to notify Shelve & Skip failure for CL ${pending.change.source_cl}`)
			}
			return
		}

		const owner = getIntegrationOwner(pending) || pending.change.author
		const reason = `Shelve & Skip: shelf CL ${pending.newCl} created, skipping at user request`
		this.edgeBotLogger.info(`'Shelve & Skip' for CL ${pending.change.cl} -> ${this.targetBranch.name}: shelf CL ${pending.newCl} created, skipping and unblocking.`)
		this.forceSetLastClWithContext(pending.change.cl, owner, reason, true, true)
	}

	setGateCl(value: number, culprit: string, reason: string) {
		return this.gate.setGateCl(value, culprit, reason)
	}

	async setTemporaryGate(value: number, culprit: string, reason: string): Promise<number | null> {
		const prevCl = this.gate.getTemporaryGateCl()
		const newGate = await this.gate.setTemporaryGate(value, culprit, reason)
		// Only notify Slack when the gate CL actually moved. A reason-only edit still
		// updates the saved reason (for the tooltip) and is logged by setTemporaryGate.
		if (newGate && prevCl !== value) {
			this.eventTriggers.reportTemporaryGate({
				action: prevCl === null ? 'created' : 'moved',
				cl: value,
				previousCl: prevCl === null ? undefined : prevCl,
				owner: culprit,
				reason,
				nodeOrEdgeName: this.displayName,
				sourceBranchUpperName: this.sourceBranch.upperName,
				targetBranchUpperName: this.branch.upperName
			})
		}
		return prevCl
	}

	clearTemporaryGate(culprit: string, reason: string): void {
		const cl = this.gate.getTemporaryGateCl()
		if (cl) {
			this.gate.clearTemporaryGate(culprit, reason)
			this.eventTriggers.reportTemporaryGate({
				action: 'removed',
				cl,
				owner: culprit,
				reason,
				nodeOrEdgeName: this.displayName,
				sourceBranchUpperName: this.sourceBranch.upperName,
				targetBranchUpperName: this.branch.upperName
			})
		}
	}

	reconsider(instigator: string, changeCl: number, additionalArgs?: Partial<ReconsiderArgs>) {
		this.sourceNode.reconsider(instigator, changeCl, {targetBranchName: this.targetBranch.name, ...(additionalArgs || {})})
	}

	acknowledgeConflict(acknowledger: string, changeCl: number, pauseState: PauseState, blockageInfo: BlockagePauseInfo) {
		return this.sourceNode.acknowledgeConflict(acknowledger, changeCl, pauseState, blockageInfo, this.targetBranch)
	}

	unacknowledgeConflict(changeCl: number, pauseState: PauseState, blockageInfo: BlockagePauseInfo) {
		return this.sourceNode.unacknowledgeConflict(changeCl, pauseState, blockageInfo, this.targetBranch)
	}
}

abstract class EdgeBotEntryPoints implements IPCControls {
	createStatus!: EdgeBotImpl["createStatus"]
	block!: EdgeBotImpl["block"]
	unblock!: EdgeBotImpl["unblock"]
	pause!: EdgeBotImpl["pause"]
	unpause!: EdgeBotImpl["unpause"]
	reconsider!: EdgeBotImpl["reconsider"]
	acknowledge!: EdgeBotImpl["acknowledge"]
	unacknowledge!: EdgeBotImpl["unacknowledge"]
	forceSetLastClWithContext!: EdgeBotImpl["forceSetLastClWithContext"]
	resetIntegrationTimestamp!: EdgeBotImpl["resetIntegrationTimestamp"]
	clearTemporaryGate!: EdgeBotImpl["clearTemporaryGate"]

	// async methods
	setGateCl!: EdgeBotImpl["setGateCl"]
	setTemporaryGate!: EdgeBotImpl["setTemporaryGate"]
	revertPendingCLWithShelf!: EdgeBotImpl["revertPendingCLWithShelf"]
	performMerge!: EdgeBotImpl["performMerge"]
}

// Entry points split by whether they return a Promise. proxy() handles synchronous
// methods; proxyAsync() handles Promise-returning ones (so the activity indicator stays
// set until the work resolves, not just until the promise is created). These constraints
// make routing a method through the wrong wrapper a compile error.
type EdgeBotEntryPointKey = keyof EdgeBotEntryPoints
type AsyncEdgeBotEntryPointKey = {
	[K in EdgeBotEntryPointKey]: ReturnType<EdgeBotEntryPoints[K]> extends Promise<any> ? K : never
}[EdgeBotEntryPointKey]
type SyncEdgeBotEntryPointKey = Exclude<EdgeBotEntryPointKey, AsyncEdgeBotEntryPointKey>

/* This wrapper class allows us to control what is accessing the EdgeBotImpl internals, and
 *	allows us to monitor when an edge is active */
export class EdgeBot
	extends EdgeBotEntryPoints
	implements EdgeBotInterface
{
	private impl: EdgeBotImpl
	displayName: string
	fullName: string
	fullNameForLogging: string

	constructor(sourceNode: NodeBot, targetBranch: Branch, defaultLastCl: number,
		options: EdgeOptions,
		eventTriggers: BotEventTriggers, 
		createEdgeBlockageInfo: (failure: Failure, pending: PendingChange) => BlockagePauseInfo, 
		settings: Context,
		matchingNodeConflict?: PersistentConflict
	) {
		super()
		this.impl = new EdgeBotImpl(sourceNode, targetBranch, defaultLastCl, options, eventTriggers,
									createEdgeBlockageInfo, settings, matchingNodeConflict)

		this.displayName = this.impl.displayName
		this.fullName = this.impl.fullName
		this.fullNameForLogging = this.impl.fullNameForLogging

		this.createStatus = () => this.impl.createStatus()
		this.block = this.proxy("block")
		this.unblock = this.proxy("unblock")
		this.pause = this.proxy("pause")
		this.unpause = this.proxy("unpause")
		this.reconsider = this.proxy("reconsider")
		this.acknowledge = this.proxy("acknowledge")
		this.unacknowledge = this.proxy("unacknowledge")
		this.forceSetLastClWithContext = this.proxy("forceSetLastClWithContext")
		this.resetIntegrationTimestamp = this.proxy("resetIntegrationTimestamp")
		this.clearTemporaryGate = this.proxy("clearTemporaryGate")

		this.setGateCl = this.proxyAsync("setGateCl")
		this.setTemporaryGate = this.proxyAsync("setTemporaryGate")
		this.revertPendingCLWithShelf = this.proxyAsync("revertPendingCLWithShelf")
		this.performMerge = this.proxyAsync("performMerge")

		if (options.forcePause) {
			this.impl.pause('Pause forced in branchspec.json', 'branchspec')
		}
	}

	// Could extend this by offering _log_action() calls.
	// The inner `as (...args: any[]) => any` cast is unavoidable: `this.impl[func]` is a
	// union of all the entry point signatures collapsed over the generic, and TS can't prove
	// `args` matches every member's parameters (correlated-union limitation, TS#47109).
	proxy<FuncName extends SyncEdgeBotEntryPointKey>(func: FuncName): EdgeBotEntryPoints[FuncName] {
		return ((...args: Parameters<EdgeBotEntryPoints[FuncName]>) => {
			this.impl.setActivity(func)
			try {
				return (this.impl[func] as (...args: any[]) => any).apply(this.impl, args)
			}
			finally {
				this.impl.setActivity()
			}
		}) as EdgeBotEntryPoints[FuncName]
	}

	proxyAsync<FuncName extends AsyncEdgeBotEntryPointKey>(func: FuncName): EdgeBotEntryPoints[FuncName] {
		return (async (...args: Parameters<EdgeBotEntryPoints[FuncName]>) => {
			this.impl.setActivity(func)
			try {
				return await (this.impl[func] as (...args: any[]) => any).apply(this.impl, args)
			}
			finally {
				this.impl.setActivity()
			}
		}) as EdgeBotEntryPoints[FuncName]
	}

	tick() {
		return this.impl.tick()
	}
	
	preIntegrate(cl: number) {
		this.impl.preIntegrate(cl)
	}

	onNodeProcessedChange(changesFetched: Change[], changeIndex: number, results: EdgeMergeResults) {
		this.impl.onNodeProcessedChange(changesFetched, changeIndex, results)
	}

	get lastTickIntegrationCount() {
		return this.impl.lastTickIntegrationCount
	}

	bypassGateWindow(sense: boolean) {
		this.impl.bypassGateWindow(sense)
	}

	queueUnblock() {
		this.impl.queueUnblock()
	}

	getWorkspace(edgeServer?: EdgeServer) {
		return this.impl.getWorkspace(edgeServer)
	}

	withExclusiveClient<T>(fn: () => Promise<T>): Promise<T> {
		return this.impl.withExclusiveClient(fn)
	}

	assetsWouldIntegrate(cl: number, exts: string[]): Promise<boolean> {
		return this.impl.withExclusiveClient(() => this.impl.assetsWouldIntegrate(cl, exts))
	}

	/* Mirrored Variables */
	get disallowSkip() { return this.impl.disallowSkip }
	get incognitoMode() { return this.impl.incognitoMode }
	get excludedAuthors() { return this.impl.excludedAuthors }
	get resolver() { return this.impl.resolver }
	get isActive() { return this.impl.isActive }
	get blockageMerged() { return this.impl.blockageMerged }
	get isAvailable() { return this.impl.isAvailable }
	get isBlocked() { return this.impl.isBlocked }
	get isManuallyPaused() { return this.impl.isManuallyPaused }

	get lastCl() {
		return this.impl.lastCl
	}
	set lastCl(value: number) {
		this.impl.lastCl = value
	}

	get pauseState() {
		return this.impl.pauseState
	}
	get targetBranch() {
		return this.impl.targetBranch
	}
	get implicitCommands() {
		return this.impl.implicitCommands
	}

	getIPCControls(): IPCControls {
		return {
			block: this.block,
			unblock: this.unblock,
			pause: this.pause,
			unpause: this.unpause,
			reconsider: this.reconsider,
			acknowledge: this.acknowledge,
			unacknowledge: this.unacknowledge,
			forceSetLastClWithContext: this.forceSetLastClWithContext,
			setGateCl: this.setGateCl,
			setTemporaryGate: this.setTemporaryGate,
			clearTemporaryGate: this.clearTemporaryGate
		}
	}
}
