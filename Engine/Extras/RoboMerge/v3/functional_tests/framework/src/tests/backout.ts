// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path'
import * as System from '../system'
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream } from '../framework'

// Exercises the user-facing backout facility (server-side p4 undo + convert-to-edit,
// submitted with the [Backout] marker). Main (A) -> Dev (B).

const streams: Stream[] = [
	{ name: 'Main', streamType: 'mainline' },
	{ name: 'Dev',  streamType: 'development', parent: 'Main' }
]

const FILENAME = 'backout-target.txt'

// A bent response is the raw node stream; its typings declare no text().
async function readBody(response: unknown): Promise<string> {
	const chunks: Buffer[] = []
	for await (const chunk of response as AsyncIterable<Buffer>) {
		chunks.push(chunk)
	}
	return Buffer.concat(chunks).toString()
}

function buildBranches(test: FunctionalTest): RobomergeBranchSpec[] {
	const main = test.fullBranchName('Main')
	const dev = test.fullBranchName('Dev')
	return [
		{
			streamDepot: test.testName,
			name: main,
			streamName: 'Main',
			flowsTo: [dev],
			forceFlowTo: [dev],
			forceAll: false,
			additionalSlackChannelForBlockages: test.testName
		},
		{
			streamDepot: test.testName,
			name: dev,
			streamName: 'Dev',
			flowsTo: [],
			forceAll: false
		}
	]
}

// ============================================================================
// Backout of an original submit: the reverse lands on Main with the [Backout]
// marker and reverts the content, and robomerge merges it forward to Dev.
// ============================================================================

export class BackoutSimple extends FunctionalTest {

	private mainClient!: P4Client
	private authorClient!: P4Client
	private devClient!: P4Client
	private targetCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams, undefined, ['testuser1', 'testuser2'])

		this.mainClient = this.getClient('Main')                  // testuser1
		this.authorClient = this.getClient('Main', 'testuser2')   // authors the change we back out
		this.devClient = this.getClient('Dev')

		await P4Util.addFileAndSubmit(this.mainClient, FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('Dev'), 'Branch from Main')
		await Promise.all([this.devClient.sync(), this.authorClient.sync()])
	}

	async run() {
		// testuser2 authors the change; testuser1 (the dev-mode user) requests the
		// backout. This lets verify() confirm attribution goes to the AUTHOR.
		this.targetCl = await P4Util.editFileAndSubmit(this.authorClient, FILENAME, 'v2')
		await this.waitForRobomergeIdle()

		const result = await this.performBackoutRequest(this.targetCl)
		if (result.statusCode !== 200) {
			throw new Error(`Backout request failed with status ${result.statusCode}`)
		}

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildBranches(this)
	}

	async verify() {
		// Main head is the backout CL: content reverted, and tagged reconsider-style
		// (owner = requester testuser1, author = testuser2, author #fyi'd).
		await this.checkFileContent('Main', FILENAME, 'v1')
		await this.checkDescriptionContainsEdit('Main',
			['[Backout]', '#ROBOMERGE-OWNER: testuser1', '#ROBOMERGE-AUTHOR: testuser2', '#fyi testuser2'])

		// ...and after submit the CL is re-owned to the original author.
		const mainChanges = await this.getClient('Main').changes(1)
		const owner = await this.p4.changeOwner(mainChanges[0].change)
		if (owner !== 'testuser2') {
			throw new Error(`Expected backout CL to be owned by the author (testuser2), got '${owner}'`)
		}

		// The backout merged forward to Dev.
		await this.checkFileContent('Dev', FILENAME, 'v1')
		await this.ensureNotBlocked('Main', 'Dev')
	}

	private async checkFileContent(stream: string, filename: string, expected: string) {
		const client = this.getClient(stream)
		await client.sync()
		const got = await P4Util.readFile(client, filename)
		if (got !== expected) {
			throw new Error(`Expected ${stream}/${filename} = '${expected}', got '${got}'`)
		}
	}
}

// ============================================================================
// Redirect detection: verifying a backout on the integrated copy (Dev) resolves
// the original submit (Main) and reports it is not the original.
// ============================================================================

export class BackoutRedirectToOriginal extends FunctionalTest {

	private mainClient!: P4Client
	private devClient!: P4Client
	private originalCl: number = 0
	private verifyResult: any = null

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devClient = this.getClient('Dev')

		await P4Util.addFileAndSubmit(this.mainClient, FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('Dev'), 'Branch from Main')
		await this.devClient.sync()
	}

	async run() {
		this.originalCl = await P4Util.editFileAndSubmit(this.mainClient, FILENAME, 'v2')
		await this.waitForRobomergeIdle()

		// The integrated copy on Dev carries #ROBOMERGE-SOURCE pointing at the
		// original on Main. Verifying it should resolve back to the original.
		const devChanges = await this.devClient.changes(1)
		const devCl = devChanges[0].change

		this.verifyResult = await this.verifyBackoutRequest(devCl)
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildBranches(this)
	}

	async verify() {
		const data = this.verifyResult && this.verifyResult.data
		if (!data) {
			throw new Error(`Backout verify returned no data: ${JSON.stringify(this.verifyResult)}`)
		}
		if (!data.original || data.original.isOriginal) {
			throw new Error(`Expected the Dev copy to be flagged as not-original: ${JSON.stringify(data.original)}`)
		}
		if (data.original.originalCl !== this.originalCl) {
			throw new Error(`Expected original CL ${this.originalCl}, got ${data.original.originalCl}`)
		}
	}
}

// ============================================================================
// Disabled node: a node with enableBackout:false refuses backout with the generic
// refusal, execute is rejected, and the content is left untouched.
// ============================================================================

export class BackoutDisabledNode extends FunctionalTest {

	private mainClient!: P4Client
	private targetCl: number = 0
	private executeStatus: number = 0
	private executeMessage: string = ''

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')

		await P4Util.addFileAndSubmit(this.mainClient, FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('Dev'), 'Branch from Main')
	}

	async run() {
		this.targetCl = await P4Util.editFileAndSubmit(this.mainClient, FILENAME, 'v2')
		await this.waitForRobomergeIdle()

		const exec = await this.performBackoutRequest(this.targetCl)
		this.executeStatus = exec.statusCode
		this.executeMessage = await readBody(exec.body)

		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		const branches = buildBranches(this)
		branches[0].enableBackout = false // Main: backout disabled at the node level
		return branches
	}

	async verify() {
		// Execute is refused, with the same message as any other refusal so it does not
		// say which bot or node disabled backout...
		if (this.executeStatus !== 400) {
			throw new Error(`Expected execute to be refused (400), got ${this.executeStatus}`)
		}
		if (this.executeMessage !== 'You are not permitted to back out this changelist.') {
			throw new Error(`Expected the generic refusal, got '${this.executeMessage}'`)
		}
		// ...and no backout CL landed: Main's head is still the original edit.
		const mainChanges = await this.getClient('Main').changes(1)
		if (mainChanges[0].change !== this.targetCl) {
			throw new Error(`Expected Main head to remain CL ${this.targetCl} (backout refused), got ${mainChanges[0].change}`)
		}
	}
}

// ============================================================================
// Multi-file backout: a changelist touching several files. Guards the 'p4 undo'
// single-filespec behaviour (it takes one wildcard, not a list of files).
// ============================================================================

const MULTI_FILES = ['backout-a.txt', 'backout-b.txt', 'backout-c.txt']

export class BackoutMultiFile extends FunctionalTest {

	private mainClient!: P4Client
	private devClient!: P4Client
	private targetCl: number = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devClient = this.getClient('Dev')

		for (const f of MULTI_FILES) {
			await P4Util.addFileAndSubmit(this.mainClient, f, 'v1')
		}
		await this.p4.populate(this.getStreamPath('Dev'), 'Branch from Main')
		await this.devClient.sync()
	}

	async run() {
		// Edit all files in one changelist, then back it out.
		for (const f of MULTI_FILES) {
			await P4Util.editFile(this.mainClient, f, 'v2')
		}
		this.targetCl = await P4Util.submit(this.mainClient, 'edit all files')
		await this.waitForRobomergeIdle()

		const result = await this.performBackoutRequest(this.targetCl)
		if (result.statusCode !== 200) {
			throw new Error(`Backout request failed with status ${result.statusCode}`)
		}
		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildBranches(this)
	}

	async verify() {
		// Backout reverts every file to v1 on Main (deterministic).
		const mainC = this.getClient('Main')
		await mainC.sync()
		for (const f of MULTI_FILES) {
			const m = await P4Util.readFile(mainC, f)
			if (m !== 'v1') {
				throw new Error(`Expected Main/${f} = 'v1' after backout, got '${m}'`)
			}
		}
		// ...and propagates forward to Dev (backout-restore enabled by default
		// correctly classifies a plain backout as 'normal' and proceeds).
		await this.waitForRobomergeIdle()
		const devC = this.getClient('Dev')
		await devC.sync()
		for (const f of MULTI_FILES) {
			const d = await P4Util.readFile(devC, f)
			if (d !== 'v1') {
				throw new Error(`Expected Dev/${f} = 'v1' after backout, got '${d}'`)
			}
		}
		await this.ensureNotBlocked('Main', 'Dev')
	}
}

// ============================================================================
// Edge-server checkout: a file exclusively opened (+l) on another edge server
// is invisible to a commit-side `p4 opened -a`, but shows under `p4 opened -x`.
// Verify must surface it as an opened-elsewhere warning instead of proceeding
// blindly (execute would later fail with "can't open exclusive file").
// Main's user workspace is pinned to the edge so the checkout lives there.
// ============================================================================

const LOCKED_FILE = 'backout-locked.uasset'

export class BackoutEdgeServerCheckout extends FunctionalTest {

	private mainClient!: P4Client
	private targetCl: number = 0
	private verifyResult: any = null

	getEdgePinnedStreams() { return ['Main'] }

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')

		await P4Util.addFileAndSubmit(this.mainClient, LOCKED_FILE, 'v1', true)
		await this.p4.populate(this.getStreamPath('Dev'), 'Branch from Main')
	}

	async run() {
		// The backout target: make the file exclusive-open (+l) at head so a later
		// `p4 edit` takes a global exclusive lock the commit's -x check can see.
		await this.mainClient.edit(LOCKED_FILE, ['-t', 'binary+l'])
		await System.writeFile(Path.join(this.mainClient.root, LOCKED_FILE), 'v2')
		this.targetCl = await P4Util.submit(this.mainClient, `Edit ${LOCKED_FILE}`)
		await this.waitForRobomergeIdle()

		// Leave the file checked out on the edge workspace (holds the exclusive lock).
		await this.mainClient.edit(LOCKED_FILE)

		this.verifyResult = await this.verifyBackoutRequest(this.targetCl)
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildBranches(this)
	}

	async verify() {
		const data = this.verifyResult && this.verifyResult.data
		if (!data) {
			throw new Error(`Backout verify returned no data: ${JSON.stringify(this.verifyResult)}`)
		}
		const warnings = data.warnings || []
		if (!warnings.some((w: any) => w.kind === 'opened-elsewhere')) {
			throw new Error(`Expected an 'opened-elsewhere' warning for the edge-server checkout, got ${JSON.stringify(warnings)}`)
		}
	}
}

// ============================================================================
// Warning acknowledgement: a non-interactive caller must name back the
// non-blocking warnings before execute will run. The confirmation page shows
// them to a person; an API or MCP caller sees nothing unless it asks.
// ============================================================================

export class BackoutRequiresAcknowledgement extends FunctionalTest {

	private mainClient!: P4Client
	private devClient!: P4Client
	private devCl: number = 0
	private refused: any = null
	private acknowledged: any = null

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		this.mainClient = this.getClient('Main')
		this.devClient = this.getClient('Dev')

		await P4Util.addFileAndSubmit(this.mainClient, FILENAME, 'v1')
		await this.p4.populate(this.getStreamPath('Dev'), 'Branch from Main')
		await this.devClient.sync()
	}

	async run() {
		await P4Util.editFileAndSubmit(this.mainClient, FILENAME, 'v2')
		await this.waitForRobomergeIdle()

		// The copy on Dev carries #ROBOMERGE-SOURCE, so verify reports a non-blocking
		// 'not-original' warning. Nothing blocks, so acknowledgement is the only thing
		// between the caller and a submitted revert.
		const devChanges = await this.devClient.changes(1)
		this.devCl = devChanges[0].change

		this.refused = await this.performBackoutRequest(this.devCl)
		this.acknowledged = await this.performBackoutRequest(this.devCl, undefined, 'not-original')
	}

	getBranches(): RobomergeBranchSpec[] {
		return buildBranches(this)
	}

	async verify() {
		if (this.refused.statusCode !== 400) {
			throw new Error(`Expected 400 for an unacknowledged backout, got ${this.refused.statusCode}`)
		}
		// Any 400 would pass the check above; make sure it was the acknowledgement one.
		const refusedMessage = await readBody(this.refused.body)
		if (!refusedMessage.includes('not acknowledged') || !refusedMessage.includes('not-original')) {
			throw new Error(`Expected an unacknowledged not-original refusal, got '${refusedMessage}'`)
		}
		if (this.acknowledged.statusCode !== 200) {
			throw new Error(`Expected 200 once acknowledged, got ${this.acknowledged.statusCode}`)
		}

		// The acknowledged call must actually have backed the change out, or this test
		// would pass on status codes alone.
		await this.checkDescriptionContainsEdit('Dev', ['[Backout]'])
		await this.devClient.sync()
		const content = await P4Util.readFile(this.devClient, FILENAME)
		if (content !== 'v1') {
			throw new Error(`Expected Dev/${FILENAME} reverted to 'v1', got '${content}'`)
		}
	}
}
