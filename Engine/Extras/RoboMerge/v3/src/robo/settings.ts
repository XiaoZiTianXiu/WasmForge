// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import * as fs from 'fs';
import { ContextualLogger } from '../common/logger';
import { PerforceContext, Workspace } from '../common/perforce';
import { VersionReader } from '../common/version';
import { isA_MergeConflictAdditionalInformation, MergeConflictAdditionalInformation, trimOversizedResolveResult } from './branch-interfaces';
import { postToRobomergeAlerts } from './notifications';
import { migrateMessagesToDB } from './persistedmessages';
import { RoboArgs } from './roboargs';
import semver = require('semver');

const BotModel = require('./models/bot');

// Minimum gap between repeat Slack alerts for a node that keeps failing to save.
const SAVE_FAILURE_ALERT_COOLDOWN_MS = 1 * 60 * 60 * 1000

/**
 * Descriptions of major versions in settings layout
 * Original / Unversioned / 0.0.0 - The original Robomerge settings, completely unversioned. Pre-Nov 2018
 * 1.0.0 - Slack message storage overhaul Nov 2018
 * 2.2.2 - No change to settings structure -- Going to match Robomerge versions from now on -- May 2019
 * 3.0.0 - Branchbot.ts is split into NodeBot and EdgeBot classes, adding edges settings.
 *       - Reworked pause object into seperate 'manual pause' and 'blockage' objects, need to migrate old data - Sept. '19
 * 3.0.2 - Fix for pause state serialisation.
 * 3.1.0 - Remove backwards compatibility before 3.0.2
 */
const VERSION = VersionReader.getPackageVersion()

export function settingsInit() {
}
	
interface SaveObjectOpts {
	name?: string
	ensureInP4?: boolean
}

const jsonlint: any = require('jsonlint-mod')

function readFileToString(filename: string) {
	try {
		return fs.readFileSync(filename, 'utf8');
	}
	catch (e) {
		return null;
	}
}

export class Context {
	readonly path: string[];
	protected object: { [key: string]: any };

	constructor(settings: Settings, topLevelObjectName: string);
	constructor(settings: Settings, pathToElement: string[]);
	constructor(private settings: Settings, pathToElement: string | string[]) {
		if (typeof(pathToElement) === "string") {
			this.path = [ pathToElement ]
		} else {
			this.path = pathToElement
		}
		
		const settingsObject: any = settings.object;

		// Start on highest level and proceed down the tree
		this.object = settingsObject
		for (let index = 0; index < this.path.length; index++) {
			const elementName = this.path[index]
			if (this.object[elementName] === undefined) {
				this.object[elementName] = {};
			} else if (typeof(this.object[elementName]) !== "object") {
				throw new Error(`Error finding object element for ${this.path.slice(0, index).join('->')}`);
			}
			
			this.object = this.object[elementName]
		}
	}

	getInt(name: string, dflt?: number) {
		let val = parseInt(this.get(name));
		return isNaN(val) ? (dflt === undefined ? 0 : dflt) : val;
	}
	get(name: string) {
		return this.object[name];
	}
	getSubContext(name: string | string[]): Context {
		const path = typeof(name) === "string" ? [...this.path, name] : [...this.path, ...name]
		return new Context(this.settings, path)
	}
	set(name: string, value: any) {
		this.object[name] = value;
		this.settings._saveObject({name: this.path[0]});
	}
}

type FilePurpose = 
	'PERSISTENCE' |
	'BACKUP' |
	'TEMP'

const FilePurposeExtensionMap = {
	'PERSISTENCE' : '.json',
	'BACKUP' : '.bak',
	'TEMP' : '.save'
}

function getPersistenceFilepath(botname: string) {
	return RoboArgs.args.persistenceDir + `/${botname}.settings`
}

// Compact byte-size breakdown of a node object's largest fields, so a record
// that blew past the save limit tells us WHICH field did it instead of leaving
// us to guess. Cheap enough for the rare, throttled save-failure path. Drills
// one level into the biggest edge's blockage additionalInfo (the usual suspect).
function summarizeNodeSize(nodeObj: any): string {
	const sizeOf = (v: any) => { try { return Buffer.byteLength(JSON.stringify(v) ?? '') } catch { return -1 } }
	const fmt = (n: number) => n < 0 ? '?' : `${(n / (1024 * 1024)).toFixed(2)}MB`

	const parts: { key: string, size: number }[] = []
	for (const key of Object.keys(nodeObj || {})) {
		parts.push({ key, size: sizeOf(nodeObj[key]) })
	}
	parts.sort((a, b) => b.size - a.size)
	const top = parts.slice(0, 5).map(p => `${p.key}=${fmt(p.size)}`).join(', ')

	let detail = ''
	const edges = nodeObj?.edges || {}
	let biggestEdge = '', biggestEdgeSize = -1
	for (const ek of Object.keys(edges)) {
		const s = sizeOf(edges[ek])
		if (s > biggestEdgeSize) { biggestEdgeSize = s; biggestEdge = ek }
	}
	if (biggestEdge) {
		const ai = edges[biggestEdge]?.pause?.blockage?.additionalInfo
		if (ai && typeof ai === 'object') {
			const sub = Object.keys(ai).map(k => `${k}=${fmt(sizeOf(ai[k]))}`).join(', ')
			detail = `; largest edge ${biggestEdge} (${fmt(biggestEdgeSize)}) additionalInfo: ${sub}`
		}
		else {
			detail = `; largest edge ${biggestEdge} (${fmt(biggestEdgeSize)})`
		}
	}
	return `top keys: ${top}${detail}`
}

type SavingState = 'Saving' | 'NeedsSave'

export interface NodeRename {
	newName: string
	previousNames: string[]
}

export interface NodeRenameResult {
	changedNodes: string[]   // current-name records that were mutated and need persisting
	removedNames: string[]   // former node names that actually existed and were removed (delete their DB record)
	collisions: string[]     // old and current name both hold state; left untouched for a human to sort out
	mutated: boolean         // true if the object changed at all (drives whether we persist)
}

/** Build the old-upper-name -> current-upper-name map from the declared renames.
 *  Shared by applyNodeRenames (bots object) and the slackmessages fixup. */
export function buildRenameMap(renames: NodeRename[]): Map<string, string> {
	const remap = new Map<string, string>()
	for (const rename of renames) {
		const newName = rename.newName.toUpperCase()
		for (const prevRaw of rename.previousNames) {
			const prev = prevRaw.toUpperCase()
			if (prev !== newName) {
				remap.set(prev, newName)
			}
		}
	}
	return remap
}

/**
 * Migrate persisted state from former node names to their current names, in place.
 * Pure (no I/O): the caller persists the returned changedNodes and deletes the
 * per-node DB records for removedNames. Safe to re-run: a node record is only
 * copied when the current name has no record yet, so leaving previousNames in the
 * branchmap forever is harmless. All persisted names are upper case, so the target
 * is always the current upperName; old keys are matched case-insensitively.
 * Handles the three places an old name is embedded:
 *   - the top-level node record (keyed by node name)
 *   - edge sub-records on sibling nodes that target the renamed node
 *   - conflict blockedBranchName / targetBranchName fields
 */
export function applyNodeRenames(object: { [key: string]: any }, renames: NodeRename[],
	log?: (msg: string) => void): NodeRenameResult {

	// old upper name -> current upper name
	const remap = buildRenameMap(renames)

	const changedNodes = new Set<string>()
	const removedNames: string[] = []
	const collisions: string[] = []
	if (remap.size === 0) {
		return { changedNodes: [], removedNames, collisions, mutated: false }
	}

	// 1. Move top-level node records from old name to current name.
	//    Only report an old name for DB deletion if it actually existed (was removed here).
	//    If both names hold state we cannot merge them, so leave both alone and say so:
	//    throwing the old record away would destroy the only copy of that node's history.
	for (const [oldName, newName] of remap) {
		if (object[oldName] !== undefined) {
			if (object[newName] === undefined) {
				object[newName] = object[oldName]
				changedNodes.add(newName)
				delete object[oldName]
				removedNames.push(oldName)
				log?.(`Migrated persisted node '${oldName}' -> '${newName}'`)
			}
			else {
				collisions.push(`node '${oldName}' -> '${newName}': both have persisted state`)
			}
		}
	}

	// 2. Remap edge sub-records and rewrite conflict names across every record
	for (const nodeKey of Object.keys(object)) {
		if (nodeKey === 'version') {
			continue
		}
		const record = object[nodeKey]
		if (!record || typeof record !== 'object') {
			continue
		}

		const edges = record.edges
		if (edges) {
			for (const edgeKey of Object.keys(edges)) {
				const target = remap.get(edgeKey.toUpperCase())
				if (!target) {
					continue
				}
				if (edges[target] === undefined) {
					edges[target] = edges[edgeKey]
					delete edges[edgeKey]
					changedNodes.add(nodeKey)
					log?.(`Remapped edge '${edgeKey}' -> '${target}' on node '${nodeKey}'`)
				}
				else {
					collisions.push(`edge '${edgeKey}' -> '${target}' on node '${nodeKey}': both have persisted state`)
				}
			}
		}

		for (const conflict of (record.conflicts ?? [])) {
			const blocked = conflict.blockedBranchName && remap.get(conflict.blockedBranchName.toUpperCase())
			if (blocked) {
				conflict.blockedBranchName = blocked
				changedNodes.add(nodeKey)
			}
			const targeted = conflict.targetBranchName && remap.get(conflict.targetBranchName.toUpperCase())
			if (targeted) {
				conflict.targetBranchName = targeted
				changedNodes.add(nodeKey)
			}
		}
	}

	return {
		changedNodes: [...changedNodes], removedNames, collisions,
		mutated: changedNodes.size > 0 || removedNames.length > 0
	}
}

export class Settings {
	botname: string
	enableSave: boolean
	object!: { [key: string]: any }
	private savingState: Map<string, SavingState> = new Map()
	// Last time we Slack-alerted a save failure per node, so a node that can't be
	// saved every tick doesn't spam #robomerge-alerts. Cleared on a good save.
	private lastSaveFailureAlert: Map<string, number> = new Map()
	private	lastPersistBackupTime: Date
	private readonly settingsLogger: ContextualLogger
	private readonly p4backupWorkspace?: Workspace

	private constructor(botname: string, parentLogger: ContextualLogger, private p4: PerforceContext) {
		this.settingsLogger = parentLogger.createChild('Settings')

		this.lastPersistBackupTime = new Date(Date.now())
		this.botname = botname.toLowerCase() 
		if (RoboArgs.args.persistenceBackupFrequency > 0) {
			this.p4backupWorkspace = {directory: fs.realpathSync(RoboArgs.args.persistenceDir), name: RoboArgs.args.persistenceBackupWorkspace}
		}

		// see if we should enable saves
		this.enableSave = !process.env["NOSAVE"];
		if (!this.enableSave) {
			this.settingsLogger.info("Saving config has been disabled by NOSAVE environment variable");
		}
	}

	static async CreateAsync(botname: string, parentLogger: ContextualLogger, p4: PerforceContext, renames: NodeRename[] = []) {

		const settings = new Settings(botname, parentLogger, p4)

		if (RoboArgs.useMongo) {
			// first try to get the bot data from the DB
			const botRecords = await BotModel.find({botname: settings.botname})
			settings.settingsLogger.info(`Loaded ${botRecords.length} node records`)
			if (botRecords.length > 1) {
				// starting with 3.3.0 the individual node records themselves are being persisted/versioned, 
				// not the top level object itself, so we can set the object to that version to indicate there
				// should only be versioning on the individual nodes
				settings.object = {version: '3.3.0'} 
				
				for (const botRecord of botRecords) {
					settings.object[botRecord.nodename] = botRecord.details
				}
			}			
			else if (botRecords.length == 1) {
				const objVersion = semver.coerce(String(botRecords[0].details.version))!
				if (semver.lt(objVersion, '3.3.0')) {
					settings.settingsLogger.info(`Migrated from per bot to per node records`)
					settings.object = botRecords[0].details
					BotModel.deleteOne({_id: botRecords[0]._id})
				}
				else {
					// per-node versioning as above, there just happens to be one node
					settings.object = {version: '3.3.0'}
					settings.object[botRecords[0].nodename] = botRecords[0].details
				}
			}
		}

		let objVersion : semver.SemVer
		let loadedFromFile = false
		if (!settings.object)
		{
			// load the object from disk
			let filebits = readFileToString(settings.getFilename('PERSISTENCE'));
			if (filebits) {
				settings.object = jsonlint.parse(filebits);
				loadedFromFile = true
			}
			else {
				// Create "empty" settings object, but include latest version so we don't needless enter migration code
				settings.object = {
					version: VERSION.raw
				};
				objVersion = VERSION
			}
		}

		// Originally we did not version configuration.
		// If we have no version, assume it needs all migrations
		if (!settings.object.version) {
			settings.settingsLogger.warn("No version found in settings data.")
			objVersion = new semver.SemVer('0.0.0')
		} 
		// Ensure we have a semantic version 
		else {
			const fileSemVer = semver.coerce(String(settings.object.version))
			if (fileSemVer) {
				objVersion = fileSemVer
			} else {
				throw new Error(`Found version field in settings file, but it does not appear to be a semantic version: "${settings.object.version}"`)
			}
		}

		if (semver.lt(objVersion, '3.0.2')) {
			throw new Error(`Settings files prior to 3.0.2 are unsupported`)
		}

		// Clean up oversized describe records bloating files
		if (semver.lt(objVersion, '3.3.0')) {
			settings._shrink(true)
		}

		/**
		 * MIGRATION CODE SECTION START
		 */
		// For comparison later
		const previousObjVersion = new semver.SemVer(objVersion)

		// Transition slack messages out of the settings object and into the database
		if (loadedFromFile && RoboArgs.useMongo) {
			settings.settingsLogger.info("Migrated settings from json to MongoDB")
			await migrateMessagesToDB(settings)
		}

		// We're up to date!
		if (previousObjVersion.compare(VERSION) !== 0) {
			settings.settingsLogger.info(`Changing settings version from '${previousObjVersion.raw}' to '${VERSION.raw}'`)
		}

		/**
		 * MIGRATION CODE SECTION FINISH
		 */
		
		settings.object.version = VERSION.raw

		// Apply any former-name -> current-name migrations BEFORE the initial persist,
		// so the old records/keys are already gone from the object when _saveObject
		// re-saves everything (no race with a lingering blanket re-save resurrecting them).
		await settings.migrateRenamedNodes(renames)

		settings._saveObject({ensureInP4: true});

		return settings
	}

	/** The persisted records of a bot this instance does not run, for a cross-bot move to
	 *  take state from. Mongo only. Unlike CreateAsync nothing is migrated or re-saved: the
	 *  records are read as they are, and only what the move changes is written back. */
	static async LoadRecordsOnly(botname: string, parentLogger: ContextualLogger) {
		const settings = new Settings(botname, parentLogger, undefined as any)
		settings.object = { version: VERSION.raw }
		const botRecords = await BotModel.find({botname: settings.botname})
		for (const botRecord of botRecords) {
			const version = semver.coerce(String(botRecord.details?.version))
			if (!version || semver.lt(version, '3.3.0')) {
				// a whole-bot record from before per-node records: nothing a move can use
				throw new Error(`bot ${botname} has persisted state in a format from before 3.3.0`)
			}
			settings.object[botRecord.nodename] = botRecord.details
		}
		settings.settingsLogger.info(`Read ${botRecords.length} node records of ${settings.botname}, which this instance does not run`)
		return settings
	}

	getContext(name: string) {
		return new Context(this, name);
	}

	/**
	 * Migrate persisted state from former node names to their current names.
	 * Called on startup (never on a branchmap reload) with the renames declared
	 * via 'previousNames'. Safe to re-run: a node record is only copied when the
	 * current name has no record yet, so leaving previousNames in the branchmap
	 * forever is harmless. Handles three places the old name is embedded:
	 *   - the top-level node record (keyed by node name)
	 *   - edge sub-records on sibling nodes that target the renamed node
	 *   - conflict blockedBranchName / targetBranchName fields
	 */
	async migrateRenamedNodes(renames: NodeRename[]) {
		const log = (msg: string) => this.settingsLogger.info(msg)
		const remap = buildRenameMap(renames)
		if (remap.size === 0) {
			return
		}

		// 1. In-memory rename of the bots object (shared by both persistence modes).
		const { changedNodes, removedNames, collisions, mutated: botsMutated } = applyNodeRenames(this.object, renames, log)

		// A collision means the old and current names both hold state, so nothing was
		// moved and both copies are intact. Log it rather than Slack-alerting: it is a
		// standing condition that would otherwise fire on every restart.
		for (const collision of collisions) {
			this.settingsLogger.warn(`Rename migration for ${this.botname} left ${collision} alone; ` +
				`remove the previousNames entry or clear the stale record by hand.`)
		}

		// NOSAVE: keep the in-memory migration but persist nothing.
		if (!this.enableSave) {
			return
		}

		// 2. slackmessages fixup (Mongo: updateMany on its own collection; file: rewrites
		//    the in-memory notifications map, persisted by the whole-file write below).
		//    Deferred require avoids a load-time circular import with persistedmessages.
		const { renameBranchInPersistedMessages } = require('./persistedmessages')
		const slackMutated: boolean = await renameBranchInPersistedMessages(this, remap, log)

		// 3. Mongo: verified-write every changed record and confirm it is durable
		//    BEFORE deleting any old record. If any verification fails, skip ALL deletes
		//    so we never destroy the only copy of a node's state (next startup retries).
		if (RoboArgs.useMongo) {
			let allVerified = true
			for (const nodeKey of changedNodes) {
				if (!await this.saveNodeRecordVerified(nodeKey, this.object[nodeKey])) {
					allVerified = false
					this.settingsLogger.warn(`Rename migration: leaving old records in place for '${nodeKey}'.`)
					break
				}
			}

			if (allVerified) {
				for (const oldName of removedNames) {
					await BotModel.collection.deleteOne({ botname: this.botname, nodename: oldName })
					log(`Removed migrated old node record '${oldName}'`)
				}
			}
			else {
				postToRobomergeAlerts(`Rename migration for ${this.botname} could not verify new records; old records left intact. Manual check needed.`)
			}
		}

		// 4. File persistence: one whole-file rewrite captures every in-memory change
		//    (renamed keys, dropped old keys, remapped slack message keys).
		if ((botsMutated || slackMutated) && RoboArgs.persistSettingsToFile) {
			this._writeSettingsFile()
		}
	}

	private getFilename(purpose: FilePurpose) {
		return getPersistenceFilepath(this.botname) + FilePurposeExtensionMap[purpose]
	}

	/** Write one node record and read it back to confirm it is durable. Returns false
	 *  if the write threw or the read-back does not match. Used by the startup
	 *  migrations, which must know a new record landed before removing the old one.
	 *  Mongo only; returns true when Mongo is not in use so callers can carry on. */
	async saveNodeRecordVerified(nodeKey: string, details: any): Promise<boolean> {
		if (!RoboArgs.useMongo) {
			return true
		}
		details.version = this.object.version
		try {
			await BotModel.collection.updateOne(
				{ botname: this.botname, nodename: nodeKey },
				{ $set: { botname: this.botname, nodename: nodeKey, details } },
				{ upsert: true })
			const readback = await BotModel.collection.findOne({ botname: this.botname, nodename: nodeKey })
			if (!readback || JSON.stringify(readback.details) !== JSON.stringify(details)) {
				this.settingsLogger.warn(`Migration: read-back verification did not match for '${nodeKey}'.`)
				return false
			}
			return true
		}
		catch (err) {
			this.settingsLogger.warn(`Migration: write did not complete for '${nodeKey}': ${err}`)
			return false
		}
	}

	/** Wait for in-flight record saves (e.g. CreateAsync's closing save of every record) to
	 *  land. False if they are still going after `timeoutMs`. */
	async waitForPendingSaves(timeoutMs = 60000) {
		const start = Date.now()
		while (this.savingState.size > 0) {
			if (Date.now() - start > timeoutMs) {
				return false
			}
			await new Promise(resolve => setTimeout(resolve, 50))
		}
		return true
	}

	/** Remove a node's persisted record. Mongo only. */
	async deleteNodeRecord(nodeKey: string) {
		if (RoboArgs.useMongo) {
			await BotModel.collection.deleteOne({ botname: this.botname, nodename: nodeKey })
		}
	}

	_saveObject(opts?: SaveObjectOpts) {
		if (this.enableSave) {
			if (RoboArgs.useMongo) {
				if (opts?.name) {
					const saveToDB = (saveObject: any) => {
						this.savingState.set(opts.name!, 'Saving')
						saveObject.version = this.object.version
						BotModel.collection.updateOne({botname:this.botname,nodename:opts.name},{$set:{botname:this.botname,nodename:opts.name,details:saveObject}},{upsert:true})
						.then(() => {
							if (this.savingState.get(opts.name!) == 'NeedsSave') {
								saveToDB(this.object[opts.name!])
							}
							else {
								this.savingState.delete(opts.name!)
								// Saved OK: re-arm the failure alert for this node.
								this.lastSaveFailureAlert.delete(opts.name!)
							}
						})
						.catch(() => {
							if (this.savingState.get(opts.name!) === 'NeedsSave') {
								this.settingsLogger.warn(`Unable to save ${this.botname}:${opts.name}. Attempting resave before applying mitigation as settings have changed.`)
								saveToDB(this.object[opts.name!])
							}
							else {
								// Deep-clone the live node data so _shrinkNodeObject does NOT
								// modify the in-memory state — only the persisted copy is trimmed.
								// Compare against saveObject size: if shrinking produces the same size as what we just tried, there is no point retrying.
								const shrunkCopy = JSON.parse(JSON.stringify(this.object[opts.name!]))
								const size = Buffer.byteLength(JSON.stringify(saveObject))
								this._shrinkNodeObject(shrunkCopy)
								const shrunkSize = Buffer.byteLength(JSON.stringify(shrunkCopy))
								if (shrunkSize < size) {
									this.settingsLogger.warn(`Unable to save ${this.botname}:${opts.name}. Size: ${size}. Attempting resave with shrunk size ${shrunkSize}.`)
									saveToDB(shrunkCopy)
								}
								else {
									const errorMsg = `Unable to save ${this.botname}:${opts.name}. Size: ${size}. ${summarizeNodeSize(this.object[opts.name!])}`
									this.settingsLogger.error(errorMsg)
									// Alert at most once per cooldown per node; a node that stays
									// too big to save fails every tick and would otherwise spam.
									const now = Date.now()
									const lastAlert = this.lastSaveFailureAlert.get(opts.name!) ?? 0
									if (now - lastAlert > SAVE_FAILURE_ALERT_COOLDOWN_MS) {
										this.lastSaveFailureAlert.set(opts.name!, now)
										postToRobomergeAlerts(errorMsg)
									}
									this.savingState.delete(opts.name!)
								}
							}
						})
					}
					if (!this.savingState.has(opts.name)) {
						saveToDB(this.object[opts.name!])
					}
					else {
						this.savingState.set(opts.name, 'NeedsSave')
					}
				}
				else {
					Object.keys(this.object).forEach(key => {
						if (key !== 'version') {
							this._saveObject({name: key})
						}
					})
				}
			}
			this._writeSettingsFile(opts?.ensureInP4)
		}
	}

	/** Rewrite the whole per-bot settings object to the JSON file (with .bak backup
	 *  and optional P4 backup). No-op unless file persistence is enabled. Splitting
	 *  this out lets the rename migration force a single whole-file write without
	 *  also triggering the per-node Mongo save path in _saveObject. */
	private _writeSettingsFile(ensureInP4?: boolean) {
		if (!this.enableSave || !RoboArgs.persistSettingsToFile) {
			return
		}
		const persistentFile = this.getFilename('PERSISTENCE')
		const tempFile = this.getFilename('TEMP')

		if (fs.existsSync(persistentFile)) {
			fs.copyFileSync(persistentFile,this.getFilename('BACKUP'))
		}

		let filebits = JSON.stringify(this.object, null, '  ')
		fs.writeFileSync(tempFile, filebits, "utf8")

		fs.copyFileSync(tempFile, persistentFile)

		if (this.p4backupWorkspace) {
			if (ensureInP4) {
				this.p4.fstat(this.p4backupWorkspace, persistentFile)
				.then((fstat) => {
					if (fstat.length == 0 || fstat[0].headAction == 'delete') {
						this.p4.new_cl(this.p4backupWorkspace!, "Adding persistent backup", [])
						.then((cl: number) => {
							this.p4.add(this.p4backupWorkspace!, cl, persistentFile, "text+wS64")
							.then(() => this.p4.submit(this.p4backupWorkspace!, cl))
						})
					}
				})
			}
			else if ((Date.now() - this.lastPersistBackupTime.getTime()) / 60000 >= RoboArgs.args.persistenceBackupFrequency) {
				this.lastPersistBackupTime = new Date(Date.now())

				this.p4.revertFile(this.p4backupWorkspace, persistentFile, ['-k'])
				.then(() => this.p4.sync(this.p4backupWorkspace, persistentFile, {opts: ['-k']}))
				.then(() => this.p4.new_cl(this.p4backupWorkspace!, "Updating persistent backup"))
				.then((cl: number) => {
					this.p4.edit(this.p4backupWorkspace!, cl, persistentFile, ['-k'])
					.then(() => this.p4.submit(this.p4backupWorkspace!, cl))
				})

			}
		}
	}

	_shrink(trim?: boolean) {
			Object.keys(this.object).forEach(key => {
				if (key !== 'version') {
					this._shrinkNode(key, trim)
				}
			})
	}

	/** Shrink a node object in place. Used for migration and as the implementation
	 *  base for the deep-clone save path. Operates on any plain object — callers
	 *  are responsible for passing either the live node or a disposable clone. */
	_shrinkNodeObject(nodeObj: any, trim?: boolean) {
		// Clear describeResult from edge pause states (large file list)
		const edges = nodeObj?.edges || {}
		for (const key of Object.keys(edges)) {
			const edge = edges[key]
			const additionalInfo: MergeConflictAdditionalInformation = edge.pause?.blockage?.additionalInfo
			if (isA_MergeConflictAdditionalInformation(additionalInfo)) {
				if (additionalInfo?.describeResult) {
					if (!trim || additionalInfo.describeResult.entries.length > RoboArgs.maxStompFileCount) {
						additionalInfo.limitedInfoMode = true
						additionalInfo.describeResult = undefined
					}
				}
				trimOversizedResolveResult(additionalInfo)
			}
		}
		// Clear detailsSnapshot from persisted conflicts (can be large for big CLs)
		for (const conflict of (nodeObj?.conflicts ?? [])) {
			delete conflict.detailsSnapshot
			delete conflict.detailsSnapshotTruncated
		}
	}

	/** Shrink the live in-memory node object. Used for migration paths that
	 *  intentionally want to permanently discard large fields. The MongoDB
	 *  error-recovery path should use the deep-clone approach instead to
	 *  preserve in-memory data. */
	_shrinkNode(nodeName: string, trim?: boolean) {
		this._shrinkNodeObject(this.object[nodeName], trim)
	}
}

