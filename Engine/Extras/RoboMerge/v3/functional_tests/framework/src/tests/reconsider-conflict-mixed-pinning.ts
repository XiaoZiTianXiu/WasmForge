// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Util, Stream } from '../framework'

const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Pootle', streamType: 'development', parent: 'Main'},
	{name: 'Dev-Perkin', streamType: 'development', parent: 'Main'},
	{name: 'Dev-Posie', streamType: 'development', parent: 'Main'}
]

// Verifies that chooseBestWorkspaceForUser + the auto-shelf-on-reconsider-conflict
// path land the shelved CL on the user's workspace that actually matches the
// conflict target stream, regardless of whether that workspace is commit-pinned
// or edge-pinned. testuser1 ends up with four workspaces (one per stream), a
// mix of commit and edge pinning. Two conflicting reconsiders fire in parallel:
// one whose target is commit-pinned, one whose target is edge-pinned. Each
// matching workspace must receive a shelf; the two decoy workspaces (one
// commit, one edge, neither targeted) must remain empty.
export class ReconsiderConflictMixedPinning extends FunctionalTest {
	// Dev-Posie is the edge-pinned conflict target.
	// Dev-Pootle is an edge-pinned decoy (no conflict targets it).
	// Dev-Perkin is the commit-pinned conflict target.
	// Main is a commit-pinned decoy.
	getEdgePinnedStreams() { return ['Dev-Posie', 'Dev-Pootle'] }

	firstAdditionCl = -1
	willConflictCl = -1

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		const mainClient = this.getClient('Main', 'testuser1')
		await P4Util.addFileAndSubmit(mainClient, 'test.txt', 'Initial content')

		const desc = 'Initial branch of files from Main'
		await Promise.all([
			this.p4.populate(this.getStreamPath('Dev-Perkin'), desc),
			this.p4.populate(this.getStreamPath('Dev-Pootle'), desc),
			this.p4.populate(this.getStreamPath('Dev-Posie'), desc)
		])

		// Two unrelated Main edits. Reconsidering only the SECOND on a branch
		// that's still at "Initial content" guarantees a conflict (the second
		// CL's base doesn't match the branch's current contents).
		this.firstAdditionCl = await P4Util.editFileAndSubmit(mainClient, 'test.txt', 'Initial content\n\nFirst addition')
		this.willConflictCl = await P4Util.editFileAndSubmit(mainClient, 'test.txt', 'Will conflict')
	}

	run() {
		return Promise.all([
			// Both reconsiders skip the firstAdditionCl, so willConflictCl can't
			// integrate cleanly into either target.
			this.reconsider('Main', this.willConflictCl, 'Dev-Perkin'), // commit-pinned target
			this.reconsider('Main', this.willConflictCl, 'Dev-Posie')   // edge-pinned target
		])
	}

	async verify() {
		await Promise.all([
			// Main still has both edits.
			this.checkHeadRevision('Main', 'test.txt', 3),
			// Neither conflicting reconsider could submit, so targets stay at populate rev.
			this.checkHeadRevision('Dev-Perkin', 'test.txt', 1),
			this.checkHeadRevision('Dev-Posie', 'test.txt', 1),
			// Untargeted branch is untouched.
			this.checkHeadRevision('Dev-Pootle', 'test.txt', 1)
		])

		// Each conflict target's workspace must hold the auto-shelf produced by
		// edgebot.handlePostIntegrationFailure (the userRequest branch). The
		// framework wires each client to the p4d that owns its workspace, so
		// changes() against an edge-pinned client queries the edge p4d, where
		// edge-local pending CLs actually live.
		const perkinPending = await this.getClient('Dev-Perkin').changes(1, true)
		if (perkinPending.length === 0) {
			throw new Error('Expected an auto-shelved CL on the commit-pinned Dev-Perkin workspace but found none')
		}

		const posiePending = await this.getClient('Dev-Posie').changes(1, true)
		if (posiePending.length === 0) {
			throw new Error('Expected an auto-shelved CL on the edge-pinned Dev-Posie workspace but found none')
		}

		// Decoys: a commit-pinned and an edge-pinned workspace that were never
		// the target of a conflicting reconsider. If the selection algorithm
		// picked one of these instead of the matching target's workspace, the
		// shelf would land here and these would be non-empty.
		const mainPending = await this.getClient('Main').changes(1, true)
		if (mainPending.length !== 0) {
			throw new Error(`Unexpected pending CL on the commit-pinned decoy Main workspace: ${mainPending[0].change}`)
		}

		const pootlePending = await this.getClient('Dev-Pootle').changes(1, true)
		if (pootlePending.length !== 0) {
			throw new Error(`Unexpected pending CL on the edge-pinned decoy Dev-Pootle workspace: ${pootlePending[0].change}`)
		}
	}

	getBranches() {
		return [
			this.makeForceAllBranchDef('Main', ['Dev-Perkin', 'Dev-Pootle', 'Dev-Posie']),
			this.makeForceAllBranchDef('Dev-Perkin', []),
			this.makeForceAllBranchDef('Dev-Pootle', []),
			this.makeForceAllBranchDef('Dev-Posie', [])
		]
	}
}
