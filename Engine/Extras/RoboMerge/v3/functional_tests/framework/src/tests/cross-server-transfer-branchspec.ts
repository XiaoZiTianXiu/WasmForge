// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path'
import { EdgeProperties, FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import * as System from '../system'
import { Perforce } from '../test-perforce'

const SOURCE_DEPOT = 'CSTBSA'
const TARGET_DEPOT = 'CSTBSB'
const BRANCHSPEC_NAME = 'CrossServerTransferBranchspec'

// Exercises perforce.transfer()'s branchspec support. The branchspec lives on
// the target server (B) and drives: inclusion of normal files, exclusion of a
// subpath, and a remap of one subpath to a different target path. The source
// server's depot (CSTBSA) does not exist on B, so the branchspec's source side
// uses a B-side depot as a placeholder; the mapper treats the depot specifier
// as a wildcard, so real source files under CSTBSA still match.
export class CrossServerTransferBranchspec extends FunctionalTest {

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

		// Create the branchspec on the TARGET server. The source side uses the
		// B-side depot as a placeholder (CSTBSA does not exist on B); the mapper
		// wildcards the depot. Include all, exclude excluded/, remap Content/->Assets/.
		const tgtMain = this.getStreamPath('Main', TARGET_DEPOT)
		const view = [
			`${tgtMain}/... ${tgtMain}/...`,
			`-${tgtMain}/excluded/... ${tgtMain}/excluded/...`,
			`${tgtMain}/Content/... ${tgtMain}/Assets/...`
		].join('\n\t')
		await this.p4b.branch(this.branchSpec(BRANCHSPEC_NAME, view))
	}

	async run() {
		// System.writeFile (used by P4Util.addFile) doesn't create parent dirs.
		await System.mkdir(Path.join(this.sourceClient.root, 'included'))
		await System.mkdir(Path.join(this.sourceClient.root, 'excluded'))
		await System.mkdir(Path.join(this.sourceClient.root, 'Content'))

		await P4Util.addFile(this.sourceClient, 'top.txt', 'top-content')
		await P4Util.addFile(this.sourceClient, 'included/inc1.txt', 'inc1-content')
		await P4Util.addFile(this.sourceClient, 'excluded/exc1.txt', 'exc1-content')
		await P4Util.addFile(this.sourceClient, 'Content/asset1.txt', 'asset1-content')
		await P4Util.submit(this.sourceClient, 'Branchspec CL: included, excluded, and remapped files')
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

	getEdges(): EdgeProperties[] {
		return [{
			from: SOURCE_DEPOT + 'Main',
			to: TARGET_DEPOT + 'Main',
			branchspec: BRANCHSPEC_NAME
		} as EdgeProperties]
	}

	async verify() {
		// Included files transfer with correct content
		const top = await this.targetClient.print('top.txt')
		if (!top.includes('top-content')) {
			throw new Error(`top.txt missing/wrong on B: '${top}'`)
		}
		const inc1 = await this.targetClient.print('included/inc1.txt')
		if (!inc1.includes('inc1-content')) {
			throw new Error(`included/inc1.txt missing/wrong on B: '${inc1}'`)
		}

		// Remapped file lands at Assets/, not Content/
		const remapped = await this.targetClient.print('Assets/asset1.txt')
		if (!remapped.includes('asset1-content')) {
			throw new Error(`Content/asset1.txt should have remapped to Assets/asset1.txt on B: '${remapped}'`)
		}

		const targetStream = this.getStreamPath('Main', TARGET_DEPOT)
		// Excluded file and the pre-remap path must NOT exist on B
		for (const absentPath of [`${targetStream}/excluded/exc1.txt`, `${targetStream}/Content/asset1.txt`]) {
			if (await this.existsOnB(absentPath)) {
				throw new Error(`${absentPath} unexpectedly exists on B`)
			}
		}
	}

	private async existsOnB(depotPath: string): Promise<boolean> {
		try {
			await this.p4b.fstat(depotPath)
			return true
		}
		catch (e) {
			const [, output] = e as [Error, string]
			if (typeof output === 'string' && output.indexOf('no such file(s).') >= 0) {
				return false
			}
			throw e
		}
	}
}
