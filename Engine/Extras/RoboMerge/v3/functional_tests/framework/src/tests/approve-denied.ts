// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Util } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

// Negative control for the approver gate: the op user (testuser1) is NOT in the
// approverFilter user list, so the approve op must be refused (403) and the change
// must stay blocked and uncommitted.
export class ApproveDenied extends SimpleMainAndReleaseTestBase {

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)
		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content')
		await this.initialPopulate()
	}

	async run() {
		const releaseClient = this.getClient('Release')
		await releaseClient.sync()
		await P4Util.editFileAndSubmit(releaseClient, 'test.txt', 'Initial content\n\nmergeable')
	}

	async verify() {
		await this.ensureBlocked('Release', 'Main')
		await this.checkHeadRevision('Main', 'test.txt', 1)

		const edgeState = await this.getEdgeState('Release', 'Main')
		const conflictCl = edgeState.conflict && edgeState.conflict.change
		if (!conflictCl) {
			throw new Error('no conflict cl in edge state')
		}

		// testuser1 is not in the list -> the op is refused.
		const result = await this.performApproveRequest('Release', 'Main', conflictCl)
		if (result.statusCode !== 403) {
			throw new Error(`Approve by unauthorized user returned ${result.statusCode}, expected 403`)
		}
		await this.waitForRobomergeIdle()

		return Promise.all([
			this.ensureBlocked('Release', 'Main'),
			this.checkHeadRevision('Main', 'test.txt', 1)
		])
	}

	getEdges() : EdgeProperties[] {
		return [
		  { from: this.fullBranchName('Release'), to: this.fullBranchName('Main')
		  , approval: {
		      description: 'needs approval',
		      channelId: 'abc123',
		      block: true,
		      approverFilter: { name: 'userlist', parameters: ['testuser2'] }
		    }
		  }
		]
	}
}
