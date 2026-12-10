// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { P4Client, P4Util } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

export class RequestShelf extends SimpleMainAndReleaseTestBase {
	// Place testuser1's Main workspace on the edge. createShelf('Release', 'Main')
	// asks robomerge to land the shelf on the Main-side user workspace; pinning
	// that workspace to the edge exercises _mergeClViaEdges + edge shelf placement.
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

		await Promise.all([
			P4Util.editFileAndSubmit(this.mainClient, 'test.txt', 'Main edit'),
			releaseClient.sync().then(() => P4Util.editFileAndSubmit(releaseClient, 'test.txt', 'Release edit'))
		])

		await this.waitForRobomergeIdle()
		this.shelfCl = await this.createShelf('Release', 'Main')

		if (typeof(this.shelfCl) !== 'number') {
			throw new Error(`Did not receive a shelf CL from shelf attempt -- ${this.shelfCl}`)
		}
	}

	async verify() {
		await this.mainClient.unshelve(this.shelfCl)
		await Promise.all([
			this.mainClient.resolve('at', this.shelfCl),
			this.mainClient.deleteShelved(this.shelfCl)
		])
		await this.mainClient.submit(this.shelfCl)

		await Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 3),
			this.checkHeadRevision('Release', 'test.txt', 2)
		])
	}

	private mainClient!: P4Client
	private shelfCl!: number
}
