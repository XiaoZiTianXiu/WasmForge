// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { AppInterface, Handler, WebRequest } from './webserver'
import { setDefault } from './helper'

// This must be kept in sync with tests.ts
class DummyThread {
	CL?: number
	target!: string
	timestamp!: number
	messages!: string[] // the first message is the original post, the rest are replies
}

// The initial messages of any threads
// channel -> target -> messages for a change
const posted = new Map<string, Map<string, DummyThread[]>>()

// The contents of each thread
// channel -> timestamp -> messages
const threads = new Map<string, Map<number, DummyThread>>()

// Slack timestamps identify a thread, so they have to be unique. Two conflicts posted in the
// same millisecond would otherwise share one, and the second thread would swallow the first's
// replies.
let lastTimestamp = 0
function nextTimestamp() {
	lastTimestamp = Math.max(Date.now(), lastTimestamp + 1)
	return lastTimestamp
}

export class DummySlackApp implements AppInterface {

	constructor(private req: WebRequest) {
	}

	@Handler('POST', '/api/*')
	post(command: string) {
		// @todo (maybe) construct app with logger

		const data = this.req.reqData
		const getData = function() {
			if (!data) {
				throw new Error('No data to parse!')
			}
			let dataObj: any
			try {
				dataObj = JSON.parse(data)
			}
			catch (exc) {
				console.log('Non-JSON sent to dummy-slack: ', data)
				return { error: "Non-JSON sent to dummy-slack" }
			}
			return { dataObj }
		}

		if (command === "chat.postMessage") {
			if (!data) {
				throw new Error('Nothing to post!')
			}
			const dataResult = getData()
			if (dataResult.error) {
				return dataResult
			}
			const dataObj = dataResult.dataObj

			if (dataObj.thread_ts) {
				let dummyThread = threads.get(dataObj.channel)?.get(dataObj.thread_ts)!
				dummyThread.messages.push(dataObj.attachments[0].text)
				return { ok: true }
			}
			else {
				const target = dataObj.target
				if (target) {
					const dummyThread = new DummyThread
					dummyThread.CL = dataObj.cl
					dummyThread.target = target
					dummyThread.timestamp = nextTimestamp()
					dummyThread.messages = [dataObj.attachments[0].text]

					setDefault(
						setDefault(posted, dataObj.channel, new Map),
						dummyThread.target, []
					).push(dummyThread)

					setDefault(threads, dataObj.channel, new Map)
						.set(dummyThread.timestamp, dummyThread)

					return { ok: true, ts: dummyThread.timestamp }
				}
				// No target implies the message is not persistent, so we don't return a thread_ts so any
				// attempt to reply will fail at the call site rather than in the dummy's thread handler.
				return { ok: true }
			}
		}		
		else if (command === "chat.update") {
			// Not going to handle updating the stored messages on the dummy server
			// until we have a reason to do so 
			return { ok: true }
		}
		else if (command === "conversations.invite") {
			return { ok: true }
		}
		else if (command === "conversations.open") {
			const dataResult = getData()
			if (dataResult.error) {
				return dataResult
			}
			const dataObj = dataResult.dataObj
			return { ok: true, channel: {id: `${dataObj.users}`} }
		}
		else if (command === "files.getUploadURLExternal" ||
				 command === "files.completeUploadExternal") {
			// Not going to store files until we have a reason to do so
			return { ok: false }
		}
		else {
			console.error(`dummy-slack POST: unsupported command '${command}'`)
			return { error: "unsupported command"}
		}
	}

	@Handler('GET', '/posted/*')
	channelMessages(channel: string) {
		return [...(posted.get(channel) || [])]
	}

	@Handler('GET', '/api/*')
	get(command: string) {
		if (command === "chat.getPermalink") {
			// We don't need the permalink for any functional tests
			return { ok: true }
		}
		else if (command.startsWith("users.lookupByEmail"))
		{
			return { ok: true, user: { id: `${this.req.url.searchParams.get('email')}` } }
		}
		return { ok: false }
	}

}