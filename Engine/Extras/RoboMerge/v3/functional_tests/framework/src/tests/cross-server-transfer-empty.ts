// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path'
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import * as System from '../system'
import { Perforce } from '../test-perforce'

const SOURCE_DEPOT = 'CSTEmptyA'
const TARGET_DEPOT = 'CSTEmptyB'

// Exercises the degenerate case of perforce.transfer(): a source CL whose files ALL map
// outside the target view, so the transfer opens ZERO files on B. transfer() must recognise
// this and skip the change (edgebot.ts, mirroring integrate()'s no_files path) rather than
// submit an empty CL -- an empty submit fails "No files to submit." and used to surface as a
// bogus 'Commit failure' block. If the edge blocked on the empty CL, the later in-view CL
// below would never reach B, so its presence is the regression assertion.
export class CrossServerTransferEmpty extends FunctionalTest {

	private sourceClient: P4Client
	private targetClient: P4Client

	private readonly sourceStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: SOURCE_DEPOT
	}
	private readonly targetStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: TARGET_DEPOT,
		paths: ['exclude excluded/...']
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
		// System.writeFile (used by P4Util.addFile) doesn't create parent dirs -- pre-create.
		await System.mkdir(Path.join(this.sourceClient.root, 'excluded'))

		// CL 1: only excluded/ files. Every file maps outside the target view, so the
		// transfer opens nothing on B -- the empty-CL case this test guards.
		await P4Util.addFile(this.sourceClient, 'excluded/exc1.txt', 'exc1-content')
		await P4Util.addFile(this.sourceClient, 'excluded/exc2.txt', 'exc2-content')
		await P4Util.submit(this.sourceClient, 'All-excluded CL: nothing maps to B')

		// CL 2: an in-view file. Only reaches B if the edge advanced past the empty CL 1.
		await P4Util.addFileAndSubmit(this.sourceClient, 'followup.txt', 'followup-content')
	}

	getBranches(): RobomergeBranchSpec[] {
		return [{
			streamDepot: SOURCE_DEPOT,
			name: SOURCE_DEPOT + 'Main',
			streamName: 'Main',
			flowsTo: [TARGET_DEPOT + 'Main'],
			forceAll: true
		}, {
			streamDepot: TARGET_DEPOT,
			name: TARGET_DEPOT + 'Main',
			streamName: 'Main',
			streamServer: 'serverB',
			flowsTo: []
		}]
	}

	async verify() {
		// The in-view follow-up must be on B. If the empty CL had blocked the edge, the
		// edge would be paused and this file would never have transferred.
		const followup = await this.targetClient.print('followup.txt')
		if (!followup.includes('followup-content')) {
			throw new Error(`followup.txt missing/wrong on B (edge likely blocked on the empty CL): '${followup}'`)
		}

		// The excluded files must never appear on B.
		const targetStream = this.getStreamPath('Main', TARGET_DEPOT)
		for (const excludedPath of [`${targetStream}/excluded/exc1.txt`, `${targetStream}/excluded/exc2.txt`]) {
			let exists = true
			try {
				await this.p4b.fstat(excludedPath)
			}
			catch (e) {
				const [, output] = e as [Error, string]
				if (typeof output === 'string' && output.indexOf('no such file(s).') >= 0) {
					exists = false
				}
			}
			if (exists) {
				throw new Error(`${excludedPath} unexpectedly exists on B`)
			}
		}
	}
}
