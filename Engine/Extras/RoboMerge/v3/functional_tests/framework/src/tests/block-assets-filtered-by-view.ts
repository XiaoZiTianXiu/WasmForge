// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Util, Stream } from '../framework'

const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Pootle', streamType: 'development', parent: 'Main'},
	// Dev-Perkin is the block-asset target and excludes test.uasset from its view
	{name: 'Dev-Perkin', streamType: 'development', parent: 'Main', paths: ['exclude test.uasset']}
]


// An asset the block-asset edge's view filters out must not trip a disallowed-files block.
// The check previews the integrate through the edge view, so an excluded asset doesn't
// count -- only assets that actually map to the route do.
export class BlockAssetsFilteredByView extends FunctionalTest {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		// placeholder.txt is not excluded, so Dev-Perkin has something to populate
		await P4Util.addFileAndSubmit(this.getClient('Main'), 'placeholder.txt', 'Initial content')
		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.uasset', 'Initial content', true)

		const desc = 'Initial branch of files from Main'
		await Promise.all([
			this.p4.populate(this.getStreamPath('Dev-Perkin'), desc),
			this.p4.populate(this.getStreamPath('Dev-Pootle'), desc)
		])
	}

	async run() {
		const main = this.getClient('Main')
		await P4Util.editFile(main, 'placeholder.txt', 'New content')
		await P4Util.editFile(main, 'test.uasset', 'New content')
		await P4Util.submit(main, 'Edit code file and excluded asset in one CL')
	}

	verify() {
		return Promise.all([
			this.checkHeadRevision('Main', 'test.uasset', 2),
			this.checkHeadRevision('Dev-Pootle', 'test.uasset', 2),
			// Dev-Perkin excludes the asset -> it never maps
			this.checkHeadRevision('Dev-Perkin', 'test.uasset', 0),
			// but the code file in the same CL does flow, proving the edge processed the CL
			this.checkHeadRevision('Dev-Perkin', 'placeholder.txt', 2),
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
}
