// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path'
import { EdgeProperties, FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import * as System from '../system'
import { Perforce } from '../test-perforce'

// Dev-Perkin excludes excluded.txt from its view, so a Main CL that touches an excluded file only
// partially maps to Dev-Perkin. included.txt and included2.txt both map (a full merge). The
// all-or-nothing filter trips on the partial merges and lets the full ones through.
const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Perkin', streamType: 'development', parent: 'Main', paths: ['exclude excluded.txt']}
]

abstract class AllOrNothingBase extends FunctionalTest {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		const main = this.getClient('Main')
		await P4Util.addFileAndSubmit(main, 'included.txt', 'Initial content')
		await P4Util.addFileAndSubmit(main, 'included2.txt', 'Initial content')
		await P4Util.addFileAndSubmit(main, 'excluded.txt', 'Initial content')

		await this.p4.populate(this.getStreamPath('Dev-Perkin'), 'Initial branch of files from Main')
	}

	getBranches() {
		return [
			this.makeForceAllBranchDef('Main', ['Dev-Perkin']),
			this.makeForceAllBranchDef('Dev-Perkin', [])
		]
	}

	// The AllowOrApprove edge used by the complete + partial tests: approval block (who can approve)
	// plus the all-or-nothing filter. A complete merge bypasses approval; a partial one falls into it.
	protected approveEdge(): EdgeProperties {
		return {
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Perkin'),
			approval: {
				description: 'needs approval',
				channelId: 'abc123',
				block: true,
				approverFilter: { name: 'usertags', parameters: ['fte'] }
			},
			changelistFilter: { name: 'allornothing', mode: 'AllowOrApprove', parameters: [] }
		}
	}
}

// A Main CL that edits only mapped files (two of them) is a complete merge: the filter allows it
// and it submits, bypassing the approval block a partial merge would fall into. Two files prove the
// count comparison works for N>1, not just a single file.
export class AllOrNothingComplete extends AllOrNothingBase {
	async run() {
		const main = this.getClient('Main')
		await P4Util.editFile(main, 'included.txt', 'Initial content\nmergeable')
		await P4Util.editFile(main, 'included2.txt', 'Initial content\nmergeable')
		await P4Util.submit(main, 'Edit both mapped files')
	}

	async verify() {
		return Promise.all([
			this.ensureNotBlocked('Main', 'Dev-Perkin'),
			this.checkHeadRevision('Dev-Perkin', 'included.txt', 2),
			this.checkHeadRevision('Dev-Perkin', 'included2.txt', 2)
		])
	}

	getEdges(): EdgeProperties[] {
		return [this.approveEdge()]
	}
}

// A Main CL that edits a mapped and an excluded file maps only the included file to Dev-Perkin ->
// partial merge. AllowOrApprove routes it into the approval workflow; approving commits it.
export class AllOrNothingPartial extends AllOrNothingBase {
	async run() {
		const main = this.getClient('Main')
		await P4Util.editFile(main, 'included.txt', 'Initial content\nmergeable')
		await P4Util.editFile(main, 'excluded.txt', 'Initial content\nmergeable')
		await P4Util.submit(main, 'Edit both mapped and excluded files')
	}

	async verify() {
		// Partial merge is shelved awaiting approval; Dev-Perkin is untouched.
		await this.ensureBlocked('Main', 'Dev-Perkin')
		await this.checkHeadRevision('Dev-Perkin', 'included.txt', 1)

		await this.verifyAndPerformApprove('Main', 'Dev-Perkin')

		return Promise.all([
			this.ensureNotBlocked('Main', 'Dev-Perkin'),
			this.checkHeadRevision('Dev-Perkin', 'included.txt', 2)
		])
	}

	getEdges(): EdgeProperties[] {
		return [this.approveEdge()]
	}
}

// Same partial merge, but AllowOrBlock keeps the old dead-end behaviour: the change blocks and
// Dev-Perkin is untouched (proves the filter type is orthogonal to the mode).
export class AllOrNothingBlockMode extends AllOrNothingBase {
	async run() {
		const main = this.getClient('Main')
		await P4Util.editFile(main, 'included.txt', 'Initial content\nmergeable')
		await P4Util.editFile(main, 'excluded.txt', 'Initial content\nmergeable')
		await P4Util.submit(main, 'Edit both mapped and excluded files')
	}

	async verify() {
		return Promise.all([
			this.ensureBlocked('Main', 'Dev-Perkin'),
			this.checkHeadRevision('Dev-Perkin', 'included.txt', 1)
		])
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Perkin'),
			changelistFilter: { name: 'allornothing', mode: 'AllowOrBlock', parameters: [] }
		}]
	}
}

// Same partial merge with AllowOrSkip: the whole change is dropped (all-or-nothing), so Dev-Perkin
// stays untouched and the edge does NOT block.
export class AllOrNothingSkip extends AllOrNothingBase {
	async run() {
		const main = this.getClient('Main')
		await P4Util.editFile(main, 'included.txt', 'Initial content\nmergeable')
		await P4Util.editFile(main, 'excluded.txt', 'Initial content\nmergeable')
		await P4Util.submit(main, 'Edit both mapped and excluded files')
	}

	async verify() {
		return Promise.all([
			this.ensureNotBlocked('Main', 'Dev-Perkin'),
			this.checkHeadRevision('Dev-Perkin', 'included.txt', 1)
		])
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Perkin'),
			changelistFilter: { name: 'allornothing', mode: 'AllowOrSkip', parameters: [] }
		}]
	}
}

// A partial merge that ALSO conflicts. The conflict is detected during resolve, before the
// submit-phase filter ever runs, so the edge blocks as a 'Merge conflict' (not 'Blocked'). The
// annotation warns that the all-or-nothing filter will still reject the change once the conflict
// is resolved -- so a stomp/resolve alone won't submit it.
export class AllOrNothingConflictAnnotation extends AllOrNothingBase {
	async run() {
		// Diverge the target so the incoming edit conflicts on included.txt. populate() used its own
		// workspace, so this client has nothing on disk yet -- sync before editing.
		const devPerkin = this.getClient('Dev-Perkin')
		await devPerkin.sync()
		await P4Util.editFile(devPerkin, 'included.txt', 'Divergent target line')
		await P4Util.submit(devPerkin, 'Edit included on Dev-Perkin to force a conflict')

		// Mixed CL: included (conflicts, maps) + excluded (dropped by the view) -> partial merge.
		const main = this.getClient('Main')
		await P4Util.editFile(main, 'included.txt', 'Changed by main')
		await P4Util.editFile(main, 'excluded.txt', 'Initial content\nexcluded change')
		await P4Util.submit(main, 'Edit mapped and excluded files')
	}

	async verify() {
		await this.ensureBlocked('Main', 'Dev-Perkin')

		const edge = await this.getEdgeState('Main', 'Dev-Perkin')
		const kind = edge.getBlockageKind()
		if (kind !== 'Merge conflict') {
			throw new Error(`Expected a 'Merge conflict' blockage (conflict detected before the filter), got '${kind}'`)
		}

		const msg = edge.getBlockageMessage() || ''
		if (!/Partial merge: the 'allornothing' filter will block the merge/.test(msg)) {
			throw new Error(`Merge-conflict blockage is missing the all-or-nothing partial-merge annotation: ${msg}`)
		}
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Perkin'),
			changelistFilter: { name: 'allornothing', mode: 'AllowOrBlock', parameters: [] }
		}]
	}
}

// Cross-server all-or-nothing: transfer() has no approval workflow across the server boundary, so
// AllowOrApprove degrades to a plain block. A mixed CL (included + excluded) is partial once the
// target view drops the excluded file, so the edge blocks and NOTHING (not even the included file)
// reaches the target server.
const CROSS_SOURCE_DEPOT = 'AoNCrossA'
const CROSS_TARGET_DEPOT = 'AoNCrossB'

export class AllOrNothingCrossServer extends FunctionalTest {
	private sourceClient: P4Client
	private targetClient: P4Client

	private readonly sourceStream: Stream = { name: 'Main', streamType: 'mainline', depotName: CROSS_SOURCE_DEPOT }
	private readonly targetStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: CROSS_TARGET_DEPOT,
		paths: ['exclude excluded/...']
	}

	constructor(p4: Perforce, private readonly p4b: Perforce) {
		super(p4)
		this.sourceClient = this.p4Client('testuser1', 'Main', CROSS_SOURCE_DEPOT)
		const targetWorkspaceName = this.workspaceName('testuser1', 'MainB')
		this.targetClient = new P4Client(this.p4b, 'testuser1',
			targetWorkspaceName,
			WORKSPACES_ROOT + targetWorkspaceName,
			this.getStreamPath('Main', CROSS_TARGET_DEPOT), 'Main')
	}

	async setup() {
		await this.p4.depot('stream', this.depotSpec(CROSS_SOURCE_DEPOT))
		await this.p4.stream(this.streamSpec(this.sourceStream))
		await this.sourceClient.create(P4Util.specForClient(this.sourceClient))
		await P4Util.addFileAndSubmit(this.sourceClient, 'placeholder.txt', 'Stream placeholder')

		await this.p4b.depot('stream', this.depotSpec(CROSS_TARGET_DEPOT))
		await this.p4b.stream(this.streamSpec(this.targetStream))
		await this.targetClient.create(P4Util.specForClient(this.targetClient))
		await P4Util.addFileAndSubmit(this.targetClient, 'placeholder.txt', 'Stream placeholder')
	}

	async run() {
		await System.mkdir(Path.join(this.sourceClient.root, 'included'))
		await System.mkdir(Path.join(this.sourceClient.root, 'excluded'))
		await P4Util.addFile(this.sourceClient, 'included/inc1.txt', 'inc1-content')
		await P4Util.addFile(this.sourceClient, 'excluded/exc1.txt', 'exc1-content')
		await P4Util.submit(this.sourceClient, 'Mixed CL: included and excluded files')
	}

	getBranches(): RobomergeBranchSpec[] {
		return [{
			streamDepot: CROSS_SOURCE_DEPOT,
			name: this.fullBranchName('Main'),
			streamName: 'Main',
			flowsTo: [this.fullBranchName('MainB')],
			forceAll: true
		}, {
			streamDepot: CROSS_TARGET_DEPOT,
			name: this.fullBranchName('MainB'),
			streamName: 'Main',
			streamServer: 'serverB',
			flowsTo: []
		}]
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('MainB'),
			changelistFilter: { name: 'allornothing', mode: 'AllowOrBlock', parameters: [] }
		}]
	}

	async verify() {
		// Partial (excluded/ dropped by target view) -> block. Nothing transfers.
		// ensureBlocked applies fullBranchName internally, so pass the raw stream names.
		await this.ensureBlocked('Main', 'MainB')

		const targetStream = this.getStreamPath('Main', CROSS_TARGET_DEPOT)
		let exists = true
		try {
			await this.p4b.fstat(`${targetStream}/included/inc1.txt`)
		}
		catch (e) {
			const [, output] = e as [Error, string]
			if (typeof output === 'string' && output.indexOf('no such file(s).') >= 0) {
				exists = false
			}
		}
		if (exists) {
			throw new Error('included/inc1.txt reached the target server despite the all-or-nothing block')
		}
	}
}
