// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { P4Util, RobomergeBranchSpec } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'


// Node-level additionalSlackChannelForBlockages / postMessagesToAdditionalChannelOnly
// propagate to every outgoing edge of the source node. With "post only" set, the
// default bot channel must NOT see the conflict messages.
export class PostToAdditionalChannelNode extends MultipleDevAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.uasset', 'Initial content', true)
		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test2.uasset', 'Initial content', true)

		await this.initialPopulate()
	}

	async run() {
		await Promise.all(['Dev-Perkin']
			.map(branchName => this.getClient(branchName))
			.map(client => client.sync()
				.then(() => P4Util.editFileAndSubmit(client, 'test.uasset', 'Different content')))
		)

		await Promise.all(['Dev-Pootle']
			.map(branchName => this.getClient(branchName))
			.map(client => client.sync()
				.then(() => P4Util.editFileAndSubmit(client, 'test2.uasset', 'Different content')))
		)

		const r1client = this.getClient('Release-1.0')
		await r1client.sync()
		await P4Util.editFileAndSubmit(r1client, 'test.uasset', 'Initial content\nSome more!')
		await P4Util.editFileAndSubmit(r1client, 'test2.uasset', 'Initial content\nSome more!')
	}

	async verify() {
		this.info(`Ensuring node-level additional channel applies to all outgoing edges`)

		await Promise.all([
			this.ensureConflictMessagePostedToSlack('Main', 'Dev-Perkin', 'nodechannel'),
			this.ensureConflictMessagePostedToSlack('Main', 'Dev-Pootle', 'nodechannel'),
			this.ensureNoConflictMessagePostedToSlack('Main', 'Dev-Perkin'),
			this.ensureNoConflictMessagePostedToSlack('Main', 'Dev-Pootle')
		])
	}

	getBranches(): RobomergeBranchSpec[] {
		const branches = super.getBranches()
		for (const branch of branches) {
			if (branch.name === this.fullBranchName('Main')) {
				branch.additionalSlackChannelForBlockages = 'nodechannel'
				branch.postMessagesToAdditionalChannelOnly = true
			}
		}
		return branches
	}
}
