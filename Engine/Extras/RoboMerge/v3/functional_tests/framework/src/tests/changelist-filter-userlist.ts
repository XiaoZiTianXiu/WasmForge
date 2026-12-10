// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Util } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'


// The 'userlist' filter (added for approver lists) is a general changelist filter too:
// usernames are listed inline as parameters. testuser1's submission blocks the filtered
// Main->Dev-Pootle edge (author not in the list); Main->Dev-Perkin (no filter) integrates.
export class ChangelistFilterUserList extends MultipleDevAndReleaseTestBase {

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()

		const mainClient = this.getClient('Main')
		await P4Util.addFile(mainClient, 'test.txt', 'Initial content')
		await P4Util.submit(mainClient, 'Initial file')

		await this.initialPopulate()
	}

	async run() {
		const mainClient = this.getClient('Main')
		await P4Util.editFileAndSubmit(mainClient, 'test.txt', 'Initial content\nSome more!')
	}

	async verify() {
		this.info('Ensuring userlist filter blocks Dev-Pootle but lets Dev-Perkin integrate')

		return Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 2),
			this.checkHeadRevision('Dev-Perkin', 'test.txt', 2),
			this.checkHeadRevision('Dev-Pootle', 'test.txt', 1),
			this.ensureBlocked('Main', 'Dev-Pootle')
		])
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Pootle'),
			changelistFilter: {
				name: 'userlist',
				mode: 'AllowOrBlock',
				parameters: ['testuser2']
			}
		}]
	}
}
