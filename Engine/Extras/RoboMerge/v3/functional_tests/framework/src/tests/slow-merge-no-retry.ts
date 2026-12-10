// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, FunctionalTest, P4Util, Stream } from '../framework'

const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Pootle', streamType: 'development', parent: 'Main'},
	{name: 'Dev-Perkin', streamType: 'development', parent: 'Main'}
]

// A merge that fails after more than slowMergeNoRetrySeconds must block with no retry
// timer, so RoboMerge never spends that time again unless a human hits Retry. Set on the
// Main node (effectively zero, so every failed merge counts as slow); the Dev-Perkin edge
// overrides it back to 0 and must keep its retry timer.
export class SlowMergeNoRetry extends FunctionalTest {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content')

		const desc = 'Initial branch of files from Main'
		await Promise.all([
			this.p4.populate(this.getStreamPath('Dev-Pootle'), desc),
			this.p4.populate(this.getStreamPath('Dev-Perkin'), desc)
		])
	}

	async run() {
		await Promise.all(['Dev-Pootle', 'Dev-Perkin']
			.map(branchName => this.getClient(branchName))
			.map(client => client.sync()
				.then(() => P4Util.editFileAndSubmit(client, 'test.txt', 'Dev content')))
		)

		await P4Util.editFileAndSubmit(this.getClient('Main'), 'test.txt', 'Main content')
	}

	async verify() {
		await Promise.all([
			this.ensureBlocked('Main', 'Dev-Pootle'),
			this.ensureBlocked('Main', 'Dev-Perkin')
		])

		const nodeLevel = await this.getEdgeState('Main', 'Dev-Pootle')
		if (!nodeLevel.getRetryDisabledReason()) {
			throw new Error('node setting should have disabled auto-retry on Dev-Pootle')
		}
		if (nodeLevel.willRetry()) {
			throw new Error('Dev-Pootle blockage should not have a retry time')
		}

		const message = nodeLevel.getBlockageMessage() || ''
		if (message.indexOf('will not retry') < 0) {
			throw new Error(`blockage message should say RoboMerge will not retry: ${message}`)
		}

		const edgeOverride = await this.getEdgeState('Main', 'Dev-Perkin')
		if (edgeOverride.getRetryDisabledReason()) {
			throw new Error('edge override of 0 should leave auto-retry on')
		}
		if (!edgeOverride.willRetry()) {
			throw new Error('Dev-Perkin blockage should have a retry time')
		}
	}

	getBranches() {
		const mainDef = this.makeForceAllBranchDef('Main', ['Dev-Pootle', 'Dev-Perkin'])
		mainDef.slowMergeNoRetrySeconds = 0.001
		return [
			mainDef,
			this.makeForceAllBranchDef('Dev-Pootle', []),
			this.makeForceAllBranchDef('Dev-Perkin', [])
		]
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Perkin'),
			slowMergeNoRetrySeconds: 0
		}]
	}
}

// Same thing set at bot level, which every node and edge inherits.
export class SlowMergeNoRetryBotLevel extends FunctionalTest {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams.slice(0, 2))

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content')

		await this.p4.populate(this.getStreamPath('Dev-Pootle'), 'Initial branch of files from Main')
	}

	async run() {
		const pootleClient = this.getClient('Dev-Pootle')
		await pootleClient.sync()
		await P4Util.editFileAndSubmit(pootleClient, 'test.txt', 'Pootle content')

		await P4Util.editFileAndSubmit(this.getClient('Main'), 'test.txt', 'Main content')
	}

	async verify() {
		await this.ensureBlocked('Main', 'Dev-Pootle')

		const edgeState = await this.getEdgeState('Main', 'Dev-Pootle')
		if (!edgeState.getRetryDisabledReason()) {
			throw new Error('bot setting should have disabled auto-retry')
		}
		if (edgeState.willRetry()) {
			throw new Error('blockage should not have a retry time')
		}
	}

	getBotSettings() {
		return { slowMergeNoRetrySeconds: 0.001 }
	}

	getBranches() {
		return [
			this.makeForceAllBranchDef('Main', ['Dev-Pootle']),
			this.makeForceAllBranchDef('Dev-Pootle', [])
		]
	}
}
