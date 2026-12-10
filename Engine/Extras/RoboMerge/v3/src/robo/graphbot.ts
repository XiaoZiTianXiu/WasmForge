// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import * as Sentry from '@sentry/node';
import { ContextualLogger } from '../common/logger';
import { Mailer } from '../common/mailer';
import { PerforceContext } from '../common/perforce';
import { AutoBranchUpdater } from './autobranchupdater';
import { bindBadgeHandler } from './badges';
import { claimsOn, edgeRecordHasState, loadUnloadedBots, MigrationBot, pendingBotMigrations,
	unloadedSourcesOf } from './bot-migration';
import { bindJiraReporter } from './jira';
import { Bot, QueuedChange } from './bot-interfaces';
import { Blockage, Branch, BranchArg, formerNames, NodeOpUrlGenerator, resolveBranchArg, visibleToAllViewersOf } from './branch-interfaces';
import { BotConfig, BranchDefs, BranchGraphDefinition } from './branchdefs';
import { BranchGraph } from './branchgraph';
import { PersistentConflict } from './conflict-interfaces';
import { BotEventHandler, BotEventTriggers, UserNotificationEvent } from './events';
import { NodeBot, QueuedChangeOutcome } from './nodebot';
import { bindBotNotifications, BotNotifications, postMessageToChannel, postToRobomergeAlerts, SlackMessages } from './notifications';
import { PersistedSlackMessages } from './persistedmessages';
import { roboAnalytics } from './roboanalytics';
import { RoboArgs } from './roboargs';
import { BlockageNodeOpUrls, OperationUrlHelper } from './roboserver';
import { applyNodeRenames, Settings } from './settings';
import { SlackFile, SlackMessage, SlackMessageStyles } from './slack';
import { Status } from './status';
import { GraphBotState } from "./status-types"
import { TickJournal } from './tick-journal';
import { GraphAPI } from './graph';
import * as p4util from '../common/p4util';

// probably get the gist after 2000 characters
const MAX_ERROR_LENGTH_TO_REPORT = 2000

export type ReloadListeners = (graphBot: GraphBot, logger: ContextualLogger) => void
export class GraphBot implements BotEventHandler {
	static dataDirectory: string
	branchGraph!: BranchGraph
	filename!: string
	reloadAsyncListeners = new Set<ReloadListeners>()
	autoUpdater: AutoBranchUpdater | null = null

	// Every bot this process serves, so a reload can check cross-bot moves against the
	// other bots' in-memory state. Set by robo.ts.
	static allBots: () => GraphBot[] = () => []

	private botLogger!: ContextualLogger;
	// For reads about other bots: their names must not land in this bot's viewable log.
	private crossBotLogger!: ContextualLogger;
	private slackMessages?: SlackMessages

	// separate off into class that only exists while bots are running?
	private eventTriggers?: BotEventTriggers;

	private p4!: PerforceContext;

	private constructor(private mailer: Mailer, private externalUrl: string) {
	}

	static async CreateAsync(botname: string, mailer: Mailer, externalUrl: string) {
		let graphBot = new GraphBot(mailer, externalUrl)

		if (!GraphBot.dataDirectory) {
			throw new Error('Data directory must be set before creating a BranchGraph')
		}

		graphBot.botLogger = new ContextualLogger(botname.toUpperCase(), undefined, { bot: botname })
		graphBot.crossBotLogger = new ContextualLogger(botname.toUpperCase())
		graphBot.p4 = PerforceContext.getServerContext(graphBot.botLogger)

		graphBot.branchGraph = new BranchGraph(botname)
		graphBot.filename = botname + '.branchmap.json'

		const branchSettingsPath = `${GraphBot.dataDirectory}/${graphBot.filename}`

		graphBot.botLogger.info(`Loading branch map from ${branchSettingsPath}`)
		const fileText = require('fs').readFileSync(branchSettingsPath, 'utf8')

		const result = await BranchDefs.parseAndValidate(graphBot.botLogger, fileText, false, botname)
		if (!result.branchGraphDef) {
			const parseError = result.validationErrors.length === 0 ? 'Failed to parse' : result.validationErrors.join('\n')
			const file: SlackFile = {
				content: parseError,
				channels: RoboArgs.slackAlertChannel,
				filename: "branchspecerrors.txt"
			}
			await postToRobomergeAlerts(`@here Failed to create bot ${botname.toUpperCase()}.\nHalting service startup.`, [file])
			throw new Error(parseError)
		}

		graphBot.branchGraph.config = result.config

		let error: string | null = null
		try {
			graphBot.branchGraph._initFromBranchDefInternal(result.branchGraphDef)
		}
		catch (exc) {
			// reset - don't keep a partially configured bot around
			graphBot.branchGraph = new BranchGraph(botname)
			graphBot.branchGraph.config = result.config
			graphBot.branchGraph._initFromBranchDefInternal(null)
			error = String(exc);
			graphBot.branchmapLoadFailed = true
		}

		// start empty bot on error - can be fixed up by branch definition check-in
		if (error) {
			const msg = `Problem starting up bot ${botname.toUpperCase()}: ${error}`
			graphBot.botLogger.error(msg);
			await postToRobomergeAlerts(`@here ${msg}`)
		}

		// Former-name -> current-name migrations, applied inside CreateAsync before its
		// initial persist so there is no race with the startup blanket re-save.
		graphBot._settings = await Settings.CreateAsync(botname, graphBot.botLogger, graphBot.p4,
			GraphBot.renamesIn(graphBot.branchGraph))

		// Renames have now been applied. Cross-bot moves are applied later, by robo.ts,
		// once every bot's settings are loaded.

		graphBot.externalUrl = externalUrl

		return graphBot
	}

	/** The previousNames renames a branch graph declares, as applied at startup. */
	private static renamesIn(branchGraph: BranchGraph) {
		return branchGraph.branches
			.filter(branch => branch.config.previousNames && branch.config.previousNames.length > 0)
			.map(branch => ({ newName: branch.upperName, previousNames: branch.config.previousNames! }))
	}

	/** Set when this bot's branchmap failed to build at startup and it runs empty, so its
	 *  graph says nothing about what it declares. */
	branchmapLoadFailed = false

	/** This bot as the migration code sees it, optionally with a different branch graph. */
	asMigrationBot(branchGraph: BranchGraph = this.branchGraph): MigrationBot {
		return { settings: this.settings, branchGraph }
	}

	/**
	 * Why a newly fetched branchmap cannot be loaded live, one line each. `refuse`: renames and
	 * cross-bot moves it needs, which only run at startup (a dry run of the startup move on
	 * copies), and nodes or edges with state it drops that another bot's branchmap claims from
	 * this one. `retry`: what could not be checked (Perforce or MongoDB reads failed), so the
	 * check is worth running again. `readOtherBranchmaps` returns the other branchmaps at the
	 * reload's CL by file name, and throws if it cannot.
	 */
	async pendingMigrationsIn(config: BotConfig, def: BranchGraphDefinition,
		readOtherBranchmaps: () => Promise<Map<string, string>>) {

		const result = { refuse: [] as string[], retry: [] as string[] }

		const newGraph = new BranchGraph(this.branchGraph.botname)
		newGraph.config = config
		try {
			newGraph._initFromBranchDefInternal(def)
		}
		catch (err) {
			// the reload itself reports a branchmap that cannot be built
			return result
		}

		// Renames already in force were applied at startup; only new ones need a copy.
		const renames = GraphBot.renamesIn(newGraph)
		if (JSON.stringify(renames) !== JSON.stringify(GraphBot.renamesIn(this.branchGraph))) {
			const copy = JSON.parse(JSON.stringify(this.settings.object))
			const before = result.refuse.length
			const renamed = applyNodeRenames(copy, renames, (msg: string) => result.refuse.push(msg))
			if (renamed.mutated && result.refuse.length === before) {
				result.refuse.push('previousNames: persisted conflicts still name a former node name')
			}
		}

		// cross-bot moves are database only; without Mongo the startup skips them too
		if (RoboArgs.useMongo) {
			const others = GraphBot.allBots().filter(bot => bot !== this && bot.settings).map(bot => bot.asMigrationBot())
			const mine = this.asMigrationBot(newGraph)
			const unloaded = await loadUnloadedBots(unloadedSourcesOf([mine], others), this.crossBotLogger)
			for (const [name, records] of unloaded) {
				if (!records) {
					result.retry.push(`the persisted state of bot ${name} could not be read`)
				}
			}
			result.refuse.push(...pendingBotMigrations(mine, others, unloaded))

			// Once dropped, a node or edge's conflicts are closed on the next tick, before the
			// restart that would move them.
			const dropped = this.droppedWithState(newGraph)
			if (dropped.length > 0) {
				await this.claimedElsewhere(dropped, readOtherBranchmaps, result)
			}
		}

		return result
	}
	/** Nodes and edges with persisted state that `newGraph` no longer declares. Normally only
	 *  what the current branchmap declares; every record if it failed to load at startup (its
	 *  graph is empty then). Names are this bot's. */
	private droppedWithState(newGraph: BranchGraph) {
		const dropped: { what: string, node: string[], target?: string[] }[] = []
		const namesOf = (name: string) => {
			const branch = this.branchGraph.getBranch(name)
			return branch ? formerNames(branch) : [name.toUpperCase()]
		}
		const declares = (node: string, target?: string) => {
			const branch = this.branchGraph.getBranch(node)
			if (this.branchmapLoadFailed) {
				return true
			}
			return !!branch && (!target || branch.flowsTo.some(flow => this.branchGraph.getBranch(flow)?.upperName === target))
		}
		for (const [node, record] of Object.entries(this.settings.object)) {
			if (!record || typeof record !== 'object' || !declares(node)) {
				continue
			}
			const conflicts: any[] = Array.isArray(record.conflicts) ? record.conflicts : []
			const edgeHasState = (target: string) => edgeRecordHasState(record.edges?.[target])
				|| conflicts.some(conflict => String(conflict.targetBranchName || '').toUpperCase() === target)
			const targets = [...new Set([...Object.keys(record.edges || {}),
				...conflicts.filter(conflict => conflict.targetBranchName).map(conflict => String(conflict.targetBranchName).toUpperCase())])]
			const newBranch = newGraph.getBranch(node)
			if (!newBranch) {
				if (record.lastCl !== undefined || conflicts.length > 0 || targets.some(edgeHasState)) {
					dropped.push({ what: `Node ${node}`, node: namesOf(node) })
				}
				continue
			}
			for (const target of targets) {
				if (!edgeHasState(target) || !declares(node, target)) {
					continue
				}
				const newTarget = newGraph.getBranch(target)
				if (!newTarget || !newBranch.flowsTo.some(name => newGraph.getBranch(name) === newTarget)) {
					dropped.push({ what: `Edge ${node} -> ${target}`, node: namesOf(node), target: namesOf(target) })
				}
			}
		}
		return dropped
	}

	/** Which of `dropped` another bot's branchmap claims from this bot. */
	private async claimedElsewhere(dropped: { what: string, node: string[], target?: string[] }[],
		readOtherBranchmaps: () => Promise<Map<string, string>>, result: { refuse: string[], retry: string[] }) {

		const droppedList = dropped.map(item => item.what).join(', ')
		let branchmaps: Map<string, string>
		try {
			branchmaps = await readOtherBranchmaps()
		}
		catch (err) {
			this.crossBotLogger.printException(err, 'Could not read the other branchmaps to check for claims on this bot')
			result.retry.push(`the other bots' branchmaps could not be read to check whether one claims what this change drops (${droppedList})`)
			return
		}

		const ownNames = new Set([this.branchGraph.botname, ...this.branchGraph.config.aliases].map(name => name.toUpperCase()))
		for (const [file, text] of branchmaps) {
			// cheap test first: most branchmaps declare no moves
			if (!text.includes('previousBot')) {
				continue
			}
			const botname = file.substring(0, file.length - '.branchmap.json'.length).toUpperCase()
			const otherGraph = await GraphBot.buildForClaims(botname, text, this.crossBotLogger)
			if (!otherGraph) {
				// its name is not given: this bot's audience may not be allowed to see it
				result.refuse.push(`another bot's branchmap declares previousBot but could not be built, so it may claim ` +
					`what this change drops (${droppedList}); it has to be fixed first`)
				continue
			}
			const loaded = GraphBot.allBots().find(bot => bot.branchGraph.botname.toUpperCase() === botname && bot.settings)
			let records: { [key: string]: any }
			try {
				records = loaded ? loaded.settings.object : (await Settings.LoadRecordsOnly(botname, this.crossBotLogger)).object
			}
			catch (err) {
				this.crossBotLogger.printException(err, 'Could not read the persisted state of a bot that declares previousBot')
				result.retry.push(`the persisted state of a bot that may claim what this change drops could not be read (${droppedList})`)
				continue
			}
			const claims = claimsOn(otherGraph, ownNames, records)
			const claimed = dropped.filter(item => item.target ? claims.claimsEdge(item.node, item.target) : claims.claimsNode(item.node))
			// Only name the other bot to an audience that can see it.
			const name = visibleToAllViewersOf(this.branchGraph.config, otherGraph.config) ? `bot ${botname}` : 'another bot'
			for (const item of claimed) {
				result.refuse.push(`${item.what}: ${name} claims its persisted state from this bot, so it can only be ` +
					`dropped by the restart that moves it` + (loaded ? '' : `, with that bot in BOTNAME (it is not running here)`))
			}
		}
	}
	/** Another bot's branch graph from its branchmap text, only to see what it claims. Null if
	 *  it does not build. Missing streams and the like are let through (preview validation). */
	private static async buildForClaims(botname: string, text: string, logger: ContextualLogger) {
		try {
			const result = await BranchDefs.parseAndValidate(logger, text, true, botname)
			if (!result.branchGraphDef) {
				return null
			}
			const graph = new BranchGraph(botname)
			graph.config = result.config
			graph._initFromBranchDefInternal(result.branchGraphDef)
			return graph
		}
		catch {
			return null
		}
	}

	findNode(branchname: BranchArg): NodeBot | undefined {
		const branch = this.branchGraph.getBranch(resolveBranchArg(branchname))
		return branch && branch.bot ? branch.bot as NodeBot : undefined
	}

	initBots(ubergraph: GraphAPI, previewMode: boolean) {
		this.eventTriggers = new BotEventTriggers(this.branchGraph.botname, this.branchGraph.config)
		this.eventTriggers.registerHandler(this)
		const hasSocketMode = RoboArgs.hasSocketMode
		const blockageUrlGenerator: NodeOpUrlGenerator = (blockage : Blockage | null) => {
			if (!blockage) {
				return null
			}
			const sourceNode = this.findNode(blockage.change.branch)
			return sourceNode ? sourceNode.getBlockageUrls(blockage, hasSocketMode) : null
		}
		const emailBlockageOwner = async (blockage: Blockage) => {
			await this.findNode(blockage.change.branch)?.emailBlockageCulprit(blockage)
		}
		const emailUser = async (notification: UserNotificationEvent) => {
			const node = this.findNode(notification.sourceBranch)
			if (!node) {
				throw new Error(`No node for branch ${notification.sourceBranch.name}`)
			}
			await node.emailUserNotification(notification)
		}

		// bind handlers to bot events
		// doing it here ensures that we're using the most up-to-date config, e.g. after a branch spec reload

		// preprocess to get a list of all additional Slack channels
		const slackChannelOverrides: [Branch, Branch, string, boolean][] = []
		for (const branch of this.branchGraph.branches) {
			for (const [targetBranchName, edgeProps] of branch.edgeProperties) {
				const slackChannel = edgeProps.additionalSlackChannel
				if (slackChannel) {
					slackChannelOverrides.push([branch, this.branchGraph.getBranch(targetBranchName)!, slackChannel, (edgeProps.postOnlyToAdditionalChannel || false)])
				}
			}
		}

		this.slackMessages = bindBotNotifications(this.eventTriggers, slackChannelOverrides, PersistedSlackMessages.get(this.settings, this.botLogger), blockageUrlGenerator, this.externalUrl, this.botLogger, this.branchGraph, emailBlockageOwner, emailUser)
		bindBadgeHandler(this.eventTriggers, this.branchGraph, this.externalUrl, this.botLogger)
		// When Jira-on-skip files a ticket, reply in the skip's existing Slack thread (if any).
		bindJiraReporter(this.eventTriggers, this.branchGraph, this.botLogger, info => {
			const slackMessages = this.slackMessages
			if (!slackMessages) {
				return
			}
			const statusSuffix = info.status ? ` (status: ${info.status})` : ''
			const msg: SlackMessage = {
				text: `Created Jira <${info.jiraUrl}|${info.jiraKey}> for this skip${statusSuffix}`,
				channel: '', // postReplyToAll overrides the channel per target
				mrkdwn: true,
				style: SlackMessageStyles.GOOD
			}
			slackMessages.postReplyToAll(info.cl, info.branchArg, msg).catch(err =>
				this.botLogger.printException(err, `Failed to post Jira-created Slack reply for CL ${info.cl}`))
		})

		let hasConflicts = false
		for (const branch of this.branchGraph.branches) {
			if (branch.enabled) {
				const persistence = this.settings.getContext(branch.upperName)
				branch.bot = new NodeBot(branch, previewMode, this.mailer, this.slackMessages, this.externalUrl, this.eventTriggers, persistence, ubergraph,
					request => this.dispatchQueuedRequests().get(request)
				)

				if (branch.bot.getNumConflicts() > 0) {
					hasConflicts = true
				}

				if (branch.config.forcePause) {
					branch.bot.pause('Pause forced in branchspec.json', 'branchspec')
				}
			}
		}

		// report initial conflict status
		this.eventTriggers.reportConflictStatus(hasConflicts)
	}

	runbots() {
		this.botlist = []
		for (const branch of this.branchGraph.branches) {
			if (branch.bot)
				this.botlist.push(branch.bot)
		}

		this.waitTime = 1000 * this.branchGraph.config.checkIntervalSecs

		// A queued request can crash the bot while a reload is under way: leave it stopped, as
		// any other crash does, so Restart runs the startup cleanup
		if (this.lastError) {
			this.botLogger.info(`Not starting ${this.branchGraph.botname} after reloading branch definitions: it crashed. Use Restart.`)
			return
		}
		this.startBotsAsync()
	}

	async restartBots(who: string) {
		if (this._runningBots) {
			throw new Error('Already running!')
		}
		if (this.restartInProgress || this.reloadPending || this.shuttingDown) {
			this.botLogger.info(`${who} asked to restart ${this.branchGraph.botname}, but a restart, reload or shutdown is already under way`)
			return
		}
		this.restartInProgress = true
		try {
			// a queued request can crash the bot mid-tick: let the tick and other requests finish
			// before cleanup reverts the clients' pending changelists
			await this.tickLoopDone
			await this.waitForQueuedRequests()

			delete this.lastError
			GraphBot.crashRequests.delete(this.branchGraph.botname)

			const msg = `${who} restarted bot ${this.branchGraph.botname}`
			this.botLogger.info(msg)
			postToRobomergeAlerts(msg)

			this.botLogger.info('Marking workspaces to be recleaned')
			await p4util.clearCleanedWorkspaces(this.branchGraph.botname)

			// started while we waited: a reload starts the bots itself, a shutdown must not be undone
			if (this.reloadPending || this.shuttingDown || this._runningBots) {
				return
			}
		}
		finally {
			this.restartInProgress = false
		}

		// sets _runningBots before its first await, so no second start can slip in
		await this.startBotsAsync()
	}

	static checkCrashRequest(botname: string) {
		// crashMe API support - simulate a bot crashing and stopping the GraphBot instance
		const crashRequested = this.crashRequests.get(botname)
		if (crashRequested) {
			throw new Error(crashRequested)
		}
	}

	// Don't call this unless you want to bring down the entire GraphBot in a crash!
	async danger_crashGraphBot(who: string) {
		const msg = `${who} has requested a crash for bot ${this.branchGraph.botname}`
		this.botLogger.warn(msg)
		await postMessageToChannel(msg, this.branchGraph.config.slackChannel)
		GraphBot.crashRequests.set(this.branchGraph.botname, msg)
	}

	// Queued requests (reconsider, stomp, shelf, approve) start as soon as they are queued rather
	// than waiting for the tick loop. One user's requests run one at a time in the order they were
	// queued; EdgeBot.withExclusiveClient keeps any two operations off the same edge client.
	// Returns the outcome of each request it started
	private dispatchQueuedRequests() {
		const started = new Map<QueuedChange, Promise<QueuedChangeOutcome>>()
		if (!this._runningBots || this._shutdownCb) {
			return started
		}
		const toStart: [NodeBot, QueuedChange][] = []
		for (const branch of this.branchGraph.branches) {
			const node = branch.bot as NodeBot | undefined
			for (const request of node ? node.queuedRequests : []) {
				if (!this.dispatchedRequests.has(request)) {
					toStart.push([node!, request])
				}
			}
		}
		// Only matters after a restart, when several nodes have requests waiting. Sort is stable,
		// so each node's queue order is kept.
		toStart.sort(([_a, a], [_b, b]) => (a.timestamp || 0) - (b.timestamp || 0))

		for (const [node, request] of toStart) {
			this.dispatchedRequests.add(request)
			const user = (request.who || '').toLowerCase()
			const task = (this.requestsByUser.get(user) || Promise.resolve()).then(() => this.runQueuedRequest(node, request))
			this.requestsByUser.set(user, task)
			this.runningRequests.add(task)
			started.set(request, task)
			task.finally(() => {
				this.runningRequests.delete(task)
				if (this.requestsByUser.get(user) === task) {
					this.requestsByUser.delete(user)
				}
			})
		}
		return started
	}

	// Never rejects, so one failure can't break the user's chain
	private async runQueuedRequest(node: NodeBot, request: QueuedChange): Promise<QueuedChangeOutcome> {
		try {
			// Stopped or stopping: leave it queued for the next start
			if (!this._runningBots || this._shutdownCb || !node.queuedRequests.includes(request)) {
				// a submit_shelf caller is told it failed, so it must not run later
				if (request.shelfCl) {
					node.removeQueuedRequest(request)
					node.persistQueuedChanges()
				}
				return { error: 'RoboMerge stopped before the request ran' }
			}
			let error: Error | null = null
			let outcome: QueuedChangeOutcome = {}
			try {
				outcome = await node.processQueuedChange(request)
			}
			catch (err) {
				error = err as Error
			}
			node.removeQueuedRequest(request)
			if (error) {
				this.handleNodebotError(node, error)
				// the exception is logged by handleNodebotError; the outcome can end up in a status anyone reads
				outcome = { error: 'RoboMerge failed while running the request (see the RoboMerge log)' }
			}
			// also on error, so a request that crashed the bot does not run again after a restart
			node.persistQueuedChanges()
			return outcome
		}
		catch (err) {
			this.botLogger.printException(err, `Failed to finish queued request for CL ${request.cl}`)
			return { error: 'RoboMerge failed to finish the request (see the RoboMerge log)' }
		}
		finally {
			this.dispatchedRequests.delete(request)
		}
	}

	private async waitForQueuedRequests() {
		while (this.runningRequests.size > 0) {
			await Promise.allSettled(this.runningRequests)
		}
	}

	// mostly for nodebots, but could also be the auto reloader bot
	private handleNodebotError(bot: Bot, err: Error) {
		this._runningBots = false

		let errStr = err.toString()
		if (errStr.length > MAX_ERROR_LENGTH_TO_REPORT) {
			errStr = errStr.substring(0, MAX_ERROR_LENGTH_TO_REPORT) + ` ... (error length ${errStr.length})`
		}
		else {
			errStr += err.stack
		}
		this.lastError = {
			nodeBot: bot.fullName,
			error: errStr
		}

		Sentry.withScope((scope) => {
			scope.setTag('graphBot', this.branchGraph.botname)
			scope.setTag('nodeBot', bot.fullName)
			scope.setTag('lastCl', bot.lastCl.toString())

			Sentry.captureException(err);
		})
		const msg = `${this.lastError.nodeBot} fell over with error`
		this.botLogger.printException(err, msg)
		postToRobomergeAlerts(`@here ${msg}:\n\`\`\`${errStr}\`\`\``)
	}

	private async startBotsAsync() {
		if (!this.waitTime) {
			throw new Error('runbots must be called before startBots')
		}
		// never undo a shutdown, never run two tick loops
		if (this.shuttingDown || this.tickLoopRunning) {
			return
		}

		this._runningBots = true

		if (this.autoUpdater) {
			if (!this.autoUpdater.isRunning) {
				this.botLogger.debug(`Starting bot ${this.autoUpdater.fullNameForLogging}`)
				this.autoUpdater.start()
			}
		}

		for (const bot of this.botlist) {
			if (!bot.isRunning) {
				this.botLogger.debug(`Starting bot ${bot.fullNameForLogging}`)
				bot.start()
			}
		}

		this.dispatchQueuedRequests()

		const loop = this.runTickLoop()
		this.tickLoopDone = loop.then(() => {}, () => {})
		return loop
	}

	private async runTickLoop() {
		this.tickLoopRunning = true
		try {
			await this.tickUntilStopped()
		}
		finally {
			this.tickLoopRunning = false
			// stop() was called but the loop ended on a crash: nothing else will call back
			const shutdownCb = this._shutdownCb
			if (shutdownCb) {
				this._shutdownCb = null
				shutdownCb()
			}
		}
	}

	private async tickUntilStopped() {
		while (true) {
			// a queued request crashed the bot
			if (!this._runningBots) {
				return
			}

			const activity = new Map<string, TickJournal>()

			const startTime = Date.now()

			let tickBot = async function(bot: Bot): Promise<[Bot,boolean|Error]> {		
				bot.isActive = true
				let ticked = false
				try {
					if (bot instanceof NodeBot) {
						GraphBot.checkCrashRequest(bot.branchGraph.botname)
					}

					ticked = await bot.tick()

					if (bot instanceof NodeBot) {
						GraphBot.checkCrashRequest(bot.branchGraph.botname)
					}
				}
				catch (err) {
					return [bot, err as Error]
				}
				bot.isActive = false

				if (ticked) {
					++bot.tickCount
					if (bot.tickJournal) {
						const nodeBot = bot as NodeBot
						bot.tickJournal.monitored = nodeBot.branch.isMonitored
					}
				}
				return [bot,ticked]
			}

			// The autoupdater needs to fully run before we parallelize the remaining bots
			if (this.autoUpdater) {
				const [_, autoUpdateResult] = await tickBot(this.autoUpdater)
				if (typeof autoUpdateResult !== 'boolean') {
					this.handleNodebotError(this.autoUpdater, autoUpdateResult)
					return
				}
				// eventTriggers is left in place: running requests still raise events through it
				if (this._shutdownCb) {
					this._shutdownCb()
					this._runningBots = false
					this._shutdownCb = null
					return
				}
			}

			const tickResults = await Promise.all(this.botlist.map(async (bot) => tickBot(bot)));
			
			let botCrashed = false
			for (const [bot, result] of tickResults)
			{
				if (typeof result === 'boolean') {
					if (result && bot.tickJournal) {
						const nodeBot = bot as NodeBot
						activity.set(nodeBot.branch.upperName, bot.tickJournal)
					}
				}
				else {
					botCrashed = true
					this.handleNodebotError(bot, result)
				}
			}
			if (botCrashed || !this._runningBots) {
				return
			}

			if (this._shutdownCb) {
				this._shutdownCb()
				this._runningBots = false
				this._shutdownCb = null
				return
			}

			roboAnalytics!.reportActivity(this.branchGraph.botname, activity)
			roboAnalytics!.reportMemoryUsage('main', process.memoryUsage().heapUsed)

			// reset tick journals to start counting all events, some of which (e.g. queued requests)
			// happen outside of the bot's tick
			for (const bot of this.botlist) {
				if (bot.tickJournal) {
					(bot as NodeBot).initTickJournal()
				}
			}

			const duration = Date.now() - startTime;
			if (duration < this.waitTime!)
			{
				await new Promise(done => setTimeout(done, this.waitTime!-duration))
			}
		}
	}

	stop(callback: Function) {
		this.shuttingDown = true
		this.requestStop(callback)
	}

	private requestStop(callback: Function) {
		if (this._shutdownCb)
			throw new Error("already shutting down")

		// set a shutdown callback
		this._shutdownCb = () => {
			this.botLogger.info(`Stopped monitoring ${this.branchGraph.botname}`)

			for (const branch of this.branchGraph.branches) {
				if (branch.bot) {
					// clear pause timer
					(branch.bot as NodeBot).pauseState.cancelBlockagePauseTimeout()
				}
			}

			this.waitForQueuedRequests().then(() => callback())
		}

		// cancel the timeout if we're between checks
		if (this.timeout) {
			clearTimeout(this.timeout)
			this.timeout = null
			process.nextTick(this._shutdownCb)
		}
		// already crashed: no loop is left to call back
		else if (!this.tickLoopRunning) {
			const shutdownCb = this._shutdownCb
			this._shutdownCb = null
			process.nextTick(shutdownCb)
		}
	}

	// Only the branchmap updater calls this, to stop the bots for a reload
	ensureStopping() {
		const wasAlreadyStopping = !!this._shutdownCb || this.reloadPending
		if (!wasAlreadyStopping) {
			// set before the reload's first await, so a Restart can't slip in ahead of it
			this.reloadPending = true
			this.requestStop(() => {})
		}
		return wasAlreadyStopping
	}

	onBlockage(_: Blockage) {
		// send a red badge if this is the only conflict, i.e. was green before
		if (this.getNumBlockages() === 1) {
			this.eventTriggers!.reportConflictStatus(true)
		}
	}

	onBranchUnblocked(conflict: PersistentConflict)
	{
		const numBlockages = this.getNumBlockages()
		this.botLogger.info(`${this.branchGraph.botname}: ${conflict.blockedBranchName} unblocked! ${numBlockages} blockages remaining`)
		if (numBlockages === 0) {
			this.eventTriggers!.reportConflictStatus(false)
		}
	}

	sendTestMessage(username: string) {
		this.botLogger.info(`Sending test DM to ${username}`)

		const fakeHelper = (_blockage : Blockage | null) => {
			const urls: BlockageNodeOpUrls = {
				acknowledgeUrl: OperationUrlHelper.createAcknowledgeUrl(this.externalUrl, 'botname', 'sourcebranch', '0'),
				createShelfUrl: OperationUrlHelper.createCreateShelfUrl(this.externalUrl, 'botname', 'sourcebranch', '0', 'targetbranch', 'targetstream'),
				skipUrl: OperationUrlHelper.createSkipUrl(this.externalUrl, 'botname', 'sourcebranch', '0', 'targetbranch'),
				stompUrl: OperationUrlHelper.createStompUrl(this.externalUrl, 'botname', 'sourcebranch', '0', 'targetbranch'),
				unlockUrl: OperationUrlHelper.createUnlockUrl(this.externalUrl, 'botname', 'sourcebranch', '0', 'targetbranch')
			}
			return urls
		}

		let botNotify = new BotNotifications(this.branchGraph.botname, this.branchGraph.config.slackChannel,
			this.externalUrl, fakeHelper, this.botLogger, this.slackMessages, undefined, this.branchGraph)

		return botNotify.sendTestMessage(username)
	}

	private getNumBlockages() {
		let blockageCount = 0
		for (const branch of this.branchGraph.branches) {
			if (branch.bot) {
				blockageCount += branch.bot.getNumConflicts()
			}
		}

		return blockageCount
	}

	async reinitFromBranchGraphsObject(config: BotConfig, branchGraphs: BranchGraphDefinition) {
		try {
			// in-flight requests hold the old bots' state and persist it when they finish
			await this.tickLoopDone
			await this.waitForQueuedRequests()

			if (this._runningBots)
				throw new Error("Can't re-init branch specs while running")

			// a request that finished after the stop may have set a pause timer on the old bots
			for (const branch of this.branchGraph.branches) {
				(branch.bot as NodeBot | undefined)?.pauseState.cancelBlockagePauseTimeout()
			}

			this.branchGraph.config = config
			this.branchGraph._initFromBranchDefInternal(branchGraphs)
			this.branchmapLoadFailed = false

			// inform listeners of reload (allows main.js to init workspaces)
			for (const listener of this.reloadAsyncListeners) {
				await listener(this, this.botLogger)
			}
		}
		finally {
			this.reloadPending = false
		}
	}

	isRunningBots() {
		return this._runningBots
	}

	applyStatus(out: Status) {
		const status: GraphBotState = {
			isRunningBots: this._runningBots,
			aliases: this.branchGraph.config.aliases
		}
		if (this.autoUpdater) {
			status.lastBranchspecCl = this.autoUpdater.lastCl
		}
		if (this.lastError) {
			status.lastError = this.lastError
		}

		out.reportBotState(this.branchGraph.botname, status)
	}

	forceBranchmapUpdate() {
		if (this.autoUpdater) {
			this.autoUpdater.forceUpdate()
		}
	}

	private _settings!: Settings

	get settings() {
		return this._settings;
	}

	getSlackMessages() {
		return this.slackMessages;
	}

	private botlist: Bot[] = []
	private waitTime?: number

	private _runningBots = false
	private tickLoopDone: Promise<void> = Promise.resolve()
	private tickLoopRunning = false
	private restartInProgress = false
	// set when the branchmap updater stops the bot to reload it, cleared once the reload is done
	private reloadPending = false
	private shuttingDown = false
	private dispatchedRequests = new Set<QueuedChange>()
	private requestsByUser = new Map<string, Promise<QueuedChangeOutcome>>()
	private runningRequests = new Set<Promise<QueuedChangeOutcome>>()
	private lastError?: {nodeBot: string, error: string}
	private timeout: ReturnType<typeof setTimeout> | null = null
	private _shutdownCb: Function | null = null

	private static crashRequests: Map<string, string> = new Map()
}
