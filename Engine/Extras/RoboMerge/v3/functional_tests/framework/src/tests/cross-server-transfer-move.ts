// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import { Perforce } from '../test-perforce'

const SOURCE_DEPOT = 'CSTMoveA'
const TARGET_DEPOT = 'CSTMoveB'

const ORIGINAL_NAME = 'original.txt'
const RENAMED_NAME = 'renamed.txt'
const CONTENT = 'move-test-content'

// Exercises perforce.transfer()'s 'move' branch (perforce.ts:1298-1316), which is structurally
// distinct from add/edit: processes one file per promise, uses p4 integrated on the source to
// look up the move/add pair from a move/delete record.
export class CrossServerTransferMove extends FunctionalTest {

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
		// Server A
		await this.p4.depot('stream', this.depotSpec(SOURCE_DEPOT))
		await this.p4.stream(this.streamSpec(this.sourceStream))
		await this.sourceClient.create(P4Util.specForClient(this.sourceClient))
		await P4Util.addFileAndSubmit(this.sourceClient, ORIGINAL_NAME, CONTENT)

		// Server B — pre-seed original.txt directly. Robomerge starts watching the edge from
		// A's current head, so the initial-add CL on A would NOT have been transferred. The
		// move CL produced in run() requires original.txt to exist on B for `p4 move` to work.
		await this.p4b.depot('stream', this.depotSpec(TARGET_DEPOT))
		await this.p4b.stream(this.streamSpec(this.targetStream))
		await this.targetClient.create(P4Util.specForClient(this.targetClient))
		await P4Util.addFileAndSubmit(this.targetClient, ORIGINAL_NAME, CONTENT)
	}

	async run() {
		// Single CL containing move/delete + move/add records
		await P4Util.moveFileAndSubmit(this.sourceClient, ORIGINAL_NAME, RENAMED_NAME)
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
		// renamed.txt should exist on B with the original content (move/add propagated)
		const renamedContent = await this.targetClient.print(RENAMED_NAME)
		if (!renamedContent.includes(CONTENT)) {
			throw new Error(`${RENAMED_NAME} content mismatch on B: '${renamedContent}'`)
		}

		// original.txt's head revision on B should advance from 1 (setup) to 2 (the
		// move/delete record). We don't introspect headAction; the rev change alone is
		// sufficient evidence the delete propagated.
		const stat = await this.p4b.fstat(`${this.getStreamPath('Main', TARGET_DEPOT)}/${ORIGINAL_NAME}`)
		const rev = parseInt(stat.split(' ')[2])
		if (rev !== 2) {
			throw new Error(`${ORIGINAL_NAME} on B should be rev 2 (deleted by move), got ${rev}`)
		}
	}
}
