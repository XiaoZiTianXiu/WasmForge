// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { P4Client, P4Util, RobomergeBranchSpec } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'

// Inverse of SyntaxErrorOnUnknownBranch: with ignoreUnknownTargets set on the source
// node, directives that reference an unknown branch or an unknown bot are dropped
// silently instead of blocking the node with a syntax error.
const TEXT_FILENAME = 'test.txt'
export class IgnoreUnknownTargetsNode extends SimpleMainAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, 'Initial content')

		await this.initialPopulate()
	}

	getBranches() {
		const branches = super.getBranches()
		// flag lives on the node whose changes carry the directives
		const main = branches.find(b => b.streamName === 'Main')! as RobomergeBranchSpec
		main.ignoreUnknownTargets = true
		return branches
	}

	async run() {
		// unknown branch on this bot -- would hit "Unable to find branch"
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'unknown branch')
		await P4Util.submit(this.mainClient, `Edit targeting an unknown branch\n#robomerge[${this.botName}] somebranch`)

		// unknown bot -- would hit "Bot not found in ubergraph"
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'unknown bot')
		await P4Util.submit(this.mainClient, 'Edit targeting an unknown bot\n#robomerge[nosuchbot] Main')
	}

	verify() {
		// neither directive should have produced a syntax-error blockage
		return Promise.all([this.ensureNotBlocked('Main'), this.ensureNotBlocked('Release')])
	}

	private mainClient!: P4Client
}
