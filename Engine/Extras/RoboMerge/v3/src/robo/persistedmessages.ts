// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { BranchArg, resolveBranchArg } from './branch-interfaces';
import { ContextualLogger } from '../common/logger';
import { RoboArgs } from './roboargs';
import { Context, Settings } from './settings';
import { SlackMessage } from './slack';

const SlackMessagesModel = require('./models/slackmessages');

const NOTIFICATIONS_PERSISTENCE_KEY = 'notifications'
const SLACK_MESSAGES_PERSISTENCE_KEY = 'slackMessages'
const SUNSET_PERSISTED_NOTIFICATIONS_DAYS = 30

type PersistedMessagePayload = {
	timestamp: string
	permalink: string
	messageOpts: SlackMessage
	buttonReplyTimestamp?: string
}

type PersistedMessagePersistence = {[key: string]: PersistedMessagePayload}

interface PersistedMessageKeyComponents {
	cl: number
	branchName: string
	channel: string
}

class PersistedMessageKey {

	private _key: string | PersistedMessageKeyComponents

	constructor(key: string)
	constructor(cl: number, branchName: string, channel: string)
	constructor(arg1: string|number, branchName?: string, channel?: string) {
		if (typeof arg1 === "string") {
			this._key = arg1
		}
		else {
			this._key = {cl: arg1, branchName: branchName!, channel: channel!}
		}
	}

	toString() {
		if (typeof this._key === "string") {
			return this._key
		}
		return PersistedSlackMessages.generateKey(this._key.cl, this._key.branchName, this._key.channel)
	}
	
	toComponents() {
		if (typeof this._key === "string") {
			const components = this._key.split(':')
			if (components.length != 3) {
				throw new Error(`Unexpected number of components in ${this._key}`)
			}
			return {
				cl: parseInt(components[0]),
				branchName: components[1],
				channel: components[2]
			}
		}
		return this._key
	}	
}

export class PersistedSlackMessage implements PersistedMessagePayload {
	timestamp: string
	permalink: string
	messageOpts: SlackMessage
	buttonReplyTimestamp?: string

	constructor(payload: PersistedMessagePayload, private _key: PersistedMessageKey, private persistedMessages: PersistedSlackMessages) {
		this.timestamp = payload.timestamp
		this.permalink = payload.permalink
		this.messageOpts = payload.messageOpts
		this.buttonReplyTimestamp = payload.buttonReplyTimestamp
	}

	get key() {
		return this._key
	}

	update() {
		this.persistedMessages.update(this)
	}
}

export abstract class PersistedSlackMessages {

	static get(botSettings: Settings, logger: ContextualLogger): PersistedSlackMessages {
		if (RoboArgs.useMongo) {
			return new DBPersistedSlackMessages(botSettings.botname)
		}
		return new FilePersistedSlackMessages(botSettings, logger)
	}

    static generateKey(sourceCl: number, targetBranchArg: BranchArg, channel: string) {
        const branchName = resolveBranchArg(targetBranchArg, true)
        return `${sourceCl}:${branchName}:${channel}`
    }

    abstract add(messageOpts: SlackMessage, timestamp: string, permalink: string): void
	abstract find(cl: number, branchArg: BranchArg, channel: string): Promise<PersistedSlackMessage | undefined>
	abstract findAll(cl: number, branchArg: BranchArg): Promise<PersistedSlackMessage[]>
    abstract update(message: PersistedSlackMessage): void
}

class DBPersistedSlackMessages extends PersistedSlackMessages {

	private messageCache: {[key: string]: PersistedSlackMessage} = {}

	constructor(private botname: string) {
		super()		
	}

	private write(message: PersistedSlackMessage) {
		const index = {
			botname: this.botname,
			...message.key.toComponents()
		}
		return SlackMessagesModel.collection.updateOne(
			index,
			{$set:{
				...index,
				timestamp: message.timestamp,
				permalink: message.permalink,
				message: message.messageOpts,
				buttonReplyTimestamp: message.buttonReplyTimestamp,
				timestamp_forSunset: parseFloat(message.timestamp)
			}},
			{upsert:true}
		)
	}

    add(message: SlackMessage, timestamp: string, permalink: string) {
		const key: PersistedMessageKey = new PersistedMessageKey(message.cl!, message.target!, message.channel)
		const persistedMessage = new PersistedSlackMessage({timestamp, permalink, messageOpts: message}, key, this)
		this.messageCache[key.toString()] = persistedMessage
		this.write(persistedMessage)
    }

	async find(cl: number, branchArg: BranchArg, channel: string) {
		const key = new PersistedMessageKey(cl, resolveBranchArg(branchArg, true), channel)
		const cacheKey = key.toString()
		if (this.messageCache[cacheKey]) {
			return this.messageCache[cacheKey]
		}
		const index = {
			botname: this.botname,
			...key.toComponents()
		}
		const messageRecord = await SlackMessagesModel.find(index)
		if (messageRecord.length == 1) {
			const persistedMessage = new PersistedSlackMessage({
						messageOpts: messageRecord[0].message,
						permalink: messageRecord[0].permalink,
						timestamp: messageRecord[0].timestamp,
						buttonReplyTimestamp: messageRecord[0].buttonReplyTimestamp
					}, key, this)
			this.messageCache[cacheKey] = persistedMessage
			return persistedMessage
		}
		else if (messageRecord.length > 1) {
			throw new Error(`Found multiple records for ${this.botname} ${PersistedSlackMessages.generateKey(index.cl, index.branchName, index.channel)}`)
		}

		return undefined
	}

	async findAll(cl: number, branchArg: BranchArg): Promise<PersistedSlackMessage[]> {
		const index = {
			botname: this.botname, 
			branchName: resolveBranchArg(branchArg, true),
			cl
		}
		const messageRecords = await SlackMessagesModel.find(index)
		const messages: PersistedSlackMessage[] = []

		for (const messageRecord of messageRecords) {
			const key = new PersistedMessageKey(cl, index.branchName, messageRecord.channel)
			const cacheKey = key.toString()
			if (!this.messageCache[cacheKey]) {
				const persistedMessage = new PersistedSlackMessage({
						messageOpts: messageRecord.message,
						permalink: messageRecord.permalink,
						timestamp: messageRecord.timestamp,
						buttonReplyTimestamp: messageRecord.buttonReplyTimestamp
					}, key, this)
				this.messageCache[cacheKey] = persistedMessage
			}
			messages.push(this.messageCache[cacheKey])
		}

		return messages
	}

	update(message: PersistedSlackMessage) {
		this.write(message)
	}
}

export async function doDBPersistedMessagesHousekeeping() {
	const expiredTime = (Date.now() / 1000) - (SUNSET_PERSISTED_NOTIFICATIONS_DAYS * 60 * 60 * 24)
	return SlackMessagesModel.collection.deleteMany({
		$or: [
			{ timestamp_forSunset: { $lt: expiredTime } },
			{ timestamp_forSunset: NaN }
		]
	})
}

/**
 * Migrate persisted Slack-message records from former node names to their current
 * names when a node is renamed. Slack messages are keyed by the conflict's target
 * branch (branchName), stored upper case (via resolveBranchArg). Mongo: updateMany
 * on the slackmessages collection. File: rewrite the in-memory notifications map
 * keys in place (persisted by the caller's whole-file write). Returns whether
 * anything changed (the file-mode signal the caller uses to decide to persist).
 */
export async function renameBranchInPersistedMessages(
	settings: Settings, remap: Map<string, string>, log?: (msg: string) => void): Promise<boolean> {

	if (remap.size === 0) {
		return false
	}

	if (RoboArgs.useMongo) {
		let changed = false
		for (const [oldName, newName] of remap) {
			const res = await SlackMessagesModel.collection.updateMany(
				{ botname: settings.botname, branchName: oldName },
				{ $set: { branchName: newName } })
			if (res.modifiedCount > 0) {
				changed = true
				log?.(`Remapped ${res.modifiedCount} Slack message(s) '${oldName}' -> '${newName}'`)
			}
		}
		return changed
	}

	// File mode: messages live under notifications/slackMessages, keyed `cl:branchName:channel`.
	const messages: PersistedMessagePersistence | undefined =
		settings.getContext(NOTIFICATIONS_PERSISTENCE_KEY).get(SLACK_MESSAGES_PERSISTENCE_KEY)
	if (!messages) {
		return false
	}
	let changed = false
	for (const key of Object.keys(messages)) {
		const parts = key.split(':')
		if (parts.length !== 3) {
			continue
		}
		const [cl, branchName, channel] = parts
		const newName = remap.get(branchName.toUpperCase())
		if (!newName || newName === branchName) {
			continue
		}
		const newKey = `${cl}:${newName}:${channel}`
		if (messages[newKey] === undefined) {
			messages[newKey] = messages[key]
			log?.(`Remapped Slack message key '${key}' -> '${newKey}'`)
		}
		else {
			log?.(`Dropped orphaned Slack message key '${key}'; '${newKey}' already present`)
		}
		delete messages[key]
		changed = true
	}
	return changed
}

export async function moveBranchMessagesToBot(sourceBotname: string, destBotname: string,
	oldBranchName: string, newBranchName: string, cls: number[], channels: string[],
	log?: (msg: string) => void): Promise<number> {

	if (!RoboArgs.useMongo || cls.length === 0) {
		return 0
	}

	// Only records in channels the new bot posts to: it looks threads up by channel, and
	// its updates must not land in a channel meant for the old bot's audience. Direct
	// messages (channel IDs starting with D) go too: their audience is the conflict's owner.
	const sourceFilter = { botname: sourceBotname, branchName: oldBranchName.toUpperCase(), cl: { $in: cls },
		$or: [{ channel: { $in: channels } }, { channel: { $regex: '^D' } }] }

	// Where the new bot already has its own thread for a conflict (it posted one after a
	// move that failed part way), keep that one: two records for one key make lookups throw.
	const destKey = (cl: number, channel: string) => `${cl}|${channel}`
	const destHas = new Set<string>((await SlackMessagesModel.collection.find(
		{ botname: destBotname, branchName: newBranchName.toUpperCase(), cl: { $in: cls } }).toArray())
		.map((record: any) => destKey(record.cl, record.channel)))
	const superseded = (await SlackMessagesModel.collection.find(sourceFilter).toArray())
		.filter((record: any) => destHas.has(destKey(record.cl, record.channel)))
	if (superseded.length > 0) {
		await SlackMessagesModel.collection.deleteMany({ _id: { $in: superseded.map((record: any) => record._id) } })
	}

	const res = await SlackMessagesModel.collection.updateMany(sourceFilter,
		{ $set: { botname: destBotname, branchName: newBranchName.toUpperCase() } })

	if (res.modifiedCount > 0 || superseded.length > 0) {
		log?.(`Moved ${res.modifiedCount} Slack message(s) for ${oldBranchName} from ${sourceBotname} to ${destBotname}` +
			(superseded.length > 0 ? `, dropped ${superseded.length} the new bot already has its own thread for` : ''))
	}
	return res.modifiedCount
}

export async function migrateMessagesToDB(botSettings: Settings) {
	const filePersistedMessages = botSettings.getContext(NOTIFICATIONS_PERSISTENCE_KEY)?.get(SLACK_MESSAGES_PERSISTENCE_KEY)
	if (filePersistedMessages) {
		const dbPersistedMessages = new DBPersistedSlackMessages(botSettings.botname)
		await Promise.all(Object.keys(filePersistedMessages).map(key => {
			const message = filePersistedMessages[key]
			// Some persisted messages don't have the cl and channel populated, so do so now from the key
			const index = new PersistedMessageKey(key).toComponents()
			message.messageOpts.cl = index.cl
			message.messageOpts.target = index.branchName
			message.messageOpts.channel = index.channel
			return dbPersistedMessages.add(message.messageOpts, message.timestamp, message.permalink)
		}))
	}
	delete botSettings.object[NOTIFICATIONS_PERSISTENCE_KEY]
}

class FilePersistedSlackMessages extends PersistedSlackMessages {

	private persistence: Context

	constructor(botSettings: Settings, logger: ContextualLogger) {
		super()

		this.persistence = botSettings.getContext(NOTIFICATIONS_PERSISTENCE_KEY)

		if (this.persistence.get(SLACK_MESSAGES_PERSISTENCE_KEY)) {
			this.doHouseKeeping(logger)
		}
		else {
			this.persistence.set(SLACK_MESSAGES_PERSISTENCE_KEY, {})
		}
	}

	private write(key: string, messageOpts: SlackMessage, timestamp: string, permalink: string) {
		const persistedMessages: PersistedMessagePersistence = this.persistence.get(SLACK_MESSAGES_PERSISTENCE_KEY)
        persistedMessages[key] = {timestamp, permalink, messageOpts}
        this.persistence.set(SLACK_MESSAGES_PERSISTENCE_KEY, persistedMessages)
	}

    add(messageOpts: SlackMessage, timestamp: string, permalink: string) {
		const conflictKey = PersistedSlackMessages.generateKey(messageOpts.cl!, messageOpts.target!, messageOpts.channel)
		this.write(conflictKey, messageOpts, timestamp, permalink)
    }

	async find(cl: number, branchArg: BranchArg, channel: string) {
		// Get key to search our list of all messages
		const pms: PersistedMessagePersistence = this.persistence.get(SLACK_MESSAGES_PERSISTENCE_KEY)
		const conflictKey = PersistedSlackMessages.generateKey(cl, branchArg, channel)
		const persistedMessage = pms[conflictKey]
		if (persistedMessage) {
			return new PersistedSlackMessage(persistedMessage, new PersistedMessageKey(conflictKey), this)
		}
		return undefined
	}

	// 
	async findAll(cl: number, branchArg: BranchArg) {
		// Get key to search our list of all messages
		const persistedMessages: PersistedMessagePersistence = this.persistence.get(SLACK_MESSAGES_PERSISTENCE_KEY)
		const conflictKey = PersistedSlackMessages.generateKey(cl, branchArg, "") // pass empty string as channel name

		// Filter messages
		const messages: PersistedSlackMessage[] = []

		for (const key in persistedMessages) {
			if (key.startsWith(conflictKey)) {
				messages.push(new PersistedSlackMessage(persistedMessages[key], new PersistedMessageKey(key), this))
			}
		}

		return messages
	}

	update(message: PersistedSlackMessage) {
		this.write(message.key.toString(), message.messageOpts, message.timestamp, message.permalink)
	}	

	private doHouseKeeping(logger: ContextualLogger) {
		const expiredTime = (Date.now() / 1000) - (SUNSET_PERSISTED_NOTIFICATIONS_DAYS * 60 * 60 * 24)

		const persistedMessages: PersistedMessagePersistence = this.persistence.get(SLACK_MESSAGES_PERSISTENCE_KEY)

		let persist = false
		const keys = Object.keys(persistedMessages)
		for (const key of keys) {
			const message = persistedMessages[key]
			const messageTime = parseFloat(message.timestamp) || 0 // if message.timestamp doesn't parse, treat as 0 and sunset

			// note: serialisation was briefly wrong (11/11/2019), leaving some message records without a message
			if (!message.messageOpts || messageTime < expiredTime) {
				logger.info(`Sunsetting Slack Message "${key}"`)
				delete persistedMessages[key]
				persist = true
			}
		}

		// if we removed any messages, persist
		if (persist) {
			this.persistence.set(SLACK_MESSAGES_PERSISTENCE_KEY, persistedMessages)
		}
	}
}