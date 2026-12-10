// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { BranchSpecDefinition, P4Util, RobomergeBranchSpec } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'


// Legacy top-level branchspec Main->Dev-Pootle would filter `Filtered_*` out.
// Setting ignoreBranchspecs=true on Main skips the forward-direction entry, so
// the branchspec is effectively absent and all files reach Dev-Pootle.
export class IgnoreBranchspecs extends MultipleDevAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()
		await this.p4.branch(this.branchSpec(
			this.testName + '_Main_to_Pootle',
			`${this.getStreamPath('Main')}/Allowed_* ${this.getStreamPath('Dev-Pootle')}/Allowed_*`))

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'Allowed_test.uasset', 'Initial content', true)
		await P4Util.addFileAndSubmit(this.getClient('Main'), 'Filtered_test.uasset', 'Initial content', true)

		await this.initialPopulate()
	}

	async run() {
		const mainClient = this.getClient('Main')
		await P4Util.editFile(mainClient, 'Allowed_test.uasset', 'Initial content\nSome more!')
		await P4Util.editFile(mainClient, 'Filtered_test.uasset', 'Initial content\nSome more!')
		await P4Util.submit(mainClient, 'Files')
	}

	async verify() {
		this.info('Ensuring legacy branchspec was ignored when ignoreBranchspecs is set on Main')

		return Promise.all([
			this.checkHeadRevision('Main', 'Allowed_test.uasset', 2),
			this.checkHeadRevision('Main', 'Filtered_test.uasset', 2),
			this.checkHeadRevision('Dev-Perkin', 'Allowed_test.uasset', 2),
			this.checkHeadRevision('Dev-Perkin', 'Filtered_test.uasset', 2),
			this.checkHeadRevision('Dev-Pootle', 'Allowed_test.uasset', 2),
			this.checkHeadRevision('Dev-Pootle', 'Filtered_test.uasset', 2)
		])
	}

	getBranchspecs(): BranchSpecDefinition[] {
		return [{
			name: this.testName + '_Main_to_Pootle',
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Pootle')
		}]
	}

	getBranches(): RobomergeBranchSpec[] {
		const branches = super.getBranches()
		for (const branch of branches) {
			if (branch.name === this.fullBranchName('Main')) {
				branch.ignoreBranchspecs = true
			}
		}
		return branches
	}
}
