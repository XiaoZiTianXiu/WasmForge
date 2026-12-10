// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { EdgeProperties, FunctionalTest, P4Util, RobomergeBranchSpec, Stream } from '../framework'
import * as system from '../system'

const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Temp', streamType: 'development', parent: 'Main'}
]

// Exercises the runtime "temporary gate" feature: a gate that is not configured in the
// branchmap but created, moved, and removed at runtime through the homepage ops. The edge
// is force-paused at startup so the gate can be created before any change flows.
export class TestTemporaryGate extends FunctionalTest {
	firstEditCl = -1
	secondEditCl = -1

	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		const mainClient = this.getClient('Main', 'testuser1')
		await P4Util.addFileAndSubmit(mainClient, 'test.txt', 'Initial content')

		await this.p4.populate(this.getStreamPath('Dev-Temp'), 'Initial branch of files from Main')

		this.firstEditCl = await P4Util.editFileAndSubmit(mainClient, 'test.txt', 'Initial content\n\nFirst addition')
		this.secondEditCl = await P4Util.editFileAndSubmit(mainClient, 'test.txt',
			'Initial content\n\nFirst addition\n\nSecond addition')
	}

	// Opening or moving a gate forward triggers a catch-up that the bot's idle signal can't
	// predict (it reports idle while still paused at the old gate), so poll for the revision.
	private async waitForHeadRevision(stream: string, filename: string, expectedRev: number) {
		for (let attempt = 0; ; attempt++) {
			await this.waitForRobomergeIdle()
			try {
				await this.checkHeadRevision(stream, filename, expectedRev)
				return
			}
			catch (err) {
				if (attempt >= 9) {
					throw err
				}
				await system.sleep(3)
			}
		}
	}

	async run() {
		// Edge starts force-paused. Create a temporary gate at the first edit, then unpause.
		await this.edgeOp('Main', 'Dev-Temp', 'set_temp_gate', `?cl=${this.firstEditCl}&reason=test`)
		await this.edgeOp('Main', 'Dev-Temp', 'unpause')

		// Caught up to the gate (rev 2); the second edit (rev 3) is held back.
		await this.waitForHeadRevision('Dev-Temp', 'test.txt', 2)
		// Give the edge time to integrate rev 3 if the gate were not holding it, then confirm it didn't.
		await system.sleep(8)
		await this.checkHeadRevision('Dev-Temp', 'test.txt', 2)

		// Move the gate forward to the second edit; rev 3 now flows.
		await this.edgeOp('Main', 'Dev-Temp', 'set_temp_gate', `?cl=${this.secondEditCl}&reason=test`)
		await this.waitForHeadRevision('Dev-Temp', 'test.txt', 3)

		// Submit a further change; the gate (still at rev 3) holds it back.
		await P4Util.editFileAndSubmit(this.getClient('Main', 'testuser1'), 'test.txt',
			'Initial content\n\nFirst addition\n\nSecond addition\n\nThird addition')
		await system.sleep(8)
		await this.checkHeadRevision('Dev-Temp', 'test.txt', 3)

		// Remove the gate; the change flows.
		await this.edgeOp('Main', 'Dev-Temp', 'remove_temp_gate', '?reason=test')
		await this.waitForHeadRevision('Dev-Temp', 'test.txt', 4)
	}

	verify() {
		return Promise.all([
			this.checkHeadRevision('Main', 'test.txt', 4),
			this.checkHeadRevision('Dev-Temp', 'test.txt', 4)
		])
	}

	getBranches(): RobomergeBranchSpec[] {
		const mainSpec = this.makeForceAllBranchDef('Main', ['Dev-Temp'])
		mainSpec.initialCL = 1
		return [
			mainSpec,
			this.makeForceAllBranchDef('Dev-Temp', [])
		]
	}

	getEdges(): EdgeProperties[] {
		return [{
			from: this.fullBranchName('Main'),
			to: this.fullBranchName('Dev-Temp'),
			forcePause: true,
			initialCL: 1
		}]
	}
}
