// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Util, RobomergeBranchSpec, Stream } from '../framework'

export const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'DevBranch', streamType: 'development', parent: 'Main'}
]

// 25 files combined with the ROBO_STOMP_VERIFY_BATCH_SIZE=10 the test container
// sets in run-tests.sh forces verify to split into 3 chunks per step (where,
// source filelog, target filelog), all dispatched in parallel via Promise.all.
// Each file gets DEV_REV_COUNT separate revisions on DevBranch before the
// Main-side conflict — that way the verify result's per-file stompedRevisions
// array must have DEV_REV_COUNT entries. Pre-fix the step-4 loop only ever
// emitted ONE entry per file, so a multi-rev assertion catches that regression.
// Exercises:
//   - batched p4 where with Map<path, depotFile> lookup
//   - both batched filelog steps in _runStompedRevisionsJobs
//   - the rev0..revN walk in step 4 (previously bugged to only emit one rev)
const FILE_COUNT = 25
// Each pass is one p4 submit; the test container's setup() runs in parallel
// with every other test's setup(), so each extra pass adds load to the shared
// p4 server. Keep this small enough not to push the time-sensitive TargetTests
// over their wait budget. 2 is the minimum that still proves the step-4 fix:
// the pre-fix code would emit stompedRevisions.length === 1 regardless.
const DEV_REV_COUNT = 2
const FILENAMES = Array.from({length: FILE_COUNT}, (_, i) => `asset_${i.toString().padStart(3, '0')}.uasset`)

export class ManyFilesBinaryStomp extends FunctionalTest {

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		// Add all files in Main and submit
		const mainClient = this.getClient('Main')
		await Promise.all(FILENAMES.map(f => P4Util.addFile(mainClient, f, `initial content for ${f}`, true)))
		await mainClient.submit('Adding initial files')

		// Populate DevBranch
		await this.p4.populate(this.getStreamPath('DevBranch'), 'Initial branch from Main')

		// Edit every file in DevBranch DEV_REV_COUNT times, submitting each pass
		// as its own changelist. These are the revisions that will be stomped;
		// each must appear as a separate entry in the verify result's
		// stompedRevisions array per file.
		const devClient = this.getClient('DevBranch')
		await devClient.sync()
		for (let pass = 0; pass < DEV_REV_COUNT; pass++) {
			await Promise.all(FILENAMES.map(f => P4Util.editFile(devClient, f, `dev pass ${pass} content for ${f}`)))
			await devClient.submit(`DevBranch edits to all files, pass ${pass}`)
		}
	}

	async run() {
		// Edit every file in Main to create a conflict on each one. Robomerge
		// will then attempt to integrate Main -> DevBranch, fail on the binary
		// conflict, and pause the edge with all FILE_COUNT files in conflict.
		const mainClient = this.getClient('Main')
		await Promise.all(FILENAMES.map(f => P4Util.editFile(mainClient, f, `main conflicting content for ${f}`)))
		await mainClient.submit(`Conflicting edits to ${FILE_COUNT} files in Main`)
	}

	getBranches(): RobomergeBranchSpec[] {
		return [{
			streamDepot: this.testName,
			name: this.fullBranchName('Main'),
			streamName: 'Main',
			flowsTo: [this.fullBranchName('DevBranch')],
			forceAll: true,
			additionalSlackChannelForBlockages: this.testName
		}, {
			streamDepot: this.testName,
			name: this.fullBranchName('DevBranch'),
			streamName: 'DevBranch',
			flowsTo: [this.fullBranchName('Main')]
		}]
	}

	async verify() {
		// Before stomp: rev 1 from initial populate + DEV_REV_COUNT edit passes.
		const preStompRev = DEV_REV_COUNT + 1
		await Promise.all(FILENAMES.map(f => this.checkHeadRevision('DevBranch', f, preStompRev)))

		const result = await this.verifyAndPerformStomp('Main', 'DevBranch', this.testName)
		const files = result.verify.files

		if (!files || files.length !== FILE_COUNT) {
			this.error(files ? JSON.stringify(files) : 'no files')
			throw new Error(`Stomp verify returned ${files?.length ?? 0} files, expected ${FILE_COUNT}`)
		}

		// Every file should appear exactly once with the expected target path,
		// AND each must have DEV_REV_COUNT entries in stompedRevisions, AND none
		// of them should be marked as calc-issue or timed-out. Pre-fix step 4's
		// rev-walk emitted only the first revision (length === 1); a future
		// regression that silently routes files to calc-issue via batched-filelog
		// chunk failure would also be caught by the per-file flags.
		const seen = new Set<string>()
		for (const file of files) {
			const expectedPrefix = `//${this.testName}/DevBranch/`
			if (!file.targetFileName.startsWith(expectedPrefix)) {
				throw new Error(`Unexpected targetFileName in verify result: ${file.targetFileName}`)
			}
			if (seen.has(file.targetFileName)) {
				throw new Error(`Duplicate file in verify result: ${file.targetFileName}`)
			}
			seen.add(file.targetFileName)

			if (file.stompedRevisionsCalculationIssues || file.stompedRevisionsTimedOut) {
				throw new Error(`${file.targetFileName}: unexpectedly fell through to calc-issue/timed-out path (calcIssues=${!!file.stompedRevisionsCalculationIssues}, timedOut=${!!file.stompedRevisionsTimedOut})`)
			}
			if (!Array.isArray(file.stompedRevisions) || file.stompedRevisions.length !== DEV_REV_COUNT) {
				throw new Error(`${file.targetFileName}: expected ${DEV_REV_COUNT} stomped revisions, got ${file.stompedRevisions?.length ?? 0}`)
			}
		}
		for (const f of FILENAMES) {
			const expected = `//${this.testName}/DevBranch/${f}`
			if (!seen.has(expected)) {
				throw new Error(`Verify result missing expected file: ${expected}`)
			}
		}

		// After stomp: previous head + 1 (the stomp creates a new revision).
		await Promise.all(FILENAMES.map(f => this.checkHeadRevision('DevBranch', f, preStompRev + 1)))
		await this.ensureNotBlocked('Main', 'DevBranch')
	}
}
