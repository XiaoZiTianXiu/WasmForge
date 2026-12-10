// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, P4Util } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'


// Allowlist filter reads an ini file in the depot and blocks integrations from
// authors not in the section's `allowlist`. testuser1's submission must block
// the Main->Dev-Pootle edge; Main->Dev-Perkin (no filter) must integrate normally.
export class ChangelistFilterAllowlist extends MultipleDevAndReleaseTestBase {

	private get allowlistPath() {
		return `${this.getStreamPath('Main')}/allowlist.ini`
	}

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()

		const mainClient = this.getClient('Main')
		await P4Util.addFile(mainClient, 'allowlist.ini', '[allowed]\nallowlist=testuser2')
		await P4Util.addFile(mainClient, 'test.txt', 'Initial content')
		await P4Util.submit(mainClient, 'Initial files')

		await this.initialPopulate()
	}

	async run() {
		const mainClient = this.getClient('Main')
		await P4Util.editFileAndSubmit(mainClient, 'test.txt', 'Initial content\nSome more!')
	}

	async verify() {
		this.info('Ensuring allowlist filter blocks Dev-Pootle but lets Dev-Perkin integrate')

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
				name: 'allowlist',
				mode: 'AllowOrBlock',
				parameters: [this.allowlistPath, 'allowed']
			}
		}]
	}
}
