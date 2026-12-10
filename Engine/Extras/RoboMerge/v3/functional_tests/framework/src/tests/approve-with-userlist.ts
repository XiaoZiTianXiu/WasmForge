// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Util } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

// Approver authorization via the 'userlist' filter (usernames listed inline). The
// functional-test op user is testuser1 (ROBO_DEV_MODE_USER), so it is in the list and
// the approve succeeds. A user absent from the list would get a 403 instead.
export class ApproveWithUserList extends SimpleMainAndReleaseTestBase {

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

		// Approve as testuser1 (in the user list) -> Robomerge commits to Main.
		await this.verifyAndPerformApprove('Release', 'Main')

		return Promise.all([
			this.ensureNotBlocked('Release', 'Main'),
			this.ensureNotBlocked('Main'),
			this.checkHeadRevision('Main', 'test.txt', 2),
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
		      approverFilter: { name: 'userlist', parameters: ['testuser1'] }
		    }
		  }
		]
	}
}
