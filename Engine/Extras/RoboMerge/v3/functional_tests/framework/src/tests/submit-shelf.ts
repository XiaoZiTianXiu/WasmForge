// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Path from 'path'
import { EdgeProperties, P4Util, retryWithBackoff } from '../framework'
import { SimpleMainAndReleaseTestBase, streams } from '../SimpleMainAndReleaseTestBase'
import * as System from '../system'

const MERGED = 'Initial content\n\nedited in Main\n\nedited in Release\n'

const SPLIT = 'Unrelated content\n\nsplit out of the Release change\n'

// How the resolver treats other.txt, which merges cleanly: merge it, null merge it (drop the
// change), leave it out of the shelf, or merge it and then write this content
type OtherFile = 'merge' | 'null' | 'omit' | { content: string }

// submit_shelf: an automated resolver (testuser2's own workspace and user) resolves the blocked
// Release -> Main merge and shelves it; the functional-test op user (testuser1) then asks
// RoboMerge to submit the shelf. The Release change edits test.txt, which conflicts with Main,
// and other.txt, which merges cleanly.
abstract class SubmitShelfTestBase extends SimpleMainAndReleaseTestBase {
	protected conflictCl = 0

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams, undefined, ['testuser1', 'testuser2'])
		const main = this.getClient('Main')
		await P4Util.addFileAndSubmit(main, 'test.txt', 'Initial content\n')
		await P4Util.addFileAndSubmit(main, 'other.txt', 'Other content\n')
		await P4Util.addFileAndSubmit(main, 'unrelated.txt', 'Unrelated content\n')
		await this.initialPopulate()
		await P4Util.editFileAndSubmit(main, 'test.txt', 'Initial content\n\nedited in Main\n')
	}

	async run() {
		const release = this.getClient('Release')
		await release.sync()
		await P4Util.editFile(release, 'test.txt', 'Initial content\n\nedited in Release\n')
		await P4Util.editFile(release, 'other.txt', 'Other content\n\nedited in Release\n')
		await P4Util.submit(release, 'Edited test.txt and other.txt')
	}

	// Whether the blockage offers Submit Shelf to the caller
	protected async checkSubmitShelfOffered(expected: boolean) {
		const offered = !!(await this.getBranchState('Release')).getConflictOps(this.fullBranchName('Main')).submitShelf
		if (offered !== expected) {
			throw new Error(`Submit Shelf ${expected ? 'should' : 'should not'} be offered for the Release -> Main blockage`)
		}
	}

	protected async blockedCl() {
		await this.ensureBlocked('Release', 'Main')
		const edgeState = await this.getEdgeState('Release', 'Main')
		if (!edgeState.conflict || !edgeState.conflict.change) {
			throw new Error('no conflict cl in edge state')
		}
		return edgeState.conflict.change
	}

	// What the resolver does: integrate the blocked CL into Main in its own workspace, resolve
	// it (test.txt by hand), optionally move part of the change into another file, shelve, revert.
	protected async createResolverShelf(cl: number, other: OtherFile = 'merge', split = false) {
		const resolver = this.getClient('Main', 'testuser2')
		await resolver.sync()
		const shelfCl = await resolver.newChange(`Resolve merge of CL ${cl}`)
		const integrate = (file: string) => resolver.integrate(`${this.getStreamPath('Release')}/${file}@=${cl}`,
			`${this.getStreamPath('Main')}/${file}`, ['-c', shelfCl.toString()])

		if (other !== 'omit') {
			await integrate('other.txt')
			await resolver.resolve(other === 'null' ? 'ay' : 'am', shelfCl)
			if (typeof other === 'object') {
				await resolver.edit('other.txt', ['-c', shelfCl.toString()])
				await System.writeFile(Path.join(resolver.root, 'other.txt'), other.content)
			}
		}
		await integrate('test.txt')
		await resolver.resolve('ay', shelfCl)
		await resolver.edit('test.txt', ['-c', shelfCl.toString()])
		await System.writeFile(Path.join(resolver.root, 'test.txt'), MERGED)
		if (split) {
			await resolver.edit('unrelated.txt', ['-c', shelfCl.toString()])
			await System.writeFile(Path.join(resolver.root, 'unrelated.txt'), SPLIT)
		}
		await resolver.shelve(shelfCl)
		await resolver.revert(shelfCl)
		return shelfCl
	}

	// Read on the commit server, so it holds when the workspaces are on an edge server
	protected async checkContent(expected: [string, string][]) {
		for (const [file, content] of expected) {
			const actual = (await this.p4.printDepot(`${this.getStreamPath('Main')}/${file}`)).replace(/\r\n/g, '\n')
			if (actual !== content) {
				throw new Error(`${file} should be:\n${content}\nbut is:\n${actual}`)
			}
		}
	}

	// The latest Main change's description must have every one of `present` and none of `absent`
	protected async checkDescription(submittedCl: number, present: string[], absent: string[] = []) {
		const latest = await this.p4.latestChange(this.getStreamPath('Main'))
		if (latest.change !== submittedCl) {
			throw new Error(`Latest change in Main is ${latest.change}, submit_shelf returned ${submittedCl}`)
		}
		for (const tag of present) {
			if (latest.description.indexOf(tag) < 0) {
				throw new Error(`Submitted description is missing "${tag}":\n${latest.description}`)
			}
		}
		for (const tag of absent) {
			if (latest.description.indexOf(tag) >= 0) {
				throw new Error(`Submitted description should not have "${tag}":\n${latest.description}`)
			}
		}
	}

	protected async expectQueued(cl: number, shelfCl: number, resolvedBy?: string) {
		const result = await this.performSubmitShelfRequest('Release', 'Main', cl, shelfCl, resolvedBy)
		if (result.statusCode !== 200 || !/queued/.test(result.message)) {
			throw new Error(`submit_shelf returned ${result.statusCode} "${result.message}", expected it to be queued`)
		}
	}

	// Queued; once Robomerge is idle the merge is in Main and the edge is clear. Returns the merge CL.
	protected async expectSubmitted(cl: number, shelfCl: number, resolvedBy?: string) {
		await this.expectQueued(cl, shelfCl, resolvedBy)
		await this.waitForRobomergeIdle()
		await this.ensureNotBlocked('Release', 'Main')
		return (await this.p4.latestChange(this.getStreamPath('Main'))).change
	}

	// Refused straight away, before anything is queued
	protected async expectRefused(cl: number, shelfCl: number, statusCode: number, messagePattern: RegExp) {
		const result = await this.performSubmitShelfRequest('Release', 'Main', cl, shelfCl)
		if (result.statusCode !== statusCode || !messagePattern.test(result.message)) {
			throw new Error(`submit_shelf returned ${result.statusCode} "${result.message}", expected ${statusCode} matching ${messagePattern}`)
		}
		await this.waitForRobomergeIdle()
		await this.checkUnchanged(shelfCl, 2)
	}

	// Queued, then refused once Robomerge tried the shelf: the conflict's status carries the reason
	protected async expectRefusedLater(cl: number, shelfCl: number, messagePattern: RegExp, testRev = 2) {
		await this.expectQueued(cl, shelfCl)
		const status = await retryWithBackoff('no shelf submit outcome', async () => {
			const current = (await this.getBranchState('Release')).getShelfSubmitStatus(this.fullBranchName('Main'))
			return current && current.state !== 'queued' ? current : null
		})
		if (status.state !== 'refused' || !messagePattern.test(status.message || '')) {
			throw new Error(`Shelf submit status is ${JSON.stringify(status)}, expected refused matching ${messagePattern}`)
		}
		await this.waitForRobomergeIdle()
		await this.checkUnchanged(shelfCl, testRev)
	}

	// A refusal leaves the edge blocked, Main untouched and the shelf in place
	private async checkUnchanged(shelfCl: number, testRev: number) {
		await Promise.all([
			this.ensureBlocked('Release', 'Main'),
			this.checkHeadRevision('Main', 'test.txt', testRev),
			this.checkHeadRevision('Main', 'other.txt', 1)
		])
		if ((await this.p4.shelvedFiles(shelfCl)).length === 0) {
			throw new Error(`A refused submit_shelf must leave shelf ${shelfCl} alone`)
		}
	}
}

export class SubmitShelf extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		await this.checkSubmitShelfOffered(true)
		const shelfCl = await this.createResolverShelf(cl)
		const submittedCl = await this.expectSubmitted(cl, shelfCl)

		await Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 3),
			this.checkHeadRevision('Main', 'other.txt', 2)
		])

		await this.checkContent([['test.txt', MERGED], ['other.txt', 'Other content\n\nedited in Release\n']])

		// a person submitting a shelf owns the merge
		await this.checkDescription(submittedCl, ['#ROBOMERGE-CONFLICT resolved by testuser1', '#ROBOMERGE-OWNER: testuser1', '#ROBOMERGE-SOURCE:'])

		if ((await this.p4.shelvedFiles(shelfCl)).length !== 0) {
			throw new Error(`Shelf ${shelfCl} should be deleted after the submit`)
		}

		const reply = `resolved by testuser1 (shelf ${shelfCl}), submitted as CL ${submittedCl}`
		await retryWithBackoff(`no "${reply}" thread reply`, async () => {
			const messages = await this.getSlackThreadMessages(cl, 'Main')
			return messages.some(message => message.indexOf(reply) >= 0) || null
		})
	}
}

// An automated resolver's resolution that reshapes the change: other.txt's change is dropped with
// a null merge and part of the change is moved into unrelated.txt, a file the Release change
// never touched. Named with resolvedBy, the resolver doesn't become the merge's owner.
export class SubmitShelfReshaped extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		const shelfCl = await this.createResolverShelf(cl, 'null', true)
		const submittedCl = await this.expectSubmitted(cl, shelfCl, 'ART')
		await this.checkDescription(submittedCl, ['#ROBOMERGE-CONFLICT resolved by ART'], ['#ROBOMERGE-OWNER'])
		await Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 3),
			this.checkHeadRevision('Main', 'other.txt', 2),
			this.checkHeadRevision('Main', 'unrelated.txt', 2)
		])
		await this.checkContent([['test.txt', MERGED], ['other.txt', 'Other content\n'], ['unrelated.txt', SPLIT]])
	}
}

// Leaving a file of the change out of the shelf would leave it unmerged: it needs at least a null merge
export class SubmitShelfNotFullyIntegrated extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		const shelfCl = await this.createResolverShelf(cl, 'omit')
		await this.expectRefusedLater(cl, shelfCl, new RegExp(`does not integrate all of CL ${cl}.*/Main/other\\.txt`))
	}
}

export class SubmitShelfWrongCl extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		const shelfCl = await this.createResolverShelf(cl)
		await this.expectRefused(cl - 1, shelfCl, 400, /does not match blockage change CL/)
	}
}

// disallowShelfSubmit on the source node reaches its edges, like disallowSkip
export class SubmitShelfDisallowedOnNode extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		await this.checkSubmitShelfOffered(false)
		const shelfCl = await this.createResolverShelf(cl)
		await this.expectRefused(cl, shelfCl, 400, /not allowed on/)
	}

	getBranches() {
		const [main, release] = super.getBranches()
		return [main, { ...release, disallowShelfSubmit: true }]
	}
}

export class SubmitShelfDisallowed extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		await this.checkSubmitShelfOffered(false)
		const shelfCl = await this.createResolverShelf(cl)
		await this.expectRefused(cl, shelfCl, 400, /not allowed on/)
	}

	getEdges(): EdgeProperties[] {
		return [{ from: this.fullBranchName('Release'), to: this.fullBranchName('Main'), disallowShelfSubmit: true }]
	}
}

// Main changes after the resolver shelved: submitting the shelf would overwrite that change
export class SubmitShelfTargetMoved extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		const shelfCl = await this.createResolverShelf(cl)

		// testuser1's Main workspace made the last change there, so it is already at head
		const main = this.getClient('Main')
		await P4Util.editFileAndSubmit(main, 'test.txt', 'Initial content\n\nedited in Main\n\nedited in Main again\n')

		await this.expectRefusedLater(cl, shelfCl, /out of date.*test\.txt \(shelved at #2, target at #3\)/i, 3)
	}
}

// The resolver also edits other.txt after its clean merge: that content is what gets submitted
export class SubmitShelfEditsCleanMerge extends SubmitShelfTestBase {
	async verify() {
		const cl = await this.blockedCl()
		const content = 'Other content\n\nedited in Release\n\nand by the resolver\n'
		const shelfCl = await this.createResolverShelf(cl, { content })
		await this.expectSubmitted(cl, shelfCl)
		await this.checkHeadRevision('Main', 'other.txt', 2)
		await this.checkContent([['test.txt', MERGED], ['other.txt', content]])
	}
}

// The same flows with Main's user workspaces, the resolver's included, on an edge server: the
// shelf is made on the edge and promoted, and RoboMerge takes it from the commit server

export class SubmitShelfFromEdge extends SubmitShelf {
	getEdgePinnedStreams() { return ['Main'] }
}

export class SubmitShelfReshapedFromEdge extends SubmitShelfReshaped {
	getEdgePinnedStreams() { return ['Main'] }
}

export class SubmitShelfTargetMovedFromEdge extends SubmitShelfTargetMoved {
	getEdgePinnedStreams() { return ['Main'] }
}

const FIXED = 'Initial content\n\nfixed\n'

// submit_shelf_as: testuser2 (say, an agent fixing the build) edits Main in its own workspace and
// shelves it, with no blockage behind it; the functional-test op user (testuser1) has RoboMerge
// submit it to Main owned by testuser2. Main flows to Release, so the change must merge on.
abstract class SubmitShelfAsTestBase extends SimpleMainAndReleaseTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams, undefined, ['testuser1', 'testuser2'])
		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content\n')
		await this.initialPopulate()
	}

	async run() {
	}

	getBranches() {
		const branch = (stream: string, to: string[]) => ({
			streamDepot: this.constructor.name,
			name: this.fullBranchName(stream),
			streamName: stream,
			flowsTo: to.map(str => this.fullBranchName(str)),
			forceAll: true
		})
		return [branch('Main', ['Release']), branch('Release', [])]
	}

	protected async createFixShelf(description: string) {
		const fixer = this.getClient('Main', 'testuser2')
		// a second shelf finds the workspace already up to date, which p4 reports as an error
		await fixer.sync().catch(err => {
			if (!/up-to-date/.test(String(err))) {
				throw err
			}
		})
		const shelfCl = await fixer.newChange(description)
		await fixer.edit('test.txt', ['-c', shelfCl.toString()])
		await System.writeFile(Path.join(fixer.root, 'test.txt'), FIXED)
		await fixer.shelve(shelfCl)
		await fixer.revert(shelfCl)
		return shelfCl
	}

	protected async expectRefused(shelfCl: number, user: string, statusCode: number, messagePattern: RegExp) {
		const result = await this.performSubmitShelfAsRequest(shelfCl, user)
		if (result.statusCode !== statusCode || !messagePattern.test(result.message)) {
			throw new Error(`submit_shelf_as returned ${result.statusCode} "${result.message}", expected ${statusCode} matching ${messagePattern}`)
		}
		if ((await this.p4.shelvedFiles(shelfCl)).length === 0) {
			throw new Error(`A refused submit_shelf_as must leave shelf ${shelfCl} alone`)
		}
	}
}

export class SubmitShelfAs extends SubmitShelfAsTestBase {
	async verify() {
		const shelfCl = await this.createFixShelf('Fix the build\n#ROBOMERGE-OWNER: someone.else\n')
		const result = await this.performSubmitShelfAsRequest(shelfCl, 'testuser2')
		if (result.statusCode !== 200 || !result.submittedCl) {
			throw new Error(`submit_shelf_as returned ${result.statusCode} "${result.message}", expected a submitted CL`)
		}

		const owner = await this.p4.changeOwner(result.submittedCl)
		if (owner !== 'testuser2') {
			throw new Error(`CL ${result.submittedCl} should be owned by testuser2, not ${owner}`)
		}
		const latest = await this.p4.latestChange(this.getStreamPath('Main'))
		if (latest.change !== result.submittedCl) {
			throw new Error(`Latest change in Main is ${latest.change}, submit_shelf_as returned ${result.submittedCl}`)
		}
		for (const tag of ['Fix the build', '#ROBOMERGE-AUTHOR: testuser2', '#ROBOMERGE-SUBMITTED-BY: testuser1']) {
			if (latest.description.indexOf(tag) < 0) {
				throw new Error(`Submitted description is missing "${tag}":\n${latest.description}`)
			}
		}
		if (latest.description.indexOf('someone.else') >= 0) {
			throw new Error(`The shelf's #ROBOMERGE-OWNER should be dropped:\n${latest.description}`)
		}
		if ((await this.p4.shelvedFiles(shelfCl)).length !== 0) {
			throw new Error(`Shelf ${shelfCl} should be deleted after the submit`)
		}

		const content = (await this.p4.printDepot(`${this.getStreamPath('Main')}/test.txt`)).replace(/\r\n/g, '\n')
		if (content !== FIXED) {
			throw new Error(`Main test.txt should be the shelf's content, but is:\n${content}`)
		}

		// the new tags parse, so the change merges on rather than blocking Main with a syntax error
		await this.waitForRobomergeIdle()
		await this.ensureNotBlocked('Main', 'Release')
		await this.checkHeadRevision('Release', 'test.txt', 2)
		const merged = await this.p4.latestChange(this.getStreamPath('Release'))
		if (merged.description.indexOf('#ROBOMERGE-AUTHOR: testuser2') < 0 || merged.description.indexOf('SUBMITTED-BY') >= 0) {
			throw new Error(`The merge to Release should credit testuser2 and drop SUBMITTED-BY:\n${merged.description}`)
		}
	}
}

export class SubmitShelfAsRefused extends SubmitShelfAsTestBase {
	async verify() {
		await this.expectRefused(await this.createFixShelf('Fix\n#ROBOMERGE-SOURCE: CL 1 in //Other/Main\n'), 'testuser2', 400, /use submit_shelf/)
		await this.expectRefused(await this.createFixShelf('Fix\n#ROBOMERG-OWNER: someone\n'), 'testuser2', 400, /would block/)

		const missing = await this.performSubmitShelfAsRequest(999999, 'testuser2')
		if (missing.statusCode !== 400 || !/does not exist/.test(missing.message)) {
			throw new Error(`submit_shelf_as of a missing shelf returned ${missing.statusCode} "${missing.message}"`)
		}

		const shelfCl = await this.createFixShelf('Fix the build\n')
		await this.expectRefused(shelfCl, 'no.such.user', 400, /no Perforce user no\.such\.user/)

		// Main changes after the shelf was made: submitting it would overwrite that change
		await P4Util.editFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content\n\nedited in Main\n')
		await this.expectRefused(shelfCl, 'testuser2', 400, /out of date.*test\.txt \(shelved at #1, target at #2\)/i)
		await this.checkHeadRevision('Main', 'test.txt', 2)
	}
}

// The shelf is made on an edge server and promoted; RoboMerge deletes it there
export class SubmitShelfAsFromEdge extends SubmitShelfAs {
	getEdgePinnedStreams() { return ['Main'] }
}

// An integration error: the Release change only moves test.txt into a path Release isolates, so p4
// won't integrate the move/delete without its move/add, for RoboMerge or the resolver. The
// resolver deletes test.txt from Main by hand and shelves that. A later move of other.txt still blocks.
export class SubmitShelfIntegrationError extends SubmitShelfTestBase {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces([streams[0], { ...streams[1], paths: ['isolate Isolated/...'] }], undefined, ['testuser1', 'testuser2'])
		const main = this.getClient('Main')
		await P4Util.addFileAndSubmit(main, 'test.txt', 'Initial content\n')
		await P4Util.addFileAndSubmit(main, 'other.txt', 'Other content\n')
		await this.initialPopulate()
	}

	async run() {
		const release = this.getClient('Release')
		await release.sync()
		await P4Util.moveFileAndSubmit(release, 'test.txt', 'Isolated/test.txt', 'Moved test.txt out of the merge')
	}

	async verify() {
		const cl = await this.blockedCl()
		const kind = (await this.getEdgeState('Release', 'Main')).getBlockageKind()
		if (kind !== 'Integration error') {
			throw new Error(`Release -> Main should be blocked by an integration error, not ${kind}`)
		}
		await this.checkSubmitShelfOffered(true)

		const resolver = this.getClient('Main', 'testuser2')
		await resolver.sync()
		const shelfCl = await resolver.newChange(`Resolve merge of CL ${cl}`)
		await resolver.delete('test.txt', ['-c', shelfCl.toString()])
		await resolver.shelve(shelfCl)
		await resolver.revert(shelfCl)

		const submittedCl = await this.expectSubmitted(cl, shelfCl)
		await this.checkDescription(submittedCl, ['#ROBOMERGE-CONFLICT resolved by testuser1'])
		await this.checkHeadRevision('Main', 'test.txt', 2)
		if ((await this.p4.shelvedFiles(shelfCl)).length !== 0) {
			throw new Error(`Shelf ${shelfCl} should be deleted after the submit`)
		}

		// Skipping the merged CL is only for that CL: the next move blocks as before
		await P4Util.moveFileAndSubmit(this.getClient('Release'), 'other.txt', 'Isolated/other.txt', 'Moved other.txt out of the merge')
		const next = await retryWithBackoff('Release -> Main not blocked on the later move', async () => {
			const edgeState = await this.getEdgeState('Release', 'Main')
			return edgeState.isBlocked() && edgeState.conflict && edgeState.conflict.change > cl ? edgeState : null
		})
		if (next.getBlockageKind() !== 'Integration error') {
			throw new Error(`Release -> Main should be blocked on the later move by an integration error, not ${next.getBlockageKind()}`)
		}
	}
}
