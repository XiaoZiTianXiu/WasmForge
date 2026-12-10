// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Util } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'

export class TestTerminal extends MultipleDevAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content')

		await this.initialPopulate()
	}

	run() {
		const r1client = this.getClient('Release-1.0')
		return r1client.sync()
			.then(() => P4Util.editFileAndSubmit(r1client, 'test.txt', 'Initial content\nSome more!'))
	}

	verify() {
		return Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 2),
			this.checkHeadRevision('Release-2.0', 'test.txt', 2),
			this.checkHeadRevision('Dev-Perkin', 'test.txt', 1),
			this.checkHeadRevision('Dev-Pootle', 'test.txt', 1)
		])
	}

	getEdges(): EdgeProperties[] {
		return [
		  { from: this.fullBranchName('Release-2.0'), to: this.fullBranchName('Main')
		  , terminal: true
		  }
		]
	}
}
