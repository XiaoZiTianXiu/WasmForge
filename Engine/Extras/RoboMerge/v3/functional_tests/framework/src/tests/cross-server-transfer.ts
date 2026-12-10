// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import { Perforce } from '../test-perforce'

const SOURCE_DEPOT = 'CrossServerTransferA'
const TARGET_DEPOT = 'CrossServerTransferB'

const NUM_BULK_FILES = 120        // > FILES_PER_ACTION (100) — crosses chunk boundary
const NUM_PHASE_B_EDITS = 5
const PHASE_B_DELETED_INDEX = NUM_BULK_FILES   // delete the last bulk-added file
const PHASE_C_EDIT_INDEX = 50

export class CrossServerTransfer extends FunctionalTest {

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

		// Build the target client manually — it points at p4b, not p4. We do NOT register it
		// via this.p4Client(), which would put it in the framework's clients map; the idle
		// check in framework.ts iterates that map calling client.changes(), and we want it
		// unaware of server B (the source on A drives idle determination).
		const targetWorkspaceName = this.workspaceName('testuser1', 'Main_B')
		this.targetClient = new P4Client(this.p4b, 'testuser1',
			targetWorkspaceName,
			WORKSPACES_ROOT + targetWorkspaceName,
			this.getStreamPath('Main', TARGET_DEPOT), 'Main')
	}

	async setup() {
		// Server A: depot, stream, workspace, placeholder
		await this.p4.depot('stream', this.depotSpec(SOURCE_DEPOT))
		await this.p4.stream(this.streamSpec(this.sourceStream))
		await this.sourceClient.create(P4Util.specForClient(this.sourceClient))
		await P4Util.addFileAndSubmit(this.sourceClient, 'placeholder.txt', 'Stream placeholder')

		// Server B: depot, stream, workspace, placeholder. The placeholder isn't transferred
		// from A — it's submitted directly so the stream isn't empty before robomerge starts.
		await this.p4b.depot('stream', this.depotSpec(TARGET_DEPOT))
		await this.p4b.stream(this.streamSpec(this.targetStream))
		await this.targetClient.create(P4Util.specForClient(this.targetClient))
		await P4Util.addFileAndSubmit(this.targetClient, 'placeholder.txt', 'Stream placeholder')
	}

	async run() {
		// Phase A — bulk adds. Per-file unique content lets verify() detect content swaps.
		for (let i = 1; i <= NUM_BULK_FILES; ++i) {
			await P4Util.addFile(this.sourceClient, `addfile_${i}.txt`, `unique-content-${i}`)
		}
		await P4Util.submit(this.sourceClient, `Phase A: ${NUM_BULK_FILES} bulk adds`)

		// Phase B — mixed CL: edits + delete + binary add in one submit
		for (let i = 1; i <= NUM_PHASE_B_EDITS; ++i) {
			await P4Util.editFile(this.sourceClient, `addfile_${i}.txt`, `edited-content-${i}`)
		}
		await this.sourceClient.delete(`addfile_${PHASE_B_DELETED_INDEX}.txt`)
		// Use printable content even for the binary-typed file. System.writeFile uses 'ascii'
		// encoding which mangles bytes outside 0x00-0x7f; the binary type flag is what we're
		// actually testing (filetype propagation through the add bucket key).
		await P4Util.addFile(this.sourceClient, 'binary.bin', 'binary-marker-content', /*binary*/ true)
		await P4Util.submit(this.sourceClient, 'Phase B: edits + delete + binary add')

		// Phase C — single edit. Sanity baseline; this path never had the swap bug.
		await P4Util.editFileAndSubmit(this.sourceClient,
			`addfile_${PHASE_C_EDIT_INDEX}.txt`, 'phase-c-edit')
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
			streamServer: 'serverB',  // forces edgebot.onSubmittedChange → transfer() instead of integrate()
			flowsTo: []
		}]
	}

	async verify() {
		// Head revisions on B for files 1..NUM_BULK_FILES-1 (NUM_BULK_FILES is deleted in Phase B)
		for (let i = 1; i <= NUM_BULK_FILES - 1; ++i) {
			let expectedRev: number
			if (i <= NUM_PHASE_B_EDITS) {
				// Files 1..5: initial add + Phase B edit (and file 50 isn't in this range)
				expectedRev = 2
			}
			else if (i === PHASE_C_EDIT_INDEX) {
				// File 50: initial add + Phase C edit (Phase B doesn't touch it)
				expectedRev = 2
			}
			else {
				expectedRev = 1
			}
			await this.checkHeadRevisionOnServerB(`addfile_${i}.txt`, expectedRev)
		}
		await this.checkHeadRevisionOnServerB('binary.bin', 1)

		// Content checks — the regression test for the swap bug. If pairBySync ever pairs
		// source X's content with target Y's path, these mismatches will catch it.
		for (let i = 1; i <= NUM_PHASE_B_EDITS; ++i) {
			await this.checkContentOnServerB(`addfile_${i}.txt`, `edited-content-${i}`)
		}
		for (let i = NUM_PHASE_B_EDITS + 1; i <= NUM_BULK_FILES - 1; ++i) {
			const expected = (i === PHASE_C_EDIT_INDEX) ? 'phase-c-edit' : `unique-content-${i}`
			await this.checkContentOnServerB(`addfile_${i}.txt`, expected)
		}
		await this.checkContentOnServerB('binary.bin', 'binary-marker-content')
	}

	private async checkHeadRevisionOnServerB(filename: string, expectedRev: number) {
		const depotPath = `${this.getStreamPath('Main', TARGET_DEPOT)}/${filename}`
		const stat = await this.p4b.fstat(depotPath)
		const rev = parseInt(stat.split(' ')[2])
		if (rev !== expectedRev) {
			throw new Error(`${depotPath}: expected rev ${expectedRev}, got ${rev}`)
		}
	}

	private async checkContentOnServerB(filename: string, expectedContent: string) {
		const content = await this.targetClient.print(filename)
		if (!content.includes(expectedContent)) {
			throw new Error(
				`Content mismatch on B for ${filename}: expected to contain '${expectedContent}', got '${content}'`)
		}
	}
}
