// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Client, P4Util, RobomergeBranchSpec, Stream, WORKSPACES_ROOT } from '../framework'
import { Perforce } from '../test-perforce'

// Reproduces the prod incident on the special robomerge instance: a [Backout] that reached a
// stream by cascading across a SERVER boundary carries a header CL number from the OTHER
// server. When the downstream same-server edge (here Incoming -> Dev, both on server B)
// classifies that backout, it describes the header CL on B. That CL number is not a valid
// changelist on B, so `p4 describe` throws "NNN - no such changelist." Before the fix that
// throw escaped classifyBackoutRestore and surfaced as a bogus 'commit failure' block
// (backout-restore.ts describeBounded now swallows it and derives the original from the
// backout CL's own reverted revisions instead).
//
// Topology (mirrors production):
//   A/Main  --cross-server transfer-->  B/Incoming  --same-server integrate-->  B/Dev
// Backout-restore only runs on the same-server integrate path, so the crash lands on the
// Incoming -> Dev edge -- exactly like NITRO's Incoming -> Dev-Release edge.
//
// Regression assertion: after the backout, Incoming -> Dev is NOT blocked and Dev holds the
// reverted content. Pre-fix the edge blocked and Dev kept the backed-out revision.

const SOURCE_DEPOT = 'CSBRForeignA'
const TARGET_DEPOT = 'CSBRForeignB'

const FILENAME = 'file.txt'
const CONTENT_V1 = 'content-v1'
const CONTENT_V2 = 'content-v2'

// The [Backout] header CL. In production this is the SOURCE server's real changelist for
// X_orig -- a large, many-digit number that is not a valid changelist on the transfer target.
// A functional server B only ever reaches a two-digit CL, so this 7-digit number is reliably
// absent there (verified by a precondition check in run()). It also clears detectBackout's
// 4-digit minimum, which the tiny CL numbers server A hands out in tests would not -- without
// that, backoutSourceCl parses as null and backout-restore never engages.
const FOREIGN_BACKOUT_CL = 5561321

export class CrossServerBackoutRestoreForeignCl extends FunctionalTest {

	private sourceClient: P4Client
	private incomingClient: P4Client
	private devClient: P4Client

	private readonly sourceStream: Stream = {
		name: 'Main', streamType: 'mainline', depotName: SOURCE_DEPOT
	}
	private readonly incomingStream: Stream = {
		name: 'Incoming', streamType: 'mainline', depotName: TARGET_DEPOT
	}
	private readonly devStream: Stream = {
		name: 'Dev', streamType: 'development', parent: 'Incoming', depotName: TARGET_DEPOT
	}

	constructor(p4: Perforce, private readonly p4b: Perforce) {
		super(p4)

		// Source lives on the commit server and drives idle determination, so register it.
		this.sourceClient = this.p4Client('testuser1', 'Main', SOURCE_DEPOT)

		// The two server-B clients are built by hand (not via p4Client) so they aren't added to
		// the framework's clients map -- the idle check must stay driven by the source on A, and
		// their p4 handle is p4b, not the commit server. They exist only for setup + verify reads.
		const incomingWs = this.workspaceName('testuser1', 'Incoming_B')
		this.incomingClient = new P4Client(this.p4b, 'testuser1', incomingWs,
			WORKSPACES_ROOT + incomingWs, this.getStreamPath('Incoming', TARGET_DEPOT), 'Incoming')

		const devWs = this.workspaceName('testuser1', 'Dev_B')
		this.devClient = new P4Client(this.p4b, 'testuser1', devWs,
			WORKSPACES_ROOT + devWs, this.getStreamPath('Dev', TARGET_DEPOT), 'Dev')
	}

	async setup() {
		// Server A: depot, Main stream, workspace, placeholder so the stream isn't empty.
		await this.p4.depot('stream', this.depotSpec(SOURCE_DEPOT))
		await this.p4.stream(this.streamSpec(this.sourceStream))
		await this.sourceClient.create(P4Util.specForClient(this.sourceClient))
		await P4Util.addFileAndSubmit(this.sourceClient, 'placeholder.txt', 'placeholder')

		// Server B: Incoming (mainline) plus Dev (child). Dev is populated from Incoming so the
		// downstream edge has a real target to integrate into. The Incoming placeholder is added
		// directly (not transferred) so both streams exist before robomerge starts.
		await this.p4b.depot('stream', this.depotSpec(TARGET_DEPOT))
		await this.p4b.stream(this.streamSpec(this.incomingStream))
		await this.p4b.stream(this.streamSpec(this.devStream))
		await this.incomingClient.create(P4Util.specForClient(this.incomingClient))
		await P4Util.addFileAndSubmit(this.incomingClient, 'placeholder.txt', 'placeholder')
		await this.p4b.populate(this.getStreamPath('Dev', TARGET_DEPOT), 'Branch Dev from Incoming')
		await this.devClient.create(P4Util.specForClient(this.devClient))
	}

	async run() {
		// F originates on A at runtime (pre-robomerge CLs are never re-transferred), so it flows
		// A/Main -> B/Incoming -> B/Dev cleanly. No divergence anywhere: the backout is a clean
		// revert, which is exactly the shape the prod incident had.
		await P4Util.addFileAndSubmit(this.sourceClient, FILENAME, CONTENT_V1)
		await this.waitForRobomergeIdle()

		// X_orig: the change the backout below reverses (real content edit that flows to Dev).
		await P4Util.editFileAndSubmit(this.sourceClient, FILENAME, CONTENT_V2)
		await this.waitForRobomergeIdle()

		// The backout header CL must be absent on server B (the crux of the scenario). Assert it
		// so a coincidence fails loudly rather than passing for the wrong reason.
		if (await this.clExistsOnServerB(FOREIGN_BACKOUT_CL)) {
			throw new Error(`Precondition failed: CL ${FOREIGN_BACKOUT_CL} exists on server B; ` +
				`cannot reproduce the foreign-header-CL scenario`)
		}

		// Backout: genuinely reverts F to v1, but its header cites the foreign source-server CL
		// (as a real cross-server-transferred backout would). When the same-server Incoming -> Dev
		// edge classifies it, backout-restore describes that CL on B; pre-fix the resulting
		// "no such changelist" throw surfaced as a spurious 'commit failure' block. Post-fix the
		// throw is swallowed and the original is derived from the backout's own reverted revisions.
		await P4Util.editFile(this.sourceClient, FILENAME, CONTENT_V1)
		await P4Util.submit(this.sourceClient, `[Backout] of CL ${FOREIGN_BACKOUT_CL}`)
		await this.waitForRobomergeIdle()
	}

	getBranches(): RobomergeBranchSpec[] {
		const main = this.fullBranchName('Main')
		const incoming = this.fullBranchName('Incoming')
		const dev = this.fullBranchName('Dev')
		return [
			{
				streamDepot: SOURCE_DEPOT,
				name: main,
				streamName: 'Main',
				flowsTo: [incoming],
				forceAll: true
			},
			{
				streamDepot: TARGET_DEPOT,
				name: incoming,
				streamName: 'Incoming',
				streamServer: 'serverB',
				flowsTo: [dev],
				forceFlowTo: [dev],
				forceAll: false
			},
			{
				streamDepot: TARGET_DEPOT,
				name: dev,
				streamName: 'Dev',
				streamServer: 'serverB',
				flowsTo: []
			}
		]
	}

	async verify() {
		// Regression: the same-server downstream edge must not be blocked by the foreign header
		// CL. Pre-fix it blocked with a 'commit failure' from the describe throw.
		await this.ensureNotBlocked('Main', 'Incoming')
		await this.ensureNotBlocked('Incoming', 'Dev')

		// And the backout must have landed on Dev: content reverted to v1, not stuck at v2.
		await this.devClient.sync().catch(() => {})
		const content = await this.devClient.print(FILENAME)
		if (!content.includes(CONTENT_V1)) {
			throw new Error(`Dev/${FILENAME} expected '${CONTENT_V1}' after backout, got '${content}'`)
		}
		if (content.includes(CONTENT_V2)) {
			throw new Error(`Dev/${FILENAME} still holds '${CONTENT_V2}'; backout did not land: '${content}'`)
		}
	}

	// True if `cl` is a real changelist on server B. p4 describe throws the [Error, output]
	// tuple with "no such changelist" when it isn't.
	private async clExistsOnServerB(cl: number): Promise<boolean> {
		try {
			await this.p4b.describe(cl)
			return true
		}
		catch (e) {
			const output = String(Array.isArray(e) ? e[1] : e)
			if (output.includes('no such changelist')) {
				return false
			}
			throw e
		}
	}
}
