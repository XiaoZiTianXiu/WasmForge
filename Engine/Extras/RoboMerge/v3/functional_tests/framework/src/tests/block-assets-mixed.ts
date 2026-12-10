// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Util, Stream } from '../framework'

const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Pootle', streamType: 'development', parent: 'Main'},
	{name: 'Dev-Perkin', streamType: 'development', parent: 'Main', paths: ['exclude filtered.uasset']}
]


// One asset excluded by the edge view, one that maps, in the same CL: must still block.
// Guards against the view check over-suppressing when only some assets are filtered out.
export class BlockAssetsMixed extends FunctionalTest {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'filtered.uasset', 'Initial content', true)
		await P4Util.addFileAndSubmit(this.getClient('Main'), 'mapped.uasset', 'Initial content', true)

		const desc = 'Initial branch of files from Main'
		await Promise.all([
			this.p4.populate(this.getStreamPath('Dev-Perkin'), desc),
			this.p4.populate(this.getStreamPath('Dev-Pootle'), desc)
		])
	}

	async run() {
		const main = this.getClient('Main')
		await P4Util.editFile(main, 'filtered.uasset', 'New content')
		await P4Util.editFile(main, 'mapped.uasset', 'New content')
		await P4Util.submit(main, 'Edit filtered and mapped assets in one CL')
	}

	verify() {
		return Promise.all([
			this.checkHeadRevision('Main', 'mapped.uasset', 2),
			this.checkHeadRevision('Dev-Pootle', 'mapped.uasset', 2),
			// mapped.uasset maps onto Dev-Perkin's view -> block despite filtered.uasset being excluded
			this.checkHeadRevision('Dev-Perkin', 'mapped.uasset', 1),
			this.ensureBlocked('Main', 'Dev-Perkin'),
			this.ensureNotBlocked('Main', 'Dev-Pootle')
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
