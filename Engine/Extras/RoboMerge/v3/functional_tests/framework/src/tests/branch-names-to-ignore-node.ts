// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { P4Client, P4Util, RobomergeBranchSpec } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

// Surgical counterpart to IgnoreUnknownTargetsNode: instead of dropping every
// unknown target, a per-node branchNamesToIgnore list drops only the named
// branch(es), so that specific directive doesn't block the node with a syntax
// error. Other unknown names still block (covered by SyntaxErrorOnUnknownBranch).
const TEXT_FILENAME = 'test.txt'
export class BranchNamesToIgnoreNode extends SimpleMainAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, 'Initial content')

		await this.initialPopulate()
	}

	getBranches() {
		const branches = super.getBranches()
		const main = branches.find(b => b.streamName === 'Main')! as RobomergeBranchSpec
		main.branchNamesToIgnore = ['ignoredbranch']
		return branches
	}

	async run() {
		// targets an unknown branch that is in this node's branchNamesToIgnore -- dropped silently
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'ignored target')
		await P4Util.submit(this.mainClient, `Edit targeting an ignored branch\n#robomerge[${this.botName}] ignoredbranch`)
	}

	verify() {
		// the ignored directive should not have produced a syntax-error blockage
		return Promise.all([this.ensureNotBlocked('Main'), this.ensureNotBlocked('Release')])
	}

	private mainClient!: P4Client
}
