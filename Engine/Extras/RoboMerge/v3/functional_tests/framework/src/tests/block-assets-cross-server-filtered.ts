// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import { Perforce } from '../test-perforce'

const SOURCE_DEPOT = 'CSBlockFiltA'
const TARGET_DEPOT = 'CSBlockFiltB'

// Cross-server block-asset route where the asset is excluded by B's view. transfer() keys on
// what actually opens on B, not source-side presence: the asset never opens, so the edge must
// NOT block, and the in-view file in the same CL must reach B.
export class BlockAssetsCrossServerFiltered extends FunctionalTest {

	private sourceClient: P4Client
	private targetClient: P4Client

	private readonly sourceStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: SOURCE_DEPOT
	}
	private readonly targetStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: TARGET_DEPOT, paths: ['exclude test.uasset']
	}

	constructor(p4: Perforce, private readonly p4b: Perforce) {
		super(p4)

		this.sourceClient = this.p4Client('testuser1', 'Main', SOURCE_DEPOT)

		const targetWorkspaceName = this.workspaceName('testuser1', 'Main_B')
		this.targetClient = new P4Client(this.p4b, 'testuser1',
			targetWorkspaceName,
			WORKSPACES_ROOT + targetWorkspaceName,
			this.getStreamPath('Main', TARGET_DEPOT), 'Main')
	}

	async setup() {
		await this.p4.depot('stream', this.depotSpec(SOURCE_DEPOT))
		await this.p4.stream(this.streamSpec(this.sourceStream))
		await this.sourceClient.create(P4Util.specForClient(this.sourceClient))
		await P4Util.addFileAndSubmit(this.sourceClient, 'placeholder.txt', 'Stream placeholder')

		await this.p4b.depot('stream', this.depotSpec(TARGET_DEPOT))
		await this.p4b.stream(this.streamSpec(this.targetStream))
		await this.targetClient.create(P4Util.specForClient(this.targetClient))
		await P4Util.addFileAndSubmit(this.targetClient, 'placeholder.txt', 'Stream placeholder')
	}

	async run() {
		// One CL: an in-view file and an asset that B's view excludes. Only the asset would be
		// disallowed, but it never opens on B, so the change must transfer and not block.
		await P4Util.addFile(this.sourceClient, 'goodfile.txt', 'good-content')
		await P4Util.addFile(this.sourceClient, 'test.uasset', 'asset-content', true)
		await P4Util.submit(this.sourceClient, 'in-view file + out-of-view asset')
	}

	getBranches(): RobomergeBranchSpec[] {
		const source: RobomergeBranchSpec = {
			streamDepot: SOURCE_DEPOT,
			name: SOURCE_DEPOT + 'Main',
			streamName: 'Main',
			flowsTo: [TARGET_DEPOT + 'Main'],
			forceAll: true
		}
		source.blockAssetFlow = [TARGET_DEPOT + 'Main']
		return [source, {
			streamDepot: TARGET_DEPOT,
			name: TARGET_DEPOT + 'Main',
			streamName: 'Main',
			streamServer: 'serverB',
			flowsTo: []
		}]
	}

	async verify() {
		// The in-view file must reach B -- proves the edge transferred and did not block.
		const good = await this.targetClient.print('goodfile.txt')
		if (!good.includes('good-content')) {
			throw new Error(`goodfile.txt missing/wrong on B -- edge blocked or never ran: '${good}'`)
		}

		// The excluded asset must never appear on B.
		const assetPath = `${this.getStreamPath('Main', TARGET_DEPOT)}/test.uasset`
		let exists = true
		try {
			await this.p4b.fstat(assetPath)
		}
		catch (e) {
			const [, output] = e as [Error, string]
			if (typeof output === 'string' && output.indexOf('no such file(s).') >= 0) {
				exists = false
			}
		}
		if (exists) {
			throw new Error(`${assetPath} unexpectedly exists on B`)
		}
	}
}
