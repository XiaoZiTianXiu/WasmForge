// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path'
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import * as System from '../system'
import { Perforce } from '../test-perforce'

const SOURCE_DEPOT = 'CSTViewA'
const TARGET_DEPOT = 'CSTViewB'

// Exercises perforce.transfer()'s targetFilter (perforce.ts:1138-1181), which silently drops
// files outside the target stream's view BEFORE building the p4 add/sync batch. The expected
// behavior is: included files transfer cleanly, excluded files are silently filtered, and the
// edge does NOT block. This is the only test that actually exercises the targetFilter path.
export class CrossServerTransferViewExclusion extends FunctionalTest {

	private sourceClient: P4Client
	private targetClient: P4Client

	private readonly sourceStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: SOURCE_DEPOT
	}
	private readonly targetStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: TARGET_DEPOT,
		// share ... is added by default by streamSpec(); the framework's Paths joiner uses
		// '\n\t' as a separator, so each additional path is just the spec line without any
		// prefix (matches the pattern in respect-stream-path.ts).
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
		// System.writeFile (used by P4Util.addFile) doesn't create parent dirs — pre-create.
		await System.mkdir(Path.join(this.sourceClient.root, 'included'))
		await System.mkdir(Path.join(this.sourceClient.root, 'excluded'))

		// Submit a CL on A with files in BOTH included/ and excluded/ subpaths
		await P4Util.addFile(this.sourceClient, 'included/inc1.txt', 'inc1-content')
		await P4Util.addFile(this.sourceClient, 'included/inc2.txt', 'inc2-content')
		await P4Util.addFile(this.sourceClient, 'excluded/exc1.txt', 'exc1-content')
		await P4Util.addFile(this.sourceClient, 'excluded/exc2.txt', 'exc2-content')
		await P4Util.submit(this.sourceClient, 'Mixed CL: included and excluded files')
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
		// We don't call ensureNotBlocked here: that helper calls fullBranchName('Main'),
		// which would yield 'CrossServerTransferViewExclusionMain' — but our actual branch
		// name in the branchmap is SOURCE_DEPOT + 'Main' = 'CSTViewAMain'. The successful
		// content checks below imply the edge processed without blocking; if the edge had
		// blocked, included/ files wouldn't be on B.

		// Included files appear on B with correct content
		const inc1 = await this.targetClient.print('included/inc1.txt')
		if (!inc1.includes('inc1-content')) {
			throw new Error(`included/inc1.txt missing/wrong on B: '${inc1}'`)
		}
		const inc2 = await this.targetClient.print('included/inc2.txt')
		if (!inc2.includes('inc2-content')) {
			throw new Error(`included/inc2.txt missing/wrong on B: '${inc2}'`)
		}

		// Excluded files must NOT exist on B (filtered client-side by targetFilter)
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
				throw new Error(`${excludedPath} unexpectedly exists on B — view exclusion didn't filter it`)
			}
		}
	}
}
