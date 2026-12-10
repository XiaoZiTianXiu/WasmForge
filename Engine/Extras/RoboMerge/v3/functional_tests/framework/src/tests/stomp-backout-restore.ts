// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream } from '../framework'

// Chain: Main (A) -> DevB (B) -> DevC (C). A change in A flows cleanly to B,
// conflicts with C and is stomped, then is backed out in A. The B->C edge must
// rewrite the backout CL in place to C's pre-stomp bytes -- single submit, no
// follow-up restore CL, no transient bad content in the depot.

const streams: Stream[] = [
	{ name: 'Main',  streamType: 'mainline' },
	{ name: 'DevB',  streamType: 'development', parent: 'Main' },
	{ name: 'DevC',  streamType: 'development', parent: 'DevB' }
]

const BINARY_FILENAME = 'fake.uasset'
const TEXT_FILENAME = 'textfile.txt'

function buildChainBranches(test: FunctionalTest): RobomergeBranchSpec[] {
	const main = test.fullBranchName('Main')
	const devB = test.fullBranchName('DevB')
	const devC = test.fullBranchName('DevC')
	return [
		{
			streamDepot: test.testName,
			name: main,
			streamName: 'Main',
			flowsTo: [devB],
			forceFlowTo: [devB],
			forceAll: false,
			additionalSlackChannelForBlockages: test.testName
		},
		{
			streamDepot: test.testName,
			name: devB,
			streamName: 'DevB',
			flowsTo: [devC],
			forceFlowTo: [devC],
			forceAll: false,
			additionalSlackChannelForBlockages: test.testName
		},
		{
			streamDepot: test.testName,
			name: devC,
			streamName: 'DevC',
			flowsTo: [],
			forceAll: false
		}
	]
}

// ============================================================================
// Scenario 1: binary file, stomped via the robomerge stomp button at DevB->DevC.
// When the source change is backed out in Main, the backout integration CL on
// DevC must contain DevC's pre-stomp Y-content, not Main's pre-change v1.
// ============================================================================

export class StompBackoutRestoreBinary extends FunctionalTest {

	private mainClient!: P4Client
	private devBClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devBClient = this.getClient('DevB')
		this.devCClient = this.getClient('DevC')

		// Seed Main with the binary at content "v1", populate DevB and DevC.
		await P4Util.addFileAndSubmit(this.mainClient, BINARY_FILENAME, 'v1', true)
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await Promise.all([this.devBClient.sync(), this.devCClient.sync()])

		// DevC diverges to Y-content. This is the pre-stomp content the backout
		// must restore.
		await P4Util.editFileAndSubmit(this.devCClient, BINARY_FILENAME, 'Y-content')
	}

	async run() {
		// Edit binary in Main to X-content and force-flow into DevB and DevC.
		// DevB integrates cleanly. DevB->DevC conflicts because DevC has Y-content.
		await P4Util.editFile(this.mainClient, BINARY_FILENAME, 'X-content')
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Edit fake.uasset to X-content\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()

		// Use the robomerge stomp button on the DevB -> DevC edge. After this,
		// DevC head matches X-content.
		await this.verifyAndPerformStomp('DevB', 'DevC', this.testName)

		await this.checkHeadRevision('DevC', BINARY_FILENAME, 3)

		// Now back out the X-content CL in Main and force-flow down the chain.
		await P4Util.editFile(this.mainClient, BINARY_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildChainBranches(this)
	}

	async verify() {
		// DevC ends at 4 revs (#1 v1, #2 Y, #3 X stomp, #4 Y from the rewritten
		// backout CL), head content back to Y.
		await this.checkHeadRevision('DevC', BINARY_FILENAME, 4)
		await this.checkFileContent('DevC', BINARY_FILENAME, 'Y-content')

		// Head CL is the backout integration itself, NOT a follow-up
		// [Robomerge restore] -- confirms the restore happened in place.
		await this.checkDescriptionContainsEdit('DevC',
			['[Backout]'], ['[Robomerge restore]'])

		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])
	}

	private async checkFileContent(stream: string, filename: string, expected: string) {
		const client = this.getClient(stream)
		await client.sync()
		const got = await P4Util.readFile(client, filename)
		if (got !== expected) {
			throw new Error(
				`Expected ${stream}/${filename} = '${expected}', got '${got}'`)
		}
	}
}

// ============================================================================
// Scenario 2: text file, stomped manually by a user via `p4 resolve -at`,
// submitted directly (no #ROBOMERGE markers on the conflict-resolving CL).
// The backout integration CL on DevC must still come out with the pre-stomp
// content, even though there is no #ROBOMERGE-SOURCE marker to follow.
// ============================================================================

export class StompBackoutRestoreManual extends FunctionalTest {

	private mainClient!: P4Client
	private devBClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devBClient = this.getClient('DevB')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await Promise.all([this.devBClient.sync(), this.devCClient.sync()])

		await P4Util.editFileAndSubmit(this.devCClient, TEXT_FILENAME, 'Y-content')
	}

	async run() {
		// Main edits to X-content and flows to DevB only. DevB has DevC in
		// flowsTo but not in forceFlowTo, so the CL stops at DevB until a later
		// CL opts into the DevB -> DevC hop with an explicit #robomerge tag.
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'X-content')
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Edit textfile to X-content\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()

		// Manually stomp DevB -> DevC outside of robomerge: user runs
		// `p4 integrate` + `p4 resolve -at` + `p4 submit` themselves. The
		// resulting CL on DevC has no #ROBOMERGE-SOURCE marker -- that's the
		// case the p4-integrated fallback in findOriginalTargetCl has to
		// handle.
		await this.devCClient.integrate(
			`${this.getStreamPath('DevB')}/${TEXT_FILENAME}`,
			`${this.getStreamPath('DevC')}/${TEXT_FILENAME}`)
		await this.devCClient.resolve('at')
		await P4Util.submit(this.devCClient,
			`manual integrate of DevB textfile (accept theirs)`)

		await this.checkHeadRevision('DevC', TEXT_FILENAME, 3)

		// Backout in Main with both DevB and DevC listed -- DevC is in flowsTo
		// but not forceFlowTo, so the backout has to opt into the second hop.
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		// DevC is in the branchmap from the start so the bot tracks it. DevB
		// flowsTo DevC but does NOT forceFlowTo DevC -- the original X-content
		// CL (with only #robomerge DevB) stops at DevB, leaving the user free
		// to manually integrate without robomerge stomping over them.
		const main = this.fullBranchName('Main')
		const devB = this.fullBranchName('DevB')
		const devC = this.fullBranchName('DevC')
		return [
			{
				streamDepot: this.testName,
				name: main,
				streamName: 'Main',
				flowsTo: [devB],
				forceFlowTo: [devB],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devB,
				streamName: 'DevB',
				flowsTo: [devC],
				forceFlowTo: [],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devC,
				streamName: 'DevC',
				flowsTo: [],
				forceAll: false
			}
		]
	}

	async verify() {
		// 4 revisions on DevC: #1 v1, #2 Y-content, #3 X-content (manual stomp),
		// #4 Y-content (backout integration CL with pre-stomp content rewritten in).
		await this.checkHeadRevision('DevC', TEXT_FILENAME, 4)

		const client = this.getClient('DevC')
		await client.sync()
		const got = await P4Util.readFile(client, TEXT_FILENAME)
		if (got !== 'Y-content') {
			throw new Error(`Expected DevC/${TEXT_FILENAME} = 'Y-content', got '${got}'`)
		}

		await this.checkDescriptionContainsEdit('DevC',
			['[Backout]'], ['[Robomerge restore]'])

		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])
	}
}

// ============================================================================
// Scenario 3: post-stomp manual edit on DevC. Same setup as scenario 1, but the
// user edits DevC's binary after the stomp and before the backout arrives. The
// auto-restore must NOT rewrite an edited-since-stomp file; it leaves the file to
// the plain backout merge. Because DevC diverged, that plain merge genuinely
// conflicts on the binary, so the edge blocks as an ordinary 'Merge conflict'
// (NOT a fabricated 'Stomp backout restore needed' block). DevC keeps its edit.
// ============================================================================

export class StompBackoutRestoreBlocked extends FunctionalTest {

	private mainClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, BINARY_FILENAME, 'v1', true)
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await Promise.all([this.getClient('DevB').sync(), this.devCClient.sync()])

		// DevC diverges to Y-content (the would-be restore target).
		await P4Util.editFileAndSubmit(this.devCClient, BINARY_FILENAME, 'Y-content')
	}

	async run() {
		await P4Util.editFile(this.mainClient, BINARY_FILENAME, 'X-content')
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Edit fake.uasset to X-content\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()
		await this.verifyAndPerformStomp('DevB', 'DevC', this.testName)
		await this.checkHeadRevision('DevC', BINARY_FILENAME, 3)

		// Manual post-stomp edit on DevC that the auto-restore must refuse to
		// undo. After this, DevC head = "post-stomp-edit".
		await this.devCClient.sync()
		await P4Util.editFileAndSubmit(this.devCClient, BINARY_FILENAME, 'post-stomp-edit')
		await this.checkHeadRevision('DevC', BINARY_FILENAME, 4)

		// Submit the backout in Main and let it cascade.
		await P4Util.editFile(this.mainClient, BINARY_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildChainBranches(this)
	}

	async verify() {
		// DevC head must still be the post-stomp manual edit. The backout
		// integration on DevB -> DevC was shelved, not submitted.
		await this.checkHeadRevision('DevC', BINARY_FILENAME, 4)

		const client = this.getClient('DevC')
		try {
			await client.sync()
		}
		catch (e) {
			// p4 sync exits non-zero when the workspace is already at head
			// ("File(s) up-to-date") -- harmless here.
			if (!String(e).includes('up-to-date')) {
				throw e
			}
		}
		const got = await P4Util.readFile(client, BINARY_FILENAME)
		if (got !== 'post-stomp-edit') {
			throw new Error(`Expected DevC/${BINARY_FILENAME} = 'post-stomp-edit', got '${got}'`)
		}

		// DevB -> DevC must be blocked as an ordinary 'Merge conflict' (the plain
		// backout of a diverged binary genuinely conflicts). We must NOT see the
		// old fabricated 'Stomp backout restore needed' block -- that path is gone.
		const edgeState = await this.getEdgeState('DevB', 'DevC')
		if (!edgeState.isBlocked()) {
			throw new Error(`DevB -> DevC isn't blocked!`)
		}
		const kind = edgeState.getBlockageKind()
		if (kind !== 'Merge conflict') {
			throw new Error(`Expected DevB -> DevC blockage kind 'Merge conflict', got '${kind}'`)
		}
	}
}

// `p4 resolve -at` exits non-zero with "no file(s) to resolve" when the
// integration brought a delete (or a clean branch) that didn't need resolving.
// Swallow that case; re-throw anything else.
async function tryResolveAcceptTheirs(client: P4Client) {
	try {
		await client.resolve('at')
	}
	catch (e) {
		const s = String(e)
		if (s.indexOf('no file(s) to resolve') < 0 && s.indexOf('No file(s) to resolve') < 0) {
			throw e
		}
	}
}

// ============================================================================
// Scenario 4: source deletes a file DevC had diverged on; a manual stomp accepts
// the delete (destroying DevC's Y-content). Backing out the delete re-adds the
// file, and the restore must put Y back, not Main's v1. Exercises restore-to-add
// (depot absent at head, want Vb_pre present).
// ============================================================================

export class StompBackoutRestoreSourceDelete extends FunctionalTest {

	private mainClient!: P4Client
	private devBClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devBClient = this.getClient('DevB')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await Promise.all([this.devBClient.sync(), this.devCClient.sync()])

		// DevC diverges to Y-content. This is the bytes the auto-restore must
		// bring back when the source-delete is backed out.
		await P4Util.editFileAndSubmit(this.devCClient, TEXT_FILENAME, 'Y-content')
	}

	async run() {
		// Main DELETES the file and force-flows the delete to DevB only. DevC
		// does NOT force-flow from DevB -- the manual user picks the second
		// hop up themselves below.
		this.mainStompCl = await P4Util.deleteFileAndSubmit(this.mainClient,
			TEXT_FILENAME, this.fullBranchName('DevB'))

		await this.waitForRobomergeIdle()

		// Manual stomp on DevB -> DevC: integrate the delete and accept it,
		// destroying DevC's Y-content. No resolve needed when the source brings
		// a delete to a present target -- tryResolveAcceptTheirs swallows the
		// "no file(s) to resolve" exit.
		await this.devCClient.integrate(
			`${this.getStreamPath('DevB')}/${TEXT_FILENAME}`,
			`${this.getStreamPath('DevC')}/${TEXT_FILENAME}`)
		await tryResolveAcceptTheirs(this.devCClient)
		await P4Util.submit(this.devCClient,
			`manual integrate of DevB delete (accept theirs)`)

		// DevC head should now be at revision 3: #1 populate, #2 Y-content edit,
		// #3 the manual delete-stomp. The file is "absent" at head.
		await this.checkHeadRevision('DevC', TEXT_FILENAME, 3)

		// Backout in Main: re-add the file at v1 with both DevB and DevC tagged.
		// DevC isn't in forceFlowTo here either, so the second hop has to be
		// opted into via #robomerge to make the cascade reach DevC.
		await P4Util.addFile(this.mainClient, TEXT_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		// DevC is reachable via flowsTo but not forceFlowTo -- same pattern as
		// the manual-stomp scenario, so the delete CL stops at DevB and lets
		// the user perform the manual stomp.
		const main = this.fullBranchName('Main')
		const devB = this.fullBranchName('DevB')
		const devC = this.fullBranchName('DevC')
		return [
			{
				streamDepot: this.testName,
				name: main,
				streamName: 'Main',
				flowsTo: [devB],
				forceFlowTo: [devB],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devB,
				streamName: 'DevB',
				flowsTo: [devC],
				forceFlowTo: [],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devC,
				streamName: 'DevC',
				flowsTo: [],
				forceAll: false
			}
		]
	}

	async verify() {
		// DevC head must be Y-content again. The backout integration CL on
		// DevC opened the file via 'branch' (re-adding a previously-deleted
		// path); the restore overwrote that with Y-content before submit.
		const client = this.getClient('DevC')
		await client.sync()
		const got = await P4Util.readFile(client, TEXT_FILENAME)
		if (got !== 'Y-content') {
			throw new Error(`Expected DevC/${TEXT_FILENAME} = 'Y-content', got '${got}'`)
		}

		await this.checkDescriptionContainsEdit('DevC',
			['[Backout]'], ['[Robomerge restore]'])

		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])
	}
}

// ============================================================================
// Scenario 5: DevC had deleted the file; a manual stomp re-adds it with Main's
// X-content. Backing out the edit must leave the file absent on DevC, not keep
// Main's v1. Exercises restore-to-delete (depot present at head, want Vb_pre absent).
// ============================================================================

export class StompBackoutRestoreTargetDelete extends FunctionalTest {

	private mainClient!: P4Client
	private devBClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devBClient = this.getClient('DevB')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await Promise.all([this.devBClient.sync(), this.devCClient.sync()])

		// DevC independently deletes the file. After this DevC's F is "absent"
		// at head -- which is the vBpre state we expect the auto-restore to
		// preserve when the source-edit backout arrives.
		await P4Util.deleteFileAndSubmit(this.devCClient, TEXT_FILENAME)
	}

	async run() {
		// Main edits to X-content with force-flow to DevB only. DevC again is
		// in flowsTo but not forceFlowTo so the CL stops at DevB.
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'X-content')
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Edit textfile to X-content\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()

		// Manual stomp: integrate DevB's edit onto DevC's deleted path. p4
		// integrate -f re-opens DevC's F for branch (with source content);
		// resolve -at is a no-op or absent here depending on p4 version.
		await this.devCClient.integrate(
			`${this.getStreamPath('DevB')}/${TEXT_FILENAME}`,
			`${this.getStreamPath('DevC')}/${TEXT_FILENAME}`)
		await tryResolveAcceptTheirs(this.devCClient)
		await P4Util.submit(this.devCClient,
			`manual integrate of DevB edit onto deleted file`)

		// Backout in Main: revert X-content back to v1. Tag both DevB and
		// DevC so the cascade reaches DevC.
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		const main = this.fullBranchName('Main')
		const devB = this.fullBranchName('DevB')
		const devC = this.fullBranchName('DevC')
		return [
			{
				streamDepot: this.testName,
				name: main,
				streamName: 'Main',
				flowsTo: [devB],
				forceFlowTo: [devB],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devB,
				streamName: 'DevB',
				flowsTo: [devC],
				forceFlowTo: [],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devC,
				streamName: 'DevC',
				flowsTo: [],
				forceAll: false
			}
		]
	}

	async verify() {
		// DevC head must be absent (action=delete) again. p4 fstat still
		// returns a record for a deleted file -- its headRev is incremented,
		// and `p4 print` of head fails because there is no content. We check
		// both: the rev is the expected one (proves the backout integration
		// CL landed) and the file is not currently mapped to disk.
		const client = this.getClient('DevC')
		try {
			await client.sync()
		}
		catch (e) {
			if (!String(e).includes('up-to-date') && !String(e).includes('no such file(s)')) {
				throw e
			}
		}

		// After: #1 populate, #2 DevC delete, #3 stomp (re-add with X), #4
		// backout integration (rewritten to land as delete again).
		await this.checkHeadRevision('DevC', TEXT_FILENAME, 4)

		// Confirm the file is gone at head. fstat -T headAction would be
		// cleaner, but the framework's fstat helper only fetches headRev.
		// Instead read with print and assert empty (a deleted-at-head file
		// prints nothing) -- combined with the rev check above this is
		// unambiguous.
		const printed = await client.print(TEXT_FILENAME).catch((e: any) => String(e))
		if (printed && printed.indexOf('v1') >= 0) {
			throw new Error(`Expected DevC/${TEXT_FILENAME} to be deleted at head, but print returned 'v1' content: '${printed}'`)
		}
		if (printed && printed.indexOf('X-content') >= 0) {
			throw new Error(`Expected DevC/${TEXT_FILENAME} to be deleted at head, but print returned 'X-content': '${printed}'`)
		}

		await this.checkDescriptionContainsEdit('DevC',
			['[Backout]'], ['[Robomerge restore]'])

		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])
	}
}

// ============================================================================
// Scenario 6: Main and DevC independently added the same path with different
// content; a manual stomp accepted Main's bytes, destroying DevC's Y. Backing
// out the add deletes the file, and the restore must revert that delete and put
// Y back. Exercises restore-to-edit (depot present at head, want Vb_pre present).
// ============================================================================

export class StompBackoutRestoreAddAdd extends FunctionalTest {

	private mainClient!: P4Client
	private devBClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devBClient = this.getClient('DevB')
		this.devCClient = this.getClient('DevC')

		// Seed an UNRELATED file so the populate steps have something to copy.
		// Without this, populating DevB from an empty Main may fail or no-op.
		await P4Util.addFileAndSubmit(this.mainClient, 'seed.txt', 'seed')
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await Promise.all([this.devBClient.sync(), this.devCClient.sync()])

		// DevC independently adds TEXT_FILENAME at Y-content. Main does NOT
		// have this path yet; the add is fully local to DevC.
		await P4Util.addFileAndSubmit(this.devCClient, TEXT_FILENAME, 'Y-content')
	}

	async run() {
		// Main adds the same path at X-content. This is X_orig -- the [Backout]
		// in the next step undoes this add. Force-flow to DevB only so DevC's
		// second hop is left to the manual stomp.
		await P4Util.addFile(this.mainClient, TEXT_FILENAME, 'X-content')
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Add textfile at X-content\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()

		// Manual stomp at DevB -> DevC. Both sides have the file as an
		// independent add (no common ancestor). p4 integrate -f is required
		// to permit the integration; resolve -at accepts source bytes.
		await this.devCClient.integrate(
			`${this.getStreamPath('DevB')}/${TEXT_FILENAME}`,
			`${this.getStreamPath('DevC')}/${TEXT_FILENAME}`)
		await tryResolveAcceptTheirs(this.devCClient)
		await P4Util.submit(this.devCClient,
			`manual integrate of DevB add (accept theirs, X-content)`)

		// Backout in Main: delete the file. Both DevB and DevC tagged so the
		// cascade reaches DevC.
		await this.mainClient.delete(TEXT_FILENAME)
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		const main = this.fullBranchName('Main')
		const devB = this.fullBranchName('DevB')
		const devC = this.fullBranchName('DevC')
		return [
			{
				streamDepot: this.testName,
				name: main,
				streamName: 'Main',
				flowsTo: [devB],
				forceFlowTo: [devB],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devB,
				streamName: 'DevB',
				flowsTo: [devC],
				forceFlowTo: [],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devC,
				streamName: 'DevC',
				flowsTo: [],
				forceAll: false
			}
		]
	}

	async verify() {
		// DevC head must be Y-content again. The backout integration opened
		// the file for delete on DevC; the restore reverted that delete and
		// put Y-content back via edit + print.
		const client = this.getClient('DevC')
		await client.sync()
		const got = await P4Util.readFile(client, TEXT_FILENAME)
		if (got !== 'Y-content') {
			throw new Error(`Expected DevC/${TEXT_FILENAME} = 'Y-content', got '${got}'`)
		}

		await this.checkDescriptionContainsEdit('DevC',
			['[Backout]'], ['[Robomerge restore]'])

		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])
	}
}

// ============================================================================
// Scenario 7a: rename, content-only difference -> RESTORE.
// Main moves F -> G; DevC had F edited to Y-content; a manual stomp accepts the
// move and destroys Y. Backing out the move lands the right structure (F present,
// G absent) but F carries Main's v1, so the restore re-moves and sets F to Y.
// End state: DevC F = Y-content, G absent, edge NOT blocked.
// ============================================================================

const MOVED_FILENAME = 'textfile-moved.txt'

export class StompBackoutRestoreMove extends FunctionalTest {

	private mainClient!: P4Client
	private devBClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devBClient = this.getClient('DevB')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await Promise.all([this.devBClient.sync(), this.devCClient.sync()])

		// DevC diverges to Y-content. This is the bytes that the move-stomp
		// would destroy; we want a blockage rather than silent restoration onto
		// the renamed path.
		await P4Util.editFileAndSubmit(this.devCClient, TEXT_FILENAME, 'Y-content')
	}

	async run() {
		// Main moves F -> G. The CL contains move/delete on F and move/add on G.
		// Force-flow to DevB only so the second hop is left for the manual stomp.
		this.mainStompCl = await P4Util.moveFileAndSubmit(this.mainClient,
			TEXT_FILENAME, MOVED_FILENAME,
			`Move ${TEXT_FILENAME} to ${MOVED_FILENAME}\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()

		// Manual stomp on DevB -> DevC: integrate at the directory level so
		// both halves of the move (move/delete on F, move/add on G) come in
		// the same call. p4 2025+ rejects integrating one half of a move
		// without its matching pair, so a per-file pair-by-pair integrate is
		// no longer legal here.
		await this.devCClient.integrate(
			`${this.getStreamPath('DevB')}/...`,
			`${this.getStreamPath('DevC')}/...`)
		await tryResolveAcceptTheirs(this.devCClient)
		await P4Util.submit(this.devCClient,
			`manual integrate of DevB move (accept theirs)`)

		// Backout in Main: move G back to F. Tag both DevB and DevC so the
		// cascade reaches DevC.
		await P4Util.moveFileAndSubmit(this.mainClient, MOVED_FILENAME, TEXT_FILENAME,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		// DevC is reachable via flowsTo but not forceFlowTo -- same pattern as
		// the source-delete scenario.
		const main = this.fullBranchName('Main')
		const devB = this.fullBranchName('DevB')
		const devC = this.fullBranchName('DevC')
		return [
			{
				streamDepot: this.testName,
				name: main,
				streamName: 'Main',
				flowsTo: [devB],
				forceFlowTo: [devB],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devB,
				streamName: 'DevB',
				flowsTo: [devC],
				forceFlowTo: [],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devC,
				streamName: 'DevC',
				flowsTo: [],
				forceAll: false
			}
		]
	}

	async verify() {
		const client = this.getClient('DevC')
		await client.sync()

		// F must be back to DevC's pre-stomp Y-content. The restore re-did the
		// rename as a fresh move and overwrote the moved bytes with Y-content.
		const fContent = await P4Util.readFile(client, TEXT_FILENAME)
		if (fContent !== 'Y-content') {
			throw new Error(`Expected DevC/${TEXT_FILENAME} = 'Y-content', got '${fContent}'`)
		}

		// G must be absent at head -- the rename moved it back to F. print should
		// not return v1.
		const gPrinted = await client.print(MOVED_FILENAME).catch((e: any) => String(e))
		if (gPrinted && gPrinted.indexOf('v1') >= 0) {
			throw new Error(`Expected DevC/${MOVED_FILENAME} to be deleted at head, but print returned 'v1': '${gPrinted}'`)
		}

		// RENAME PRESERVED: the restore must keep this a real move, not decouple
		// it into add+delete. The backout CL on DevC should show F as move/add and
		// G as move/delete.
		const devCChanges = await this.getClient('DevC').changes(1)
		const headCl = devCChanges[0].change
		const entries = await this.p4.describe(headCl)
		const fEntry = entries.find(e => (e as any).depotFile.endsWith('/' + TEXT_FILENAME))
		const gEntry = entries.find(e => (e as any).depotFile.endsWith('/' + MOVED_FILENAME))
		if (!fEntry || (fEntry as any).action !== 'move/add') {
			throw new Error(`Expected DevC/${TEXT_FILENAME} restored as move/add (rename preserved), got '${fEntry && (fEntry as any).action}'`)
		}
		if (!gEntry || (gEntry as any).action !== 'move/delete') {
			throw new Error(`Expected DevC/${MOVED_FILENAME} as move/delete, got '${gEntry && (gEntry as any).action}'`)
		}

		// In place: the head CL is the [Backout] itself, not a follow-up restore CL.
		await this.checkDescriptionContainsEdit('DevC',
			['[Backout]'], ['[Robomerge restore]'])

		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])
	}
}

// ============================================================================
// Scenario: skip-then-backout. A file is added then deleted in Main, both
// skipped on Main -> DevB (so DevB never has it). Backing out the delete re-adds
// the file, which lands on DevB as a brand-new add. We no longer block this for
// a human -- those blockages were too confusing -- so the edge stays unblocked
// and DevB gets the file. (The backout behaves as if the restore feature were
// off: a plain add just flows through.)
// ============================================================================

export class StompBackoutRestoreSkipBackout extends FunctionalTest {

	private mainClient!: P4Client
	private devBClient!: P4Client

	private mainDeleteCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devBClient = this.getClient('DevB')

		// Seed Main with a placeholder so DevB has content to populate from.
		await P4Util.addFileAndSubmit(this.mainClient, 'placeholder.txt', 'placeholder')
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await this.devBClient.sync()

		// Add the file in Main, skipped on Main -> DevB. After this, DevB
		// has never seen the file.
		await P4Util.addFile(this.mainClient, TEXT_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`Add ${TEXT_FILENAME}\n#robomerge -${this.fullBranchName('DevB')}`)
	}

	async run() {
		await this.waitForRobomergeIdle()

		// X_orig: delete the file in Main, also skipped on DevB (it isn't
		// there to delete).
		this.mainDeleteCl = await P4Util.deleteFileAndSubmit(this.mainClient,
			TEXT_FILENAME, '-' + this.fullBranchName('DevB'))

		await this.waitForRobomergeIdle()

		// X_back: backout the delete (re-add the file) in Main, force-flowed
		// to DevB. The integration lands the file as a brand-new add on DevB.
		// No block -- the plain add just flows through.
		await P4Util.addFile(this.mainClient, TEXT_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainDeleteCl}\n#robomerge ${this.fullBranchName('DevB')}`)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildChainBranches(this)
	}

	async verify() {
		// The Main -> DevB edge must NOT block -- the brand-new-file guard is gone.
		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])

		// The backout re-added the file, so it now exists on DevB as 'v1'.
		await this.devBClient.sync()
		const got = await P4Util.readFile(this.devBClient, TEXT_FILENAME)
		if (got !== 'v1') {
			throw new Error(`Expected DevB/${TEXT_FILENAME} = 'v1' (backout re-added the file), got '${got}'`)
		}
	}
}

// ============================================================================
// Scenario: a follow-up change after a restore must still merge cleanly. After
// the backout is restored on DevC, a later non-overlapping edit flows down. It
// merges cleanly only if the follow-up's 3-way base is right; a wrong base
// collides on the diverged line and blocks. Uses a 3-line file so the later
// edit (gamma) doesn't overlap DevC's divergence (beta).
// ============================================================================

const FOLLOWUP_V1 = 'alpha\nbeta\ngamma\n'
const FOLLOWUP_Y  = 'alpha\nbeta-devc\ngamma\n'   // DevC's pre-stomp divergence
const FOLLOWUP_X  = 'alpha\nbeta-main\ngamma\n'   // Main's X_orig (stomped onto DevC)
const FOLLOWUP_Z  = 'alpha\nbeta\ngamma-z\n'      // later, non-overlapping edit
const FOLLOWUP_FINAL = 'alpha\nbeta-devc\ngamma-z\n' // clean 3-way result on DevC

export class StompBackoutRestoreFollowupMerge extends FunctionalTest {

	private mainClient!: P4Client
	private devCClient!: P4Client

	private mainStompCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, FOLLOWUP_V1)
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')

		await this.devCClient.sync()
		await P4Util.editFileAndSubmit(this.devCClient, TEXT_FILENAME, FOLLOWUP_Y)
	}

	async run() {
		// X_orig: Main edits beta, force-flow DevB only (DevC reached manually).
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, FOLLOWUP_X)
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Edit ${TEXT_FILENAME} beta-main\n#robomerge ${this.fullBranchName('DevB')}`)
		await this.waitForRobomergeIdle()

		// Manual stomp DevB -> DevC: accept Main's beta-main over DevC's beta-devc.
		await this.devCClient.integrate(
			`${this.getStreamPath('DevB')}/${TEXT_FILENAME}`,
			`${this.getStreamPath('DevC')}/${TEXT_FILENAME}`)
		await this.devCClient.resolve('at')
		await P4Util.submit(this.devCClient, `manual stomp of DevB beta-main`)

		// Backout in Main: beta back to v1. Tag DevB + DevC so it cascades.
		// Restore must put DevC back to beta-devc (Y).
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, FOLLOWUP_V1)
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)
		await this.waitForRobomergeIdle()

		// Follow-up: a later, non-overlapping edit (gamma). Cascades down.
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, FOLLOWUP_Z)
		await P4Util.submit(this.mainClient,
			`Edit ${TEXT_FILENAME} gamma-z\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)
		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		const main = this.fullBranchName('Main')
		const devB = this.fullBranchName('DevB')
		const devC = this.fullBranchName('DevC')
		return [
			{
				streamDepot: this.testName,
				name: main,
				streamName: 'Main',
				flowsTo: [devB],
				forceFlowTo: [devB],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devB,
				streamName: 'DevB',
				flowsTo: [devC],
				forceFlowTo: [],
				forceAll: false,
				additionalSlackChannelForBlockages: this.testName
			},
			{
				streamDepot: this.testName,
				name: devC,
				streamName: 'DevC',
				flowsTo: [],
				forceAll: false
			}
		]
	}

	async verify() {
		// The decisive checks: robomerge stayed unblocked through the follow-up,
		// and DevC holds both the restored divergence (beta-devc) and the later
		// edit (gamma-z). A credit-losing restore makes the follow-up collide on
		// beta and blocks DevB -> DevC instead.
		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])

		const client = this.getClient('DevC')
		await client.sync()
		const got = await P4Util.readFile(client, TEXT_FILENAME)
		if (got !== FOLLOWUP_FINAL) {
			throw new Error(`Expected DevC/${TEXT_FILENAME} = ${JSON.stringify(FOLLOWUP_FINAL)}, got ${JSON.stringify(got)}`)
		}
	}
}

// ============================================================================
// Q1: a [Backout] whose original we cannot locate on this target must NOT be
// turned into a fabricated 'Stomp backout restore needed' block -- we can't tell
// whether a stomp happened, so we accept the incoming change and hand it to
// normal integration. The original edit is tagged to DevB only (never reaches
// DevC); DevC has diverged (Y). The backout arrives on DevC, analyzeBackout finds
// no integration of the original, and proceeds. The plain backout integration
// then genuinely conflicts with DevC's divergence, so the edge blocks as a normal
// 'Merge conflict' (not our fabricated restore block) and DevC keeps Y untouched.
// ============================================================================

export class StompBackoutRestoreOriginalMissing extends FunctionalTest {

	private mainClient!: P4Client
	private devCClient!: P4Client
	private mainEditCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)
		this.mainClient = this.getClient('Main')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, TEXT_FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')
		await this.devCClient.sync()
		// DevC diverges so the later backout is a real change there, not a no-op.
		await P4Util.editFileAndSubmit(this.devCClient, TEXT_FILENAME, 'Y-content')
	}

	async run() {
		// Original edit: tagged DevB ONLY -> never integrated to DevC.
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'X-content')
		this.mainEditCl = await P4Util.submit(this.mainClient,
			`Edit ${TEXT_FILENAME} X-content\n#robomerge ${this.fullBranchName('DevB')}`)
		await this.waitForRobomergeIdle()

		// Backout of that edit, now tagged DevB + DevC. It reaches DevC, but DevC
		// never saw the original -> cannot determine restore -> must block.
		await P4Util.editFile(this.mainClient, TEXT_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainEditCl}\n#robomerge ${this.fullBranchName('DevB')} ${this.fullBranchName('DevC')}`)
		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		const main = this.fullBranchName('Main')
		const devB = this.fullBranchName('DevB')
		const devC = this.fullBranchName('DevC')
		return [
			{ streamDepot: this.testName, name: main, streamName: 'Main', flowsTo: [devB], forceFlowTo: [devB], forceAll: false, additionalSlackChannelForBlockages: this.testName },
			{ streamDepot: this.testName, name: devB, streamName: 'DevB', flowsTo: [devC], forceFlowTo: [], forceAll: false, additionalSlackChannelForBlockages: this.testName },
			{ streamDepot: this.testName, name: devC, streamName: 'DevC', flowsTo: [], forceAll: false }
		]
	}

	async verify() {
		// We can't locate the original on DevC, so backout-restore no longer
		// fabricates a 'Stomp backout restore needed' block: it accepts the incoming
		// change. The plain backout integration then genuinely conflicts with DevC's
		// divergence, so the edge blocks as an ordinary 'Merge conflict'.
		const edgeState = await this.getEdgeState('DevB', 'DevC')
		if (!edgeState.isBlocked()) {
			throw new Error(`DevB -> DevC should be blocked (genuine merge conflict) but isn't`)
		}
		const kind = edgeState.getBlockageKind()
		if (kind !== 'Merge conflict') {
			throw new Error(`Expected a normal 'Merge conflict' (not a fabricated restore block), got '${kind}'`)
		}
		// DevC must be untouched (still its divergence) -- nothing landed.
		const client = this.getClient('DevC')
		await client.sync().catch(() => {})
		const got = await P4Util.readFile(client, TEXT_FILENAME)
		if (got !== 'Y-content') {
			throw new Error(`Expected DevC/${TEXT_FILENAME} = 'Y-content' (untouched), got '${got}'`)
		}
	}
}

// ============================================================================
// Q2: process the backout a second time against an already-restored target.
// After the normal stomp + backout + restore, reconsider the backout (which
// bypasses the cl <= lastCl skip), re-processing it onto an already-restored
// DevC. Expected: robomerge recognizes nothing to do, stays unblocked, DevC
// unchanged (still Y), no duplicate restore CL.
// ============================================================================

export class StompBackoutRestoreReconsiderRevisit extends FunctionalTest {

	private mainClient!: P4Client
	private devCClient!: P4Client
	private mainStompCl: number = 0
	private devBBackoutCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)
		this.mainClient = this.getClient('Main')
		this.devCClient = this.getClient('DevC')

		await P4Util.addFileAndSubmit(this.mainClient, BINARY_FILENAME, 'v1', true)
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')
		await Promise.all([this.getClient('DevB').sync(), this.devCClient.sync()])
		await P4Util.editFileAndSubmit(this.devCClient, BINARY_FILENAME, 'Y-content')
	}

	async run() {
		await P4Util.editFile(this.mainClient, BINARY_FILENAME, 'X-content')
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Edit fake.uasset to X-content\n#robomerge ${this.fullBranchName('DevB')}`)
		await this.waitForRobomergeIdle()
		await this.verifyAndPerformStomp('DevB', 'DevC', this.testName)
		await this.checkHeadRevision('DevC', BINARY_FILENAME, 3)

		// Backout, force-flow down the chain. Normal flow restores DevC -> Y.
		await P4Util.editFile(this.mainClient, BINARY_FILENAME, 'v1')
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')}`)
		await this.waitForRobomergeIdle()
		await this.checkHeadRevision('DevC', BINARY_FILENAME, 4) // restore landed

		// Re-process the backout on the DevB -> DevC EDGE itself. An edge
		// reconsider bypasses the `cl <= lastCl` skip guard, forcing the edge to
		// integrate the DevB-side backout CL onto a DevC that is ALREADY restored
		// -- the exact path an autoflow revisit hits when a prior reconsider had
		// restored the backout without advancing the edge's lastCl.
		const devBChanges = await this.getClient('DevB').changes(1)
		this.devBBackoutCl = devBChanges[0].change
		await this.reconsider('DevB', this.devBBackoutCl, 'DevC')
		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildChainBranches(this)
	}

	async verify() {
		// DevC must be unchanged by the second pass: still Y, still rev 4 (no
		// duplicate restore CL), and the edge not blocked.
		await this.checkHeadRevision('DevC', BINARY_FILENAME, 4)
		const client = this.getClient('DevC')
		await client.sync().catch(() => {})
		const got = await P4Util.readFile(client, BINARY_FILENAME)
		if (got !== 'Y-content') {
			throw new Error(`Expected DevC/${BINARY_FILENAME} = 'Y-content' after revisit, got '${got}'`)
		}
		await Promise.all([
			this.ensureNotBlocked('Main', 'DevB'),
			this.ensureNotBlocked('DevB', 'DevC'),
		])
	}
}

// ============================================================================
// Oversized original: the change a backout reverses is too large to analyze
// (in production this was a stream populate the multi-hop walk landed on -- p4
// describe of it built a >512MB string and crashed the node). The bounded
// describe must not crash AND must not block: we can't establish a stomp, so we
// accept the incoming change and let the plain backout integrate. The functional
// server runs with ROBO_STOMP_BACKOUT_RESTORE_MAX_FILES set low (see
// run-tests.sh), so a multi-file original trips the guard; the first edge to
// process the backout (Main -> DevB) proceeds and the revert lands.
// ============================================================================

export class StompBackoutRestoreOversized extends FunctionalTest {

	private mainClient!: P4Client
	private mainStompCl: number = 0

	// More files than ROBO_STOMP_BACKOUT_RESTORE_MAX_FILES (5 in the test env).
	private static readonly FILES = ['over0.txt', 'over1.txt', 'over2.txt', 'over3.txt', 'over4.txt', 'over5.txt']

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)
		this.mainClient = this.getClient('Main')

		for (const f of StompBackoutRestoreOversized.FILES) {
			await P4Util.addFileAndSubmit(this.mainClient, f, 'v1')
		}
		await this.p4.populate(this.getStreamPath('DevB'), 'Branch from Main')
		await this.p4.populate(this.getStreamPath('DevC'), 'Branch from DevB')
	}

	async run() {
		// X_orig: edit all the files and force-flow down the chain.
		for (const f of StompBackoutRestoreOversized.FILES) {
			await P4Util.editFile(this.mainClient, f, 'X-content')
		}
		this.mainStompCl = await P4Util.submit(this.mainClient,
			`Edit ${StompBackoutRestoreOversized.FILES.length} files to X-content\n#robomerge ${this.fullBranchName('DevB')}`)
		await this.waitForRobomergeIdle()

		// Backout of that multi-file edit. backout-restore on Main -> DevB
		// describes the original (more files than the cap), can't analyze it, and
		// accepts the incoming change -- the revert integrates cleanly.
		for (const f of StompBackoutRestoreOversized.FILES) {
			await P4Util.editFile(this.mainClient, f, 'v1')
		}
		await P4Util.submit(this.mainClient,
			`[Backout] of CL ${this.mainStompCl}\n#robomerge ${this.fullBranchName('DevB')}`)
		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildChainBranches(this)
	}

	async verify() {
		// Main -> DevB must NOT block: the oversized original is un-analyzable, so
		// robomerge accepts the incoming backout instead of blocking a human.
		await this.ensureNotBlocked('Main', 'DevB')

		// And the revert must have landed on DevB: every file back to v1.
		const devBClient = this.getClient('DevB')
		await devBClient.sync().catch(() => {})
		for (const f of StompBackoutRestoreOversized.FILES) {
			const got = await P4Util.readFile(devBClient, f)
			if (got !== 'v1') {
				throw new Error(`Expected DevB/${f} = 'v1' after backout, got '${got}'`)
			}
		}
	}
}

// ============================================================================
// Track changes must follow the backout through the stomp-restore hop. The
// DevC restore CL has no integration record, so track changes finds it by
// matching the #ROBOMERGE-SOURCE tag, two hops from the CL being tracked.
// ============================================================================

export class StompBackoutRestoreTrackChange extends StompBackoutRestoreBinary {

	async verify() {
		await super.verify()

		const headCL = async (stream: string) => (await this.getClient(stream).changes(1))[0]!.change

		const mainBackoutCL = await headCL('Main')
		const devBCL = await headCL('DevB')
		const devCCL = await headCL('DevC')

		const tracked = await this.trackChangeCLs(mainBackoutCL)
		for (const [stream, cl] of [['Main', mainBackoutCL], ['DevB', devBCL], ['DevC', devCCL]] as const) {
			if (!tracked.includes(String(cl))) {
				throw new Error(`Track changes from Main CL ${mainBackoutCL} is missing ${stream} CL ${cl}. Found: ${tracked.join(', ')}`)
			}
		}
	}
}
