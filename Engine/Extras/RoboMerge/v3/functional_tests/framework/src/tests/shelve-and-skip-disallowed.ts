// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Client, P4Util } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

// Negative case: when skipping is disabled on the edge, a Shelve & Skip request must be rejected
// server-side (the skip half is not allowed). The edge must stay blocked and nothing is skipped.
export class ShelveAndSkipDisallowed extends SimpleMainAndReleaseTestBase {
	getEdgePinnedStreams() { return ['Main'] }

	getEdges(): EdgeProperties[] {
		return [
			{ from: this.fullBranchName('Release'), to: this.fullBranchName('Main'), disallowSkip: true }
		]
	}

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')

		await P4Util.addFileAndSubmit(this.mainClient, 'test.txt', 'Initial content')

		await this.initialPopulate()
	}

	async run() {
		const releaseClient = this.getClient('Release')

		// Main edit must land before the Release edit so the bot hits a conflict on Release -> Main;
		// racing them lets the bot merge Release cleanly first and no conflict forms.
		await P4Util.editFileAndSubmit(this.mainClient, 'test.txt', 'Main edit')
		await releaseClient.sync()
		await P4Util.editFileAndSubmit(releaseClient, 'test.txt', 'Release edit')

		await this.waitForRobomergeIdle()
		await this.ensureBlocked('Release', 'Main')

		let rejected = false
		try {
			await this.createShelf('Release', 'Main', true)
		}
		catch (err) {
			rejected = true
		}
		if (!rejected) {
			throw new Error('Shelve & Skip should be rejected when skipping is disabled for the edge')
		}
	}

	async verify() {
		// Still blocked, and the conflicting change was neither skipped nor merged.
		await this.ensureBlocked('Release', 'Main')
		await Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 2),
			this.checkHeadRevision('Release', 'test.txt', 2)
		])
	}

	private mainClient!: P4Client
}
