// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { FunctionalTest, P4Util, Stream, retryWithBackoff } from '../framework'

const streams: Stream[] = [
	{name: 'Main', streamType: 'mainline'},
	{name: 'Dev-Pootle', streamType: 'development', parent: 'Main'},
	{name: 'Dev-Perkin', streamType: 'development', parent: 'Main'}
]

const NAG_TEXT = 'blocked for more than'

// A manually paused edge must stop nagging - RoboMerge isn't retrying the merge, so there's
// nothing for anyone to react to. Dev-Pootle gets paused; Dev-Perkin is the control that keeps
// nagging, which also tells us nags were still being evaluated while Dev-Pootle was quiet.
export class NagWhenPaused extends FunctionalTest {
	async setup() {
		await this.p4.depot('stream', this.depotSpec())
		await this.createStreamsAndWorkspaces(streams)

		await P4Util.addFileAndSubmit(this.getClient('Main'), 'test.txt', 'Initial content')

		const desc = 'Initial branch of files from Main'
		await Promise.all([
			this.p4.populate(this.getStreamPath('Dev-Pootle'), desc),
			this.p4.populate(this.getStreamPath('Dev-Perkin'), desc)
		])
	}

	async run() {
		await Promise.all(['Dev-Pootle', 'Dev-Perkin']
			.map(branchName => this.getClient(branchName))
			.map(client => client.sync()
				.then(() => P4Util.editFileAndSubmit(client, 'test.txt', 'Dev content')))
		)

		await P4Util.editFileAndSubmit(this.getClient('Main'), 'test.txt', 'Main content')
	}

	async verify() {
		await Promise.all([
			this.ensureBlocked('Main', 'Dev-Pootle'),
			this.ensureBlocked('Main', 'Dev-Perkin')
		])

		// hold on to the CLs: a blockage retry can clear and re-make the conflict record
		const pootleCl = await this.getConflictCl('Dev-Pootle')
		const perkinCl = await this.getConflictCl('Dev-Perkin')

		// both edges nag while they're blocked and unpaused, and the nags reach Slack
		await Promise.all([
			this.waitForSlackNags(pootleCl, 'Dev-Pootle', 1),
			this.waitForSlackNags(perkinCl, 'Dev-Perkin', 1)
		])

		// From here on, count nag decisions, not Slack messages. A nag decided just before the
		// pause can reach Slack after it, so counting messages races. The pause and every nag
		// decision run in the same process, and a nag pass doesn't yield between checking for a
		// pause and counting the nag, so once pauseEdge returns the paused edge's count is final.
		this.info('Pausing Main -> Dev-Pootle')
		await this.pauseEdge('Main', 'Dev-Pootle', 'Checking that a paused edge stops nagging')
		const nagsAtPause = await this.nagCount('Dev-Pootle')

		// let the control edge nag twice, so nag passes have run while the edge was paused
		await this.waitForNagCount('Dev-Perkin', await this.nagCount('Dev-Perkin') + 2)

		const nagsWhilePaused = await this.nagCount('Dev-Pootle')
		if (nagsWhilePaused !== nagsAtPause) {
			throw new Error(`paused edge nagged ${nagsWhilePaused - nagsAtPause} more time(s) while paused`)
		}

		this.info('Unpausing Main -> Dev-Pootle')
		await this.unpauseEdge('Main', 'Dev-Pootle')

		await this.waitForNagCount('Dev-Pootle', nagsAtPause + 1)
	}

	private async nagCount(target: string) {
		return (await this.getBranchState('Main')).getNagCount(this.fullBranchName(target))
	}

	private waitForNagCount(target: string, count: number) {
		return retryWithBackoff(`Main -> ${target} to decide to nag ${count} time(s)`, async () =>
			(await this.nagCount(target)) >= count || null)
	}

	private async getConflictCl(target: string) {
		const edgeState = await this.getEdgeState('Main', target)
		const conflictCl = edgeState.conflict && edgeState.conflict.change
		if (!conflictCl) {
			throw new Error(`no conflict cl in Main -> ${target} edge state`)
		}
		return conflictCl
	}

	private async countSlackNags(cl: number, target: string) {
		const messages = await this.getSlackThreadMessages(cl, target)
		return messages.filter(message => message.indexOf(NAG_TEXT) >= 0).length
	}

	private waitForSlackNags(cl: number, target: string, count: number) {
		return retryWithBackoff(`Main -> ${target} to nag ${count} time(s) in Slack`, async () =>
			(await this.countSlackNags(cl, target)) >= count || null)
	}

	getBotSettings() {
		// nag schedule is in minutes, so this is every 3 seconds
		return { nagWhenBlocked: true, nagSchedule: [0.05] }
	}

	getBranches() {
		return [
			this.makeForceAllBranchDef('Main', ['Dev-Pootle', 'Dev-Perkin']),
			this.makeForceAllBranchDef('Dev-Pootle', []),
			this.makeForceAllBranchDef('Dev-Perkin', [])
		]
	}
}
