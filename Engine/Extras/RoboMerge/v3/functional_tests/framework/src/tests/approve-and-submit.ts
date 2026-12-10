// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Util } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

// A blocking-approval edge shelves the change and blocks it. Approving via the
// 'approve' node op commits the change (bypassing the approval gate via the
// #approval_bypassed# flag).
export class ApproveAndSubmit extends SimpleMainAndReleaseTestBase {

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
		// Change is shelved awaiting approval; Main is untouched.
		await this.ensureBlocked('Release', 'Main')
		await this.checkHeadRevision('Main', 'test.txt', 1)

		// Approve -> Robomerge commits the change to Main.
		await this.verifyAndPerformApprove('Release', 'Main')

		return Promise.all([
			this.ensureNotBlocked('Release', 'Main'),
			this.ensureNotBlocked('Main'),
			this.checkHeadRevision('Main', 'test.txt', 2),
			// The committed revision is the approved merge, not some unrelated submit.
			this.checkDescriptionContainsEdit('Main')
		])
	}

	getEdges() : EdgeProperties[] {
		return [
		  { from: this.fullBranchName('Release'), to: this.fullBranchName('Main')
		  , approval: {
		      description: 'needs approval',
		      channelId: 'abc123',
		      block: true,
		      // usertags: the dev-mode op user (testuser1) holds the 'fte' tag, so this
		      // exercises the tag path (cache populated on the web request -> isApprover).
		      approverFilter: { name: 'usertags', parameters: ['fte'] }
		    }
		  }
		]
	}
}
