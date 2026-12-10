// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, FunctionalTest, P4Util, Stream } from '../framework'

const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Pootle', streamType: 'development', parent: 'Main'},
	{name: 'Dev-Perkin', streamType: 'development', parent: 'Main'}
]


// A paused block-asset edge must not get a disallowed-files block from auto-flow.
// The node keeps scanning changes for its live siblings, so the asset check runs;
// it must skip the paused edge (the CL is re-evaluated once the edge is available).
export class BlockAssetsPausedEdge extends FunctionalTest {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.uasset', 'Initial content', true)

		const desc = 'Initial branch of files from Main'
		await Promise.all([
			this.p4.populate(this.getStreamPath('Dev-Perkin'), desc),
			this.p4.populate(this.getStreamPath('Dev-Pootle'), desc)
		])
	}

	async run() {
		await P4Util.editFileAndSubmit(this.getClient('Main'), 'test.uasset', 'New content')
	}

	verify() {
		return Promise.all([
			this.checkHeadRevision('Main', 'test.uasset', 2),
			// live normal edge flows the asset
			this.checkHeadRevision('Dev-Pootle', 'test.uasset', 2),
			// paused block-asset edge doesn't integrate...
			this.checkHeadRevision('Dev-Perkin', 'test.uasset', 1),
			// ...and must not be blocked by the disallowed-files auto-check
			this.ensureNotBlocked('Main', 'Dev-Perkin')
		])
	}

	getBranches() {
		const mainDef = this.makeForceAllBranchDef('Main', ['Dev-Perkin', 'Dev-Pootle'])
		mainDef.blockAssetFlow = [this.fullBranchName('Dev-Perkin')]
		return [
			mainDef,
			this.makeForceAllBranchDef('Dev-Perkin', []),
			this.makeForceAllBranchDef('Dev-Pootle', [])
		]
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Perkin'),
			forcePause: true
		}]
	}
}
