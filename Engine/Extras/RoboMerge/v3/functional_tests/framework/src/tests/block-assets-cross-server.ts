// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import { Perforce } from '../test-perforce'

const SOURCE_DEPOT = 'CSBlockA'
const TARGET_DEPOT = 'CSBlockB'

// Cross-server block-asset route. transfer() can't preview the target view, so the block
// happens after the transfer opens files: an asset that lands on B is reverted and the edge
// blocks. CL 2 (a non-asset file) must NOT reach B -- if it did, the edge wasn't blocked.
export class BlockAssetsCrossServer extends FunctionalTest {

	private sourceClient: P4Client
	private targetClient: P4Client

	private readonly sourceStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: SOURCE_DEPOT
	}
	private readonly targetStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: TARGET_DEPOT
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
		// CL 1: a non-asset file. Must reach B -- proves the edge is alive (positive control).
		await P4Util.addFileAndSubmit(this.sourceClient, 'before.txt', 'before-content')
		// CL 2: an asset. It maps onto B, so transfer() must revert it and block the edge.
		await P4Util.addFileAndSubmit(this.sourceClient, 'test.uasset', 'asset-content', true)
		// CL 3: a non-asset file. Must NOT reach B -- the edge should be blocked on CL 2.
		await P4Util.addFileAndSubmit(this.sourceClient, 'after.txt', 'after-content')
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
		// Positive control: the pre-asset file must have transferred, or the test proves nothing.
		const before = await this.targetClient.print('before.txt')
		if (!before.includes('before-content')) {
			throw new Error(`before.txt missing/wrong on B -- edge never ran, test is vacuous: '${before}'`)
		}

		// The asset must have been reverted, and the edge blocked so after.txt never transferred.
		const targetStream = this.getStreamPath('Main', TARGET_DEPOT)
		for (const [path, label] of [[`${targetStream}/test.uasset`, 'asset'], [`${targetStream}/after.txt`, 'post-block file (edge should have blocked)']]) {
			let exists = true
			try {
				await this.p4b.fstat(path)
			}
			catch (e) {
				const [, output] = e as [Error, string]
				if (typeof output === 'string' && output.indexOf('no such file(s).') >= 0) {
					exists = false
				}
			}
			if (exists) {
				throw new Error(`${path} unexpectedly exists on B (${label})`)
			}
		}
	}
}
