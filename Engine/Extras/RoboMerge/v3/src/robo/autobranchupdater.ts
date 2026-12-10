// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import * as fs from 'fs';
import * as path from 'path';
import { _setTimeout } from '../common/helper';
import { ContextualLogger, sanitizeError } from '../common/logger';
import { Change, P4_FORCE, PerforceContext, Workspace } from '../common/perforce';
import { Bot } from './bot-interfaces';
import { BranchDefs } from './branchdefs';
import { GraphBot } from './graphbot';
import { postToRobomergeAlerts } from './notifications';
import { RoboArgs } from './roboargs';
import { SlackFile } from './slack';
import { botMacrosFromBranchmaps, botMacrosOf, findCrossBotMacroCycles } from './targets';
import * as p4util from '../common/p4util';

const DISABLE = false

type AutoBranchUpdaterConfig = {
	rootPath: string		//				process.env('ROBO_BRANCHSPECS_ROOT_PATH')
	workspace: Workspace	// { directory:	process.env('ROBO_BRANCHSPECS_DIRECTORY')
	devMode: boolean
}							// , name:		process.env('ROBO_BRANCHSPECS_WORKSPACE') }

type MirrorPaths = {
	name: string
	directory: string
	stream: string
	depotFolder: string
	depotpath: string
	realFilepath: string
	mirrorFilepath: string
}

export class AutoBranchUpdater implements Bot {

	private p4: PerforceContext
	private filePath: string
	private workspace: Workspace

	private readonly abuLogger: ContextualLogger
	
	prevLastCl: number
	lastCl: number
	lastModifiedTime?: number // Only used in devmode

	// public: used by NodeBot
	isRunning = false
	isActive = false

	static config: AutoBranchUpdaterConfig
	static initialCl: number

	tickCount = 0

	constructor(private graphBot: GraphBot, parentLogger: ContextualLogger, private readonly previewMode: boolean) {
		this.p4 = PerforceContext.getServerContext(parentLogger)

		const config = AutoBranchUpdater.config
		this.filePath = `${config.rootPath}/${graphBot.filename}`
		this.workspace = config.workspace

		this.prevLastCl = AutoBranchUpdater.initialCl
		this.lastCl = AutoBranchUpdater.initialCl
		this.abuLogger = parentLogger.createChild('ABU')
	}

	static async init(p4: PerforceContext, config: AutoBranchUpdaterConfig, parentLogger: ContextualLogger) {
		this.config = config
		const logger = parentLogger.createChild('ABU')

		logger.info(`Finding most recent branch spec changelist from ${config.rootPath}`)
		var bsRoot = config.rootPath + '/...'

		while (true) {
			try {
				const change = await p4.latestChange(bsRoot)
				if (change) {
					break
				}
			}
			catch (err) {
			}

			const timeout = 5.0;
			logger.info(`Will check for changes in ${bsRoot} again in ${timeout} sec...`);
			await _setTimeout(timeout*1000);
		}
		
		const change = await p4.latestChange(bsRoot)
		if (change === null)
			throw new Error(`Unable to query for most recent branch specs CL`)

		this.initialCl = change.change

		if (DISABLE) {
			logger.warn('Auto branch update disabled!');
			return
		}

		logger.info(`Syncing branch specs at CL ${change.change}`);
		let workspaceDir : string = path.resolve(config.workspace.directory);
		if (!fs.existsSync(workspaceDir)) {
			logger.info(`Creating local branchspec directory ${workspaceDir}`)
			fs.mkdirSync(workspaceDir);
		}

		const opts = !config.devMode ? [P4_FORCE] : undefined 
		await p4.sync(config.workspace, `${bsRoot}@${change.change}`, {opts})
	}
	
	async start() {

		if (AutoBranchUpdater.config.devMode) {
			const stats = fs.statSync(`${this.workspace.directory}/${this.graphBot.filename}`);
			this.lastModifiedTime = new Date(stats.mtime).getTime();
		}

		this.isRunning = true;
		this.abuLogger.info(`Began monitoring ${this.graphBot.branchGraph.botname} branch specs at CL ${this.lastCl}`);
	}

	async tick() {
		if (DISABLE) {
			return false
		}

		let reloadBranchDefs = false;
		try {
			const change = await this.p4.latestChange(this.filePath);
			if (change !== null && change.change > this.lastCl) {
				await this.p4.sync(this.workspace, `${this.filePath}@${change.change}`);

				// set this to be the last changelist regardless of success - if it failed due to a broken
				// .json file, the file will have to be recommitted anyway
				this.prevLastCl = this.lastCl;
				this.lastCl = change.change;
				reloadBranchDefs = true;
			}
		}
		catch (err) {
			// if we're in devmode we support files open for add or not in perforce so absorb the exception
			if (!AutoBranchUpdater.config.devMode) {
				this.abuLogger.printException(err, 'Branch specs: error while querying P4 for changes');
				return false
			}
		}

		if (AutoBranchUpdater.config.devMode) {
			const stats = fs.statSync(`${this.workspace.directory}/${this.graphBot.filename}`);
			const newModifiedTime = new Date(stats.mtime).getTime();
			if (this.lastModifiedTime !== newModifiedTime) {
				this.lastModifiedTime = newModifiedTime
				reloadBranchDefs = true
			}
		}

		if (reloadBranchDefs) {
			await this._tryReloadBranchDefs();
		}
		return true
	}

	/** 'Possibly @user (CL 123)' for the authors of the branchmap changes since the last check,
	 *  adding them to the alert channel first so the ping lands. Returns an empty string
	 *  when Slack is unavailable or the authors cannot be worked out. */
	private async describeLikelyAuthors(): Promise<string> {
		try {
			return await this.describeLikelyAuthorsImpl(this.prevLastCl)
		}
		catch (err) {
			this.abuLogger.printException(err, 'Could not work out who changed the branchmap')
			return ''
		}
	}

	private async describeLikelyAuthorsImpl(sinceCl: number): Promise<string> {
		const slackMessages = this.graphBot.getSlackMessages()
		// a forced update leaves no previous CL: that would name every author the file ever had
		if (!slackMessages || sinceCl === this.lastCl || sinceCl <= 0) {
			return ''
		}

		const changes: Change[] = await this.p4.changes(this.filePath, {since: sinceCl+1, until: this.lastCl})
		if (changes.length === 0) {
			return ''
		}

		const uniqueUsers = changes.reduce((map, change) => {
			if (!map.has(change.user)) {
				map.set(change.user, {
					changes: [],
					emailPromise: this.p4.getEmail(change.user)
				})
			}
			map.get(change.user)!.changes.push(change)
			return map
		}, new Map<string, { changes: Change[], emailPromise: Promise<any> }>())

		await Promise.all(
			Array.from(uniqueUsers.values())
				 .map(userInfo => userInfo.emailPromise
				 .then(email => email ? slackMessages.addUserToChannel(email, RoboArgs.slackAlertChannel) : undefined)))

		const userMessages = await Promise.all(
			Array.from(uniqueUsers.entries()).map(async ([username, userInfo]) => {
				const pingTarget = await slackMessages.getPingTarget(userInfo.emailPromise, username)
				const changeList = userInfo.changes.map(change => this.p4.swarmURL
					? `<${this.p4.swarmURL}/changes/${change.change}|CL ${change.change}>`
					: `CL ${change.change}`).join(', ')
				return `${pingTarget} (${changeList})`
			})
		)
		return '\nPossibly ' + userMessages.join(', ')
	}

	async _tryReloadBranchDefs() {
		let branchGraphText
		try {
			branchGraphText = require('fs').readFileSync(`${this.workspace.directory}/${this.graphBot.filename}`, 'utf8')
		}
		catch (err) {
			this.abuLogger.printException(err, 'ERROR: failed to reload branch specs file')
			postToRobomergeAlerts(`ERROR: failed to reload branch specs file ${this.graphBot.filename}`)
			return
		}

		const botname = this.graphBot.branchGraph.botname

		const result = await BranchDefs.parseAndValidate(this.abuLogger, branchGraphText, false, botname)
		if (!result.branchGraphDef) {
			let errText = `Failed to parse/validate branch specs file for ${botname}`
			errText += await this.describeLikelyAuthors()
			const validationErrorText = result.validationErrors.join('\n')
			const file: SlackFile = {
				content: validationErrorText,
				channels: RoboArgs.slackAlertChannel,
				filename: "branchspecerrors.txt"
			}
			postToRobomergeAlerts(errText, [file]).catch(err => this.abuLogger.printException(err, 'Could not post branchmap errors'))
			this.abuLogger.error(`${errText}\n${validationErrorText}`.trim())
			return
		}

		// Renames and cross-bot moves only happen at startup: refuse a reload that needs one.
		const pending = await this.graphBot.pendingMigrationsIn(result.config, result.branchGraphDef,
			() => this.readOtherBranchmaps())
		if (pending.refuse.length > 0) {
			let errText = `Branchmap for ${botname} not reloaded: persisted state moved by previousNames or previousBot ` +
				`only moves when RoboMerge restarts (reasons attached)`
			errText += await this.describeLikelyAuthors()
			const pendingText = [...pending.refuse, ...pending.retry].join('\n')
			const file: SlackFile = {
				content: pendingText,
				channels: RoboArgs.slackAlertChannel,
				filename: "branchspecerrors.txt"
			}
			postToRobomergeAlerts(errText, [file]).catch(err => this.abuLogger.printException(err, 'Could not post reload refusal'))
			this.abuLogger.error(`${errText}\n${pendingText}`.trim())
			return
		}
		if (pending.retry.length > 0) {
			// a read failed: check again next tick rather than drop this branchmap change
			this.abuLogger.warn(`Branchmap for ${botname} not reloaded yet, will retry: ${pending.retry.join('; ')}`)
			this.lastCl = this.prevLastCl
			this.lastModifiedTime = undefined
			return
		}

		// Macro loops between bots need every bot's macros, so validation can't see them.
		let others: Map<string, string>
		try {
			others = await this.readOtherBranchmaps()
		}
		catch (err) {
			this.abuLogger.warn(sanitizeError(`Branchmap for ${botname} not reloaded yet, will retry: could not read the other branchmaps: ${err}`))
			this.lastCl = this.prevLastCl
			this.lastModifiedTime = undefined
			return
		}
		const macroCycles = findCrossBotMacroCycles([
			botMacrosOf(botname, result.config.aliases, result.config.macros, result.branchGraphDef.branches),
			...botMacrosFromBranchmaps(others)
		])
		if (macroCycles.length > 0) {
			let errText = `Branchmap for ${botname} not reloaded: its macros and another bot's pass changes back and forth for ever (details attached)`
			errText += await this.describeLikelyAuthors()
			const file: SlackFile = {
				content: macroCycles.join('\n'),
				channels: RoboArgs.slackAlertChannel,
				filename: "branchspecerrors.txt"
			}
			postToRobomergeAlerts(errText, [file]).catch(err => this.abuLogger.printException(err, 'Could not post reload refusal'))
			this.abuLogger.error(`${errText}\n${macroCycles.join('\n')}`.trim())
			return
		}

		if (this.graphBot.ensureStopping()) {
			this.abuLogger.info(`Ignoring changes to ${botname} branch specs, since bot already stopping`)
			return
		}

		this.abuLogger.info(`Stopped monitoring ${botname} branches, in preparation for reloading branch definitions`)

		// NOTE: not awaiting next tick. Waiters on this function carry on as soon as we return
		// this doesn't wait until all the branch bots have stopped, but that's ok - we're creating a new set of branch bots
		process.nextTick(async () => {
			await this.p4.sync(this.workspace, this.filePath, {okToFail:AutoBranchUpdater.config.devMode})

			this.abuLogger.info(`Branch spec change detected: reloading ${botname} from CL#${this.lastCl}`)

			await this.graphBot.reinitFromBranchGraphsObject(result.config, result.branchGraphDef!)

			const mirrorWorkspace = AutoBranchUpdater.getMirrorWorkspace(this.graphBot)
			if (!mirrorWorkspace) {
				return
			}

			await this.updateMirror(mirrorWorkspace)
		})
	}

	/** The other bots' branchmaps at this reload's CL, by file name, printed from the depot so
	 *  the shared workspace is left alone (each updater syncs only its own file). In dev mode,
	 *  or with no depot path, the local files. Throws if they cannot be read. */
	private async readOtherBranchmaps() {
		const texts = new Map<string, string>()
		const ownFile = this.graphBot.filename.toLowerCase()
		const isOther = (file: string) => file.toLowerCase().endsWith('.branchmap.json') && file.toLowerCase() !== ownFile
		const rootPath = AutoBranchUpdater.config?.rootPath
		if (!rootPath || AutoBranchUpdater.config.devMode) {
			for (const file of fs.readdirSync(this.workspace.directory).filter(isOther)) {
				texts.set(file, fs.readFileSync(path.join(this.workspace.directory, file), 'utf8'))
			}
			return texts
		}
		for (const file of await this.p4.files(`${rootPath}/*.branchmap.json@${this.lastCl}`)) {
			const depotFile = String(file.depotFile)
			const name = depotFile.substring(depotFile.lastIndexOf('/') + 1)
			if (isOther(name) && !String(file.action).includes('delete')) {
				texts.set(name, await this.p4.print(`${depotFile}@${this.lastCl}`))
			}
		}
		return texts
	}

	forceUpdate() {
		this.lastCl = -1
	}

	get fullName() {
		return `${this.graphBot.branchGraph.botname} auto updater`
	}

	get fullNameForLogging() {
		return this.abuLogger.context
	}

	private async updateMirror(workspace: MirrorPaths) {

		if (this.previewMode)
		{
			this.abuLogger.info("Skipping mirror update in Preview Mode")
			return
		}

		this.abuLogger.info("Updating branchmap mirror")

		const stream = this.graphBot.branchGraph.config.mirrorPath[0]

		// make sure the root directory exists
		fs.mkdirSync(workspace.directory, {recursive:true})

		const workspaceQueryResult = await this.p4.find_workspace_by_name(workspace.name, {includeUnloaded: true})
		if (workspaceQueryResult.length === 0) {
			await this.p4.newWorkspace(workspace.name, {
				Stream: stream,
				Root: AutoBranchUpdater.config!.workspace.directory
			})
		}
		else {
			if (workspaceQueryResult[0].IsUnloaded) {
				await this.p4.reloadWorkspace(workspace.name)
			}
			await p4util.cleanWorkspace(this.abuLogger, this.p4, this.graphBot.branchGraph.botname, workspace, workspace.depotpath)
		}

		const {depotpath, realFilepath, mirrorFilepath} = workspace

		const cl = await this.p4.new_cl(workspace, "Updating mirror file\n")
		const fstat = await this.p4.fstat(workspace, depotpath)
		if (fstat.length > 0) {
			await this.p4.sync(workspace, depotpath, {opts:[P4_FORCE]})
			await this.p4.edit(workspace, cl, depotpath)
		}
		else {
			fs.mkdirSync(path.dirname(mirrorFilepath), { recursive: true })
		}
		 fs.copyFileSync(realFilepath, mirrorFilepath)
		if (fstat.length == 0) {
			await this.p4.add(workspace, cl, depotpath)
		}
		await this.p4.submit(workspace, cl)
	}

	static getMirrorWorkspace(bot: GraphBot): MirrorPaths | null {
		const mirrorPathBits = bot.branchGraph.config.mirrorPath
		if (mirrorPathBits.length === 0) {
			return null
		}
		
		if (mirrorPathBits.length !== 3) {
			throw new Error('If mirrorPath is specified, expecting [stream, sub-path, filename]')
		}

		if (mirrorPathBits[0].length == 0 || mirrorPathBits[2].length == 0) {
			throw new Error('stream and filename must be supplied for mirrorPath')
		}

		const directory = AutoBranchUpdater.config!.workspace.directory
		const depotFolder = mirrorPathBits[1].length > 0 ? mirrorPathBits.slice(0, 2).join('/') : mirrorPathBits[0]
		const depotpath = `${depotFolder}/${mirrorPathBits[2]}`
		const realFilepath = path.join(directory, bot.filename)
		const mirrorFilepath = path.join(directory, ...mirrorPathBits.slice(1))
		return {
			name: `${AutoBranchUpdater.config!.workspace.name}-${bot.branchGraph.botname}-mirror`,
			stream: mirrorPathBits[0], depotFolder, depotpath, realFilepath, mirrorFilepath, directory
		}
	}
}
