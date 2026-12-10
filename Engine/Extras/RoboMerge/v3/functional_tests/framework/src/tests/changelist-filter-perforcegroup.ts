// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Util } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'


// perforcegroup filter blocks integrations from authors not in the named p4 group
// (with memberType=users). testuser1 isn't a member, so Main->Dev-Pootle blocks;
// Main->Dev-Perkin (no filter) integrates normally.
export class ChangelistFilterPerforceGroup extends MultipleDevAndReleaseTestBase {

	private get groupName() {
		return this.testName + '_allowed'
	}

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()

		await this.p4.group(P4Util.specFormat(
			['Group', this.groupName],
			['Owners', '\n\troot'],
			['Users', '\n\ttestuser2']
		))

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content')

		await this.initialPopulate()
	}

	async run() {
		const mainClient = this.getClient('Main')
		await P4Util.editFileAndSubmit(mainClient, 'test.txt', 'Initial content\nSome more!')
	}

	async verify() {
		this.info('Ensuring perforcegroup filter blocks Dev-Pootle but lets Dev-Perkin integrate')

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
				name: 'perforcegroup',
				mode: 'AllowOrBlock',
				parameters: [this.groupName, 'users']
			}
		}]
	}
}
