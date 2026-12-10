// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { P4Client, P4Util } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

// 'Shelve & Skip' on a Release -> Main conflict: create a shelf AND skip the conflicting CL so the
// edge unblocks without merging. Verifies the shelf was created, the conflict was skipped (not
// merged), and the edge is genuinely unblocked (a later non-conflicting change flows through).
export class ShelveAndSkip extends SimpleMainAndReleaseTestBase {
	getEdgePinnedStreams() { return ['Main'] }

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

		this.shelfCl = await this.createShelf('Release', 'Main', true)
		if (typeof(this.shelfCl) !== 'number') {
			throw new Error(`Did not receive a shelf CL from Shelve & Skip -- ${this.shelfCl}`)
		}

		// If the skip worked the edge is unblocked, so a later non-conflicting change flows to Main.
		await P4Util.addFileAndSubmit(releaseClient, 'other.txt', 'Other content')
		await this.waitForRobomergeIdle()
	}

	async verify() {
		await this.ensureNotBlocked('Release', 'Main')
		await Promise.all([
			// Conflicting Release edit was skipped, not merged: Main keeps its own edit.
			this.checkHeadRevision('Main', 'test.txt', 2),
			this.checkHeadRevision('Release', 'test.txt', 2),
			// Subsequent non-conflicting change merged through, proving the edge is truly unblocked.
			this.checkHeadRevision('Main', 'other.txt', 1),
			this.checkHeadRevision('Release', 'other.txt', 1)
		])
	}

	private mainClient!: P4Client
	private shelfCl!: number
}
