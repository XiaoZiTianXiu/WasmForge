// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path'
import { P4Util, RobomergeBranchSpec } from '../framework'
import { MultipleDevAndReleaseTestBase } from '../MultipleDevAndReleaseTestBase'
import * as System from '../system'


export class TestRootPath extends MultipleDevAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces()

		const mainClient = this.getClient('Main')
		await System.mkdir(Path.join(mainClient.root, 'SubDir'))
		await P4Util.addFile(mainClient, 'SubDir/inside.txt', 'Initial content')
		await P4Util.addFile(mainClient, 'outside.txt', 'Initial content')
		await P4Util.submit(mainClient, 'Adding initial files')

		await this.initialPopulate()
	}

	async run() {
		const mainClient = this.getClient('Main')
		await P4Util.editFileAndSubmit(mainClient, 'SubDir/inside.txt', 'Updated inside content')
		await P4Util.editFileAndSubmit(mainClient, 'outside.txt', 'Updated outside content')
	}

	verify() {
		return Promise.all([
			this.checkHeadRevision('Main', 'SubDir/inside.txt', 2),
			this.checkHeadRevision('Main', 'outside.txt', 2),
			this.checkHeadRevision('Dev-Perkin', 'SubDir/inside.txt', 2),
			this.checkHeadRevision('Dev-Perkin', 'outside.txt', 1),
			this.checkHeadRevision('Dev-Pootle', 'SubDir/inside.txt', 2),
			this.checkHeadRevision('Dev-Pootle', 'outside.txt', 1)
		])
	}

	getBranches(): RobomergeBranchSpec[] {
		const branches = super.getBranches()
		for (const branch of branches) {
			if (branch.name === this.fullBranchName('Main')) {
				branch.streamSubpath = '/SubDir/...'
			}
		}
		return branches
	}
}
