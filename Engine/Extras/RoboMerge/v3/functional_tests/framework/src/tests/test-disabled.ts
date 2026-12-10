// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { P4Util, RobomergeBranchSpec } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'


export class TestDisabled extends MultipleDevAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content')

		await this.initialPopulate()
	}

	run() {
		const mainClient = this.getClient('Main')
		return P4Util.editFileAndSubmit(mainClient, 'test.txt', 'Initial content\nSome more!')
	}

	verify() {
		return Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 2),
			this.checkHeadRevision('Dev-Perkin', 'test.txt', 2),
			this.checkHeadRevision('Dev-Pootle', 'test.txt', 1)
		])
	}

	getBranches(): RobomergeBranchSpec[] {
		const branches = super.getBranches()
		for (const branch of branches) {
			if (branch.name === this.fullBranchName('Dev-Pootle')) {
				branch.disabled = true
			}
		}
		return branches
	}
}
