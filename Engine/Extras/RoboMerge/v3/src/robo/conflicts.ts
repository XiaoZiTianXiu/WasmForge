// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from 'common/logger';
import { AlreadyIntegrated, Blockage, Branch, BranchArg, branchesMatch, ExclusiveLockInfo } from './branch-interfaces';
import { ChangeInfo, ForcedCl, resolveBranchArg } from './branch-interfaces';
import { computeBlockageOps, ConflictStatusFields, ShelfSubmitStatus } from './status-types';
import { PersistentConflict, PersistentConflictToString, Resolution } from './conflict-interfaces';
import { EdgeBot } from './edgebot';
import { BotEventHandler, BotEventTriggers } from './events';
import { Context } from './settings';
import { UGS } from './ugs';
import { SlackMessages } from './notifications';

function conflictMatches(conflict: PersistentConflict, sourceCl: number, branchArg?: BranchArg | null) {
	const targetBranchName = branchArg && resolveBranchArg(branchArg, true)
	return conflict.sourceCl === sourceCl && (
		targetBranchName ? conflict.targetBranchName === targetBranchName : !conflict.targetBranchName
	);
}

function conflictMatchesByChangeCl(conflict: PersistentConflict, changeCl: number, branchArg?: BranchArg | null) {
	const targetBranchName = branchArg && resolveBranchArg(branchArg, true)
	return conflict.cl === changeCl && (
		targetBranchName ? conflict.targetBranchName === targetBranchName.toUpperCase() : !conflict.targetBranchName
	);
}


const MAX_SNAPSHOT_ENTRIES = 500

// Strip robomerge bookkeeping that rotates each retry but doesn't reflect a real change in
// the failure cause. The fingerprint is used for circumstance-change detection; the original
// description is preserved verbatim on the Failure for display. Without this, e.g. a commit
// validator failure whose hint reads `p4 submit -c <N>` produces a different fingerprint on
// every retry because robomerge allocates a fresh dest CL each time, which fires a spurious
// "circumstances have changed" notification on every poll cycle.
const TRANSIENT_PATTERNS: [RegExp, string][] = [
	[/-c\s+\d+/g, '-c <CL>'],                  // p4 submit hint with rotating CL
	[/\bchange \d+\b/gi, 'change <CL>'],       // generic p4 "change N" references
	[/-zversion=v[0-9a-f]+/g, '-zversion=<VER>'], // bot binary hash rotates on redeploy
	[/^\s*(?:STDERR|STDOUT):\s*$/gm, ''],      // section labels emitted by exec wrappers
	[/\s+/g, ' '],                             // collapse whitespace runs (apply last)
]

export function normalizeForFingerprint(s: string): string {
	let out = s
	for (const [re, replacement] of TRANSIENT_PATTERNS) {
		out = out.replace(re, replacement)
	}
	return out.trim()
}

function buildDetailsSnapshot(blockage: Blockage): { snapshot: string[], truncated: boolean } {
	let entries: string[]
	if (blockage.failure.kind === 'Merge conflict' && blockage.failure.details) {
		entries = blockage.failure.details.split('\n').map(s => s.trim()).filter(Boolean).sort()
	}
	else if (blockage.failure.kind === 'Exclusive check-out') {
		const lockInfo = blockage.failure.additionalInfo as ExclusiveLockInfo | undefined
		entries = (lockInfo?.exclusiveFiles ?? [])
			.map(f => `${f.user.toLowerCase()}:${f.depotPath}`)
			.sort()
	}
	else {
		// Syntax error and all other kinds: snapshot the description text for change detection,
		// normalized so transient bot bookkeeping (rotating CL numbers, etc.) doesn't trigger
		// false positives.
		entries = blockage.failure.description ? [normalizeForFingerprint(blockage.failure.description)] : []
	}
	const truncated = entries.length > MAX_SNAPSHOT_ENTRIES
	return { snapshot: entries.slice(0, MAX_SNAPSHOT_ENTRIES), truncated }
}

function makePersistentConflict(blockage: Blockage): PersistentConflict {
	const sourceChange = blockage.change
	const result: PersistentConflict = {
		blockedBranchName: sourceChange.branch.upperName,
		cl: sourceChange.cl,
		sourceCl: sourceChange.source_cl,
		author: sourceChange.author,
		owner: blockage.owner,
		kind: blockage.failure.kind,
		disableStompReason: blockage.failure.additionalInfo?.disableStompReason,
		time: blockage.time,
		nagCount: 0,
		ugsIssue: -1
	}

	if (blockage.action) {
		result.targetBranchName = blockage.action.branch.upperName

		if (blockage.action.branch.stream) {
			result.targetStream = blockage.action.branch.stream
		}
	}

	// Only offer Approve & Submit when the approval gate opted in with an approverFilter.
	if (blockage.approval && blockage.approval.settings.approverFilter) {
		result.approverConfigured = true
	}

	const { snapshot, truncated } = buildDetailsSnapshot(blockage)
	if (snapshot.length > 0) {
		result.detailsSnapshot = snapshot
		if (truncated) {
			result.detailsSnapshotTruncated = true
		}
	}

	return result
}

function setResolvedTimeAsNow(conflict: PersistentConflict) {
	conflict.timeTakenToResolveSeconds = (Date.now() - conflict.time.getTime()) / 1000
}

class BuildHealthReporter implements BotEventHandler {
	constructor(private conflicts: Conflicts) {
	}

	onBlockage(blockage: Blockage, isNew: boolean) {
		if (isNew && blockage.change.branch.upperName === this.conflicts.nodeNameUpper) {
			UGS.reportBlockage(blockage, this.conflicts.externalUrl).then((issueNumber: number) => {
				const conflict = this.conflicts.find(blockage.action ? blockage.action.branch : null, blockage.change.source_cl)
				if (conflict) {
					if (conflict.resolution) {
						UGS.reportResolved(issueNumber)
					}
					else {
						conflict.ugsIssue = issueNumber
						this.conflicts.persist()
					}
				}
			}, () => {}) // swallow failure, already logged
		}
	}

	onBlockageAcknowledged(conflict: PersistentConflict) {
		if (conflict.ugsIssue !== -1 && conflict.blockedBranchName === this.conflicts.nodeNameUpper) {
			UGS.acknowledge(conflict.ugsIssue, conflict.acknowledger || '')
		}
	}

	onBranchUnblocked(conflict: PersistentConflict) {
		if (conflict.ugsIssue !== -1 && conflict.blockedBranchName === this.conflicts.nodeNameUpper) {
			UGS.reportResolved(conflict.ugsIssue)
		}
	}
}

/** Per node-bot record of conflicts waiting for resolution */
export class Conflicts {

	constructor(
		public nodeNameUpper: string,
		private eventTriggers: BotEventTriggers,
		private persistence: Context,
		public externalUrl: string,
		reportToBuildHealth: boolean, 
		private conflictLogger: ContextualLogger
	) {
		// need backward compat, or just switch over when no conflicts?
		const conflictsToLoad = persistence.get('conflicts') as PersistentConflict[]
		if (conflictsToLoad) {
			for (const conflict of conflictsToLoad) {
				if (conflict.blockedBranchName) { // Discard old conflicts in persistent data that don't have expected fields
					conflict.time = new Date(conflict.time)
					if (conflict.lastNagTime) {
						conflict.lastNagTime = new Date(conflict.lastNagTime)
					}
					if (conflict.acknowledgedAt) {
						conflict.acknowledgedAt = new Date(conflict.acknowledgedAt)
					}
					conflict.nagCount = conflict.nagCount || 0 // back compat for nag changes
					this.conflicts.push(conflict)
				}
			}
		}

		if (reportToBuildHealth) {
			this.eventTriggers.registerHandler(new BuildHealthReporter(this))
		}
	}

	getConflicts() {
		return this.conflicts
	}

	getUnresolvedConflicts() {
		return this.conflicts.filter(conflict => !conflict.resolution)
	}

	getConflictByChangeCl(changeCl: number, targetBranch: BranchArg) {
		for (const conflict of this.conflicts) {
			if (conflictMatchesByChangeCl(conflict, changeCl, targetBranch)) { 
				return conflict
			}
		}
		return null
	}

	// Record how a submit_shelf request for this conflict is going, for status and polling callers
	setShelfSubmitStatus(changeCl: number, targetBranch: BranchArg, status: ShelfSubmitStatus) {
		const conflict = this.getConflictByChangeCl(changeCl, targetBranch)
		if (conflict) {
			conflict.shelfSubmit = status
			this.persist()
		}
	}

	findUnresolvedConflictByBranch(targetBranch: BranchArg) {
		const targetBranchName = resolveBranchArg(targetBranch, true)
		return this.conflicts.find(conflict => conflict.targetBranchName === targetBranchName && !conflict.resolution)
	}

	// No target: the node's own blockage. A cl blocked on several edges has a conflict per edge.
	acknowledgeConflict(acknowledger : string, changeCl : number, targetBranch?: Branch) : boolean {
		let conflictsFound = false
		for (const conflict of this.conflicts) {
			if (conflictMatchesByChangeCl(conflict, changeCl, targetBranch)) {
				conflict.acknowledger = acknowledger
				conflict.acknowledgedAt = new Date

				this.eventTriggers.reportBlockageAcknowledged(conflict)

				this.persist()
				conflictsFound = true
			}
		}

		return conflictsFound
	}

	unacknowledgeConflict(changeCl : number, targetBranch?: Branch) : boolean {
		let conflictsFound = false
		for (const conflict of this.conflicts) {
			if (conflictMatchesByChangeCl(conflict, changeCl, targetBranch)) {
				conflict.acknowledger = undefined
				conflict.acknowledgedAt = undefined

				this.eventTriggers.reportBlockageAcknowledged(conflict)

				this.persist()
				conflictsFound = true
			}
		}

		return conflictsFound
	}

	updateBlockage(blockage: Blockage) {
		const replacement = makePersistentConflict(blockage)

		for (let index = 0; index != this.conflicts.length; ++index) {
			const conflict = this.conflicts[index]
			if (conflictMatches(conflict, replacement.sourceCl, replacement.targetBranchName)) {

				// Detect if failure circumstances changed before replacing
				const oldConflict = conflict
				const kindChanged = oldConflict.kind !== replacement.kind
				// Only compare when both snapshots are present — avoids false positives after
				// a service restart or BSON-shrink that cleared the persisted snapshot
				const snapshotChanged = oldConflict.detailsSnapshot && replacement.detailsSnapshot
					? JSON.stringify(oldConflict.detailsSnapshot) !== JSON.stringify(replacement.detailsSnapshot)
					: false

				// maintain certain fields case-by-case
				const acknowledger = conflict.acknowledger
				if (acknowledger) {
					replacement.acknowledger = acknowledger
					replacement.acknowledgedAt = conflict.acknowledgedAt
				}
				replacement.nagCount = conflict.nagCount
				replacement.lastNagTime = conflict.lastNagTime
				replacement.ugsIssue = conflict.ugsIssue
				// a retry re-blocks on the same CL; keep how the last shelf submit went for pollers
				replacement.shelfSubmit = conflict.shelfSubmit

				this.conflicts[index] = replacement
				this.persist()

				this.eventTriggers.reportBlockage(blockage, false)

				if (kindChanged || snapshotChanged) {
					this.eventTriggers.reportBlockageStatusChanged({ previousConflict: oldConflict, newBlockage: blockage })
				}
				return
			}
		}

		// fail hard here - calling code has to guarantee that blockage to update will be found
		throw new Error('failed to update blockage')
	}

	private reportUnblocked(conflict: PersistentConflict) {
		this.conflictLogger.debug(`Unblocking ${PersistentConflictToString(conflict)}`)
		this.eventTriggers.reportBranchUnblocked(conflict)

	}

	// Direct resolution path for no-target syntax-error conflicts. The normal self-clear in
	// checkForResolvedConflicts requires every edge to tick past the conflict CL, which can
	// be held up indefinitely by an unrelated stuck edge.
	resolveSyntaxErrorConflict(sourceCl: number, resolvingAuthor: string): boolean {
		const idx = this.conflicts.findIndex(c =>
			c.kind === 'Syntax error' && c.sourceCl === sourceCl && !c.resolution)
		if (idx < 0) {
			return false
		}
		const conflict = this.conflicts[idx]
		conflict.resolution = Resolution.RESOLVED
		conflict.resolvingAuthor = resolvingAuthor
		setResolvedTimeAsNow(conflict)

		this.conflicts.splice(idx, 1)
		this.persist()

		this.reportUnblocked(conflict)
		return true
	}

	onBlockage(blockage: Blockage) {
		//this.conflictLogger.debug(`Creating conflict for blockage from cl#${blockage.change.cl}:\nAction:\n${JSON.stringify(blockage.action)}`)

		const conflict = makePersistentConflict(blockage)
		//this.conflictLogger.debug(`Conflict:\n${JSON.stringify(conflict)}`)
		this.conflicts.push(conflict)
		this.persist()

		this.eventTriggers.reportBlockage(blockage, true)
		this.conflictLogger.debug(`Conflict added. Conflicts = ${JSON.stringify(this.conflicts)}`)
	}

	/**
	 * Check if any EdgeBots have moved past our NodeBot's conflict CLs
	 *
	 * This happens before a tick, so that all other bots will have had a chance
	 * to update, so that resolving changelists will have been seen
	 */
	checkForResolvedConflicts(nodeCL: number, edges: Map<string, EdgeBot>) {
		if (this.conflicts.length === 0) {
			return
		}

		// Check all the conflicts from our branch for resolved blockages
		const remainingConflicts: PersistentConflict[] = []
		const resolvedConflicts: PersistentConflict[] = []

		for (const conflict of this.conflicts) {

			if (!conflict.targetBranchName ) {
				if (nodeCL < conflict.cl) {
					remainingConflicts.push(conflict)
					continue
				}
				else if (conflict.kind == 'Syntax error' && [...edges.values()].some(edgeBot => edgeBot.lastCl < conflict.cl)) {
					remainingConflicts.push(conflict)
					continue
				}
			}
			else {
				// If our bot CL is below the conflict CL, we can assume we haven't resolved this conflict
				const edgeBot = edges.get(conflict.targetBranchName)
				if ((edgeBot && edgeBot.lastCl < conflict.cl) || (!edgeBot && conflict.heldForMove)) {
					remainingConflicts.push(conflict)
					continue
				}
			}

			// If the conflict didn't fill out the resolution, try to determine one now
			resolvedConflicts.push(conflict)
			if (!conflict.resolution) {
				if (conflict.targetBranchName) {
					// didn't work out what this was: put an innocuous message
					conflict.resolution = Resolution.DUNNO
				}
				else {
					// at time of writing, must have been a syntax error
					conflict.resolution = Resolution.RESOLVED
					conflict.resolvingAuthor = conflict.author
				}
			}

			if (!conflict.timeTakenToResolveSeconds) {
				// fall back to time of this event being fired - should be at most 30 seconds too long
				setResolvedTimeAsNow(conflict)
			}

			this.conflictLogger.info(`Conflict for branch ${conflict.targetBranchName} cl ${conflict.cl} seems to be resolved: ${conflict.resolution} by ${conflict.resolvingAuthor}`)
		}


		this.setConflicts(remainingConflicts)
		
		// fire events after updating the conflicts state
		for (const conflict of resolvedConflicts) {
			this.reportUnblocked(conflict)
		}
	}

	/** Peek at every changelist that comes by, to see if it's a change intended to resolve existing conflicts */
	onChangeParsed(change: ChangeInfo, targetedBranch?: Branch | null) {
		this.eventTriggers.reportChangeParsed(change)

		for (const conflict of this.conflicts) {
			// Ensure conflict's changelist is the same as this parsed change
			if (conflict.cl !== change.cl) {
				continue
			}

			// If this change is targeted at a specific branch, ensure this is a conflict for said branch
			if (targetedBranch && !branchesMatch(conflict.targetBranchName, targetedBranch)) {
				continue
			}

			// This parsed change is relevant to this conflict. Does the parsed change still target this conflicts branch?
			let parsedChangeTargetsConflictedBranch = false
			if (change.targets) {
				for (const action of change.targets) {
					if (action.branch.upperName === conflict.targetBranchName) {
						parsedChangeTargetsConflictedBranch = true
						break
					}
				}
			}

			// If the parsed change no longer targets this branch, cancel the conflict -- that target no longer will recieve this change, so no need to block
			if (!parsedChangeTargetsConflictedBranch) {
				this.conflictLogger.debug(`Cancelling conflict ${PersistentConflictToString(conflict)}`)
				conflict.resolution = Resolution.CANCELLED
				setResolvedTimeAsNow(conflict)
				this.setConflicts(this.conflicts.filter(el => el !== conflict))
				this.conflictLogger.info('Reporting unblocked (cancelled) ' + conflict.cl)
				this.reportUnblocked(conflict)
			}
		}
	}

	/** This is where we actually confirm that a conflict has been resolved */
	onAlreadyIntegrated(change: AlreadyIntegrated) {
		this.eventTriggers.reportAlreadyIntegrated(change)

		const conflict = this.find(change.action.branch, change.change.source_cl)
		if (conflict) {
			conflict.resolution = Resolution.RESOLVED
		}
	}

	// If a forced CL is the same as a conflict CL, the conflict is skipped.
	// Otherwise we'll notify that the branch has been forced to a CL, unless the
	// caller flagged this as a skip (in which case the conflict was already gone).
	onForcedLastCl(forced: ForcedCl) {
		this.eventTriggers.reportForcedLastCl(forced)
		if (!this.notifyConflictSkipped(forced) && !forced.isSkip) {
			this.eventTriggers.reportNonSkipLastClChange(forced)
		}
	}

	// called for changes relating to all *other* bots
	onGlobalChange(change: ChangeInfo) {
		const existing = this.find(change.branch, change.source_cl)
		if (existing) {
			existing.resolvingCl = change.cl
			existing.resolvingAuthor = change.author
			setResolvedTimeAsNow(existing)
		}
	}

	private notifyConflictSkipped(forced: ForcedCl) {
		const isForward = forced.forcedCl > forced.previousCl
		const isBackward = forced.forcedCl < forced.previousCl

		const remainingConflicts: PersistentConflict[] = []
		const skippedToReport: PersistentConflict[] = []
		const cancelledToReport: PersistentConflict[] = []

		for (const conflict of this.conflicts) {
			const onSameEdge = conflict.blockedBranchName === forced.sourceBranchUpperName &&
				conflict.targetBranchName === forced.targetBranchUpperName
			// A node forced to a cl skips only its own blockage there, an edge only its conflict
			const isNodeForce = forced.targetBranchUpperName === forced.sourceBranchUpperName
			const skipsThisConflict = conflict.cl === forced.forcedCl && (isNodeForce ? !conflict.targetBranchName : onSameEdge)
			let resolution: Resolution = Resolution.DUNNO

			if (skipsThisConflict) {
				resolution = Resolution.SKIPPED
				conflict.resolvingReason = forced.reason
				conflict.resolvingReasonCode = forced.skipReasonCode
				skippedToReport.push(conflict)
			}
			else if (onSameEdge) {
				if (isForward && conflict.cl < forced.forcedCl) {
					resolution = Resolution.CANCELLED
					conflict.resolvingReason = 'Bot position was advanced past this CL'
					cancelledToReport.push(conflict)
				}
				else if (isBackward && conflict.cl > forced.forcedCl) {
					resolution = Resolution.CANCELLED
					conflict.resolvingReason = 'Bot position was reset to an earlier CL'
					cancelledToReport.push(conflict)
				}
			}
			if (resolution != Resolution.DUNNO) {
				conflict.resolvingAuthor = forced.culprit
				conflict.resolution = resolution
				setResolvedTimeAsNow(conflict)
			}
			else {
				remainingConflicts.push(conflict)
			}
		}

		if (skippedToReport.length === 0 && cancelledToReport.length === 0) {
			return false
		}

		this.conflictLogger.debug(`notifyConflictSkipped -- ${forced.nodeOrEdgeName} @ CL# ${forced.forcedCl}`)
		this.setConflicts(remainingConflicts)

		for (const unblock of skippedToReport) {
			this.conflictLogger.info('Reporting unblocked (skipped) ' + unblock.cl)
			this.reportUnblocked(unblock)
		}
		for (const unblock of cancelledToReport) {
			this.conflictLogger.info('Reporting unblocked (cancelled) ' + unblock.cl)
			this.reportUnblocked(unblock)
		}

		// Only suppress reportNonSkipLastClChange when a conflict was explicitly skipped
		return skippedToReport.length > 0
	}

	persist() {
		this.persistence.set('conflicts', this.conflicts)
	}

	find(targetBranch: Branch | null, sourceCl: number): PersistentConflict | null {
		for (const conflict of this.conflicts) {
			if (conflictMatches(conflict, sourceCl, targetBranch)) {
				return conflict
			}
		}

		return null
	}

	// shelfSubmitConfigured: whether the edge to a target takes a submitted shelf, read from the
	// current config so a conflict raised before a config change still shows the right ops
	async applyStatus(conflictsForStatus: Partial<ConflictStatusFields>[], slackMessages?: SlackMessages,
		shelfSubmitConfigured?: (targetBranchName: string) => boolean) {
		for (const conflict of this.conflicts) {
			const conflictObj: Partial<ConflictStatusFields> = {}

			conflictObj.cl = conflict.cl
			conflictObj.sourceCl = conflict.sourceCl

			const target = conflict.targetBranchName || null
			if (target) {
				conflictObj.target = target
				if (conflict.targetStream) {
					conflictObj.targetStream = conflict.targetStream
				}
			}

			conflictObj.kind = conflict.kind
			conflictObj.disableStompReason = conflict.disableStompReason
			conflictObj.author = conflict.author
			conflictObj.owner = conflict.owner
			conflictObj.ops = computeBlockageOps({ kind: conflict.kind, hasAction: !!conflict.targetBranchName,
				approverConfigured: conflict.approverConfigured,
				shelfSubmitConfigured: !!target && !!shelfSubmitConfigured && shelfSubmitConfigured(target) })
			conflictObj.nagCount = conflict.nagCount
			if (conflict.shelfSubmit) {
				conflictObj.shelfSubmit = conflict.shelfSubmit
			}

			if (slackMessages) {
				const messages = await slackMessages.findAll(conflict.cl, conflict.targetBranchName || conflict.kind)
				for (const result of messages) {
					if (result.messageOpts.channel.startsWith('C') && result.permalink) {
						if (!conflictObj.slackLinks) {
							conflictObj.slackLinks = []
						}
						conflictObj.slackLinks.push(`${result.permalink}?thread_ts=${result.timestamp}`)
					}
				}
			}

			conflictsForStatus.push(conflictObj)
		}
	}

	private setConflicts(conflicts: PersistentConflict[]) {
		this.conflicts = conflicts
		this.persist()
	}

	private conflicts: PersistentConflict[] = []
}
