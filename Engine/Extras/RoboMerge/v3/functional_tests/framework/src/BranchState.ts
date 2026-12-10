// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

export type Blockage = {
	owner: string
	change?: number
}

export class EdgeState {
	constructor(private rawEdgeData: any) {
		//console.log(JSON.stringify(rawEdgeData, null, '  '))
	}

	get displayName() {
		return this.rawEdgeData.display_name
	}

	isBlocked() {
		return !!this.rawEdgeData.blockage
	}

	isPaused() {
		return !!this.rawEdgeData.is_paused
	}

	get conflict() {
		return this.rawEdgeData.blockage ? {
			owner: this.rawEdgeData.blockage.owner || '<no owner>',
			change: this.rawEdgeData.blockage.change
		} : null
	}

	// The blockage message is built as `${failureKind}:\n${failureDescription}` --
	// see NodeBot._makeBlockageInfo. Splits at the first ':' so callers can
	// assert which Failure produced the blockage.
	getBlockageKind(): string | null {
		const msg = this.rawEdgeData.blockage && this.rawEdgeData.blockage.message
		if (!msg) {
			return null
		}
		const colonIdx = String(msg).indexOf(':')
		return colonIdx < 0 ? String(msg) : String(msg).slice(0, colonIdx)
	}

	// Full blockage message (`${failureKind}:\n${failureDescription}`), for
	// asserting on the description and not just the kind.
	getBlockageMessage(): string | null {
		const msg = this.rawEdgeData.blockage && this.rawEdgeData.blockage.message
		return msg ? String(msg) : null
	}

	// Set only when the blockage deliberately has no retry timer (e.g. the merge was slow
	// enough that retrying it would hold up the bot); describes why.
	getRetryDisabledReason(): string | null {
		const blockage = this.rawEdgeData.blockage
		return (blockage && blockage.retryDisabledReason) || null
	}

	// True when the blockage carries an automatic retry time
	willRetry(): boolean {
		return !!(this.rawEdgeData.blockage && this.rawEdgeData.blockage.endsAt)
	}

	getLastCL() {
		return this.rawEdgeData.last_cl
	}

	getLastGoodCL() {
		return this.rawEdgeData.lastGoodCL
	}

	getGateClosedMessage() {
		return this.rawEdgeData.gateClosedMessage
	}

	dump() {
		console.log(this.rawEdgeData)
	}
}

export class BranchState {
	constructor(private rawBranchData: any) {
//		console.log(JSON.stringify(rawBranchData, null, '  '))
	}

	get name() {
		return this.rawBranchData.def.name as string
	}

	hasEdge(targetBranchName: string) {
		return !!this.rawBranchData.edges[targetBranchName.toUpperCase()]
	}

	getEdges(): EdgeState[] {
		return Object.entries(this.rawBranchData.edges).map(([_, edgeData]) => new EdgeState(edgeData))
	}

	getLastCL() {
		return this.rawBranchData.last_cl
	}

	getQueue() {
		return this.rawBranchData.queue || []
	}

	isBlocked() {
		return this.rawBranchData.is_blocked
	}

	isPaused() {
		return !!this.rawBranchData.is_paused
	}

	getRootPath(): string | undefined {
		return this.rawBranchData.def && this.rawBranchData.def.rootPath
	}

	isDeferred(): boolean {
		return !!this.rawBranchData.deferred_cl
	}

	isActive() {
		return this.rawBranchData.is_active
	}

	getStatusMessage() {
		return this.rawBranchData.status_msg
	}

	getTickCount() {
		return this.rawBranchData.tick_count
	}

	getNagCount(targetBranchName: string): number {
		const conflict = (this.rawBranchData.conflicts || []).find((c: any) =>
			c.target && c.target.toUpperCase() === targetBranchName.toUpperCase())
		if (!conflict) {
			throw new Error(`No conflict for ${this.name} -> ${targetBranchName}`)
		}
		return conflict.nagCount
	}

	// Which resolution operations the conflict to this target offers (acknowledge, shelf, stomp, ...)
	getConflictOps(targetBranchName: string): {[op: string]: boolean} {
		return this.getConflict(targetBranchName).ops || {}
	}

	// How the latest submit_shelf request for the conflict to this target went, if any
	getShelfSubmitStatus(targetBranchName: string): {state: string, message?: string, submittedCl?: number} | undefined {
		return this.getConflict(targetBranchName).shelfSubmit
	}

	private getConflict(targetBranchName: string): any {
		const conflict = (this.rawBranchData.conflicts || []).find((c: any) =>
			c.target && c.target.toUpperCase() === targetBranchName.toUpperCase())
		if (!conflict) {
			throw new Error(`No conflict for ${this.name} -> ${targetBranchName}`)
		}
		return conflict
	}

	getEdgeState(targetBranchName: string): EdgeState {
		const edgeJson = this.rawBranchData.edges[targetBranchName.toUpperCase()]

		if (!edgeJson) {
			throw new Error(`Edge ${this.name} -> ${targetBranchName} not found`)
		}

		return new EdgeState(edgeJson)
	}
}
