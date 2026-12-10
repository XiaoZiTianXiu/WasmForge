// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { BranchSpec, ConflictedResolveNFile, DescribeResult, EdgeServer, ExclusiveFileDetails, ResolveResult } from '../common/perforce';
// TODO: Remove Circular Dependency on bot-interfaces
import { NodeBotInterface } from './bot-interfaces';
import { FailureKind } from './status-types';
import { BotConfig, BranchBase, ApprovalOptions, EdgeOptions, NodeOptions, IntegrationWindowPane } from './branchdefs';
import { BlockageNodeOpUrls } from './roboserver';
import { PersistentConflict } from './conflict-interfaces';

export type BranchArg = Branch | string
export function resolveBranchArg(branchArg: BranchArg, toUpperCase?: boolean): string {
	return toUpperCase ? 
		(branchArg as Branch).upperName || (branchArg as string).toUpperCase() :
		(branchArg as Branch).name || branchArg as string
}
export function getDisplayNameFromBranchArg(branchArg: BranchArg): string {
	return (branchArg as Branch).displayName || branchArg as string
}
export function branchesMatch(branchArg1: BranchArg | null | undefined, branchArg2: BranchArg | null | undefined) {
	return !branchArg1 || !branchArg2 || (typeof(branchArg1) === 'object' && typeof(branchArg2) === 'object') ?
		branchArg1 === branchArg2 : resolveBranchArg(branchArg1, true) === resolveBranchArg(branchArg2, true)
}

/** Can everyone who sees a bot with visibility `viewer` also see one with `target`? Decides
 *  whether text shown to one bot's audience may name the other bot or its nodes. */
export function visibleToAllViewersOf(viewer: BotConfig, target: BotConfig) {
	if (target.visibility === 'all') {
		return true
	}
	if (!Array.isArray(viewer.visibility) || !Array.isArray(target.visibility)) {
		return false
	}
	const targetTags = new Set(target.visibility)
	return viewer.visibility.length > 0 && viewer.visibility.every(tag => targetTags.has(tag))
}

/** Every name a node may have gone by, upper case: name, aliases, previousNames. Used to
 *  find its state or references under an old bot or an old name. */
export function formerNames(branch: Branch) {
	const names = [branch.upperName, ...(branch.aliases || []), ...(branch.config.previousNames || [])]
	return [...new Set(names.map(name => name.toUpperCase()))]
}

/** Which bot an edge's persisted state is claimed from, if any: the edge's own previousBot,
 *  else its source node's (a node's previousBot covers every edge touching it), else its
 *  target node's. Upper case. */
export function previousBotForEdge(source: Branch, target: Branch) {
	const edgeProps = source.edgeProperties.get(target.upperName)
	return (edgeProps?.previousBot || source.config.previousBot || target.config.previousBot || '').toUpperCase()
}

// Interface for returning from non-trivial node operations
export interface OperationResult {
	success: boolean
	message: string // Goal: to provide meaningful error messaging to the end user

	// Set when the operation succeeded but the verify behind it hit a time
	// budget and skipped some work. The string is what the user should see;
	// its presence is the "partial" signal.
	partialMessage?: string

	// On failure, how the caller should classify it. 'forbidden' -> HTTP 403
	// (authorization denied); absent -> a bad request. Only set where the
	// distinction matters (see approveAndSubmit / ipc 'approve').
	code?: 'forbidden'
}

export interface ShelfSubmitResult extends OperationResult {
	submittedCl?: number
}

// submit_shelf: the resolver's shelf to submit as this merge, and who to credit for the resolve
// description: the shelf's own text, used for the merge in place of the source change's
export type ResolverShelf = { cl: number, resolvedBy: string, description?: string }

export interface StompedRevision {
	changelist: string
	author: string
	description: string
}

export interface StompVerificationFile {
	filetype: string // output from p4resolve for display purposes
	resolved: boolean // Determine if the file was successfully resolved and does not need to be stomped

	resolveResult?: ConflictedResolveNFile // output data from "p4 -ztag resolve -N"

	// Stomped Revisions can have a few returns
	// 1. stomped revisions were able to be calculated, and stompedRevisions is a populated array (can be empty)
	// 2. stomped revision calculations were skipped due to some criteria (such as task streams)
	// 3. we were not able to determine stomped revisions for some reason
	stompedRevisions?: StompedRevision[] | null // revisions being stomped from common ancestor between branches
	stompedRevisionsSkipped: boolean
	stompedRevisionsCalculationIssues: boolean
	stompedRevisionsTimedOut?: boolean // verify hit its wall-clock budget before this file's filelog calls returned

	targetFileName : string
}

export enum StompRequestResult {
	'Invalid',
	'Valid',
	'LimitedInfo'
}

export interface StompVerification extends OperationResult {
	requestResult?: keyof typeof StompRequestResult
	nonBinaryFilesResolved?: boolean // Warning to the user that non-binary files are included in changelist, but passed the first resolve
	svFiles?: StompVerificationFile[] // Array of remaining files

	// Swarm URL, assumes source and target are on same server as we don't support cross-server stomp
	swarmURL?: string

	// Convenience booleans to alert user to problems in verification result
	remainingAllBinary?: boolean // Check to see if unresolved non-binary files are remaining -- we shouldn't stomp those!
}

export function GetStompVerificationResult(verifyResult: StompVerification): OperationResult {
	if (!verifyResult.success) {
		return { success: false, message: `stompChanges Request Failed Due to Bad Verification: ${verifyResult.message}` }
	}

	if (verifyResult.requestResult === 'Invalid') {
		return { success: false, message: `stompChanges Request Cannot Be Completed: ${verifyResult.message}` }
	}

	// One last check to ensure this is an all binary stomp
	if (!verifyResult.remainingAllBinary) {
		return { success: false, message: `stompChanges Failed -- Verification had remaining text files (${verifyResult.message})` }
	}

	const result: OperationResult = { success: true, message: 'Queued stomp request' }
	if (verifyResult.partialMessage) {
		result.partialMessage = verifyResult.partialMessage
	}
	return result
}

export interface ExclusiveLockUser {
    user: string
    userEmail: Promise<string | null>
}

export interface ExclusiveLockInfo {
	exclusiveLockUsers: ExclusiveLockUser[]
	exclusiveFiles: ExclusiveFileDetails[]
}

export interface UnlockVerification extends OperationResult {
	validRequest?: boolean
	lockedFiles?: ExclusiveFileDetails[] // Array of locked files
}

export interface BranchGraphInterface {
	botname: string
	config: BotConfig

	branches: Branch[]

	getBranchesMonitoringSameStreamAs(branch: Branch): Branch[] | null

	// todo: make a better utility for this
	_computeReachableFrom(visited: Set<Branch>, flowKey: string, branch: Branch): Set<string>

	getBranch(name: string): Branch | undefined
	getBranchNames(): string[]
}

export type BlockAssetType = 'all' | 'reconsider'
export type EditableBranch = BranchBase & {
	bot?: NodeBotInterface
	parent: BranchGraphInterface

	branchspec: Map<string, BranchSpec>
	upperName: string
	depot: string
	stream?: string
	config: NodeOptions
	reachable?: string[]
	forcedDownstream?: string[]
	enabled: boolean
	visibility: string[] | string
	blockAssetTargets: Map<string, BlockAssetType>
	graphFilteredTargets: Set<string>
	allowDeadend: boolean

	edgeProperties: Map<string, EdgeOptions>

	displayName: string // computed from config.displayName or name
	isMonitored: boolean // property
}

export type Branch = Readonly<EditableBranch>

export interface Target {
	branchName: string
	mergeMode: string
	otherBot?: string
}

export type MergeMode = 'safe' | 'normal' | 'null' | 'clobber' | 'skip' | 'manual'
export interface MergeAction {
	branch: Branch
	mergeMode: MergeMode
	furtherMerges: Target[]
	flags: Set<string>
	description?: string  // gets filled in for immediate targets in _mergeCl
}

export interface TargetInfo {
	errors?: string[]
	allDownstream?: Branch[]

	targets?: MergeAction[]

	owner?: string
	author: string

	targetWorkspaceForShelf?: string // Filled in during the reconsider in case of a createShelf nodeop request
	targetWorkspaceStream?: string // Stream of targetWorkspaceForShelf when RoboMerge chose it; compared against the target stream to warn on a mismatch
	sendNoShelfNotification: boolean // Used for internal use shelves, such as stomp changes

	forceStompChanges: boolean
	forceApproved?: boolean
	resolverShelf?: ResolverShelf
	additionalDescriptionText?: string
}

type UserRequest =
	'node-reconsider' | 'edge-reconsider'

export interface ChangeInfo extends TargetInfo {
	branch: Branch
	cl: number
	source_cl: number
	userRequest?: UserRequest
	authorTag?: string
	source: string
	description: string

	defer?: boolean
	propagatingNullMerge: boolean
	forceCreateAShelf: boolean
	skipAfterShelf?: boolean // 'Shelve & Skip': skip the conflicting CL once its shelf has been created successfully
	edgeServerToHostShelf?: EdgeServer
	targetWorkspace?: string
	overriddenCommand: string
	macros: string[]

	isBackout?: boolean
	backoutSourceCl?: number
}

export interface PendingChange {
	change: ChangeInfo
	action: MergeAction
	newCl: number

	backoutRestoreApplied?: boolean
	backoutRestoreFileCount?: number
}

export interface Failure {
	kind: FailureKind		// short description of integration error or conflict
	description: string		// detailed description (can be very long - don't want to store this)
	details?: string
	additionalInfo?: any
}

export interface Blockage {
	action: MergeAction | null // If we have a syntax error, this can be null
	change: ChangeInfo
	failure: Failure
	owner: string
	ownerEmail: Promise<string | null>
	triager?: string
	triagerEmail?: Promise<string | null>
	approval?: {
		settings: ApprovalOptions
		shelfCl: number
	}
	time: Date
}
export type NodeOpUrlGenerator = (blockage: Blockage | null) => BlockageNodeOpUrls | null


export interface ConflictingFile {
	name: string
	kind: ConflictKind
}
export type ConflictKind = 'merge' | 'branch' | 'delete' | 'unknown'

export interface AlreadyIntegrated {
	change: ChangeInfo
	action: MergeAction
	reason?: 'already_integrated' | 'no_files'
}

export class ResolveResultAdditionalInfo {

	protected remainingConflicts: ConflictedResolveNFile[] = []
	readonly conflictsText: string = ""
	readonly hasUnknownConflicts: boolean = false
	readonly parsingError: string = ""
	readonly successfullyParsedConflicts: boolean = false

	constructor(resolveResult?: ResolveResult) {
		if (resolveResult) {
			this.conflictsText = resolveResult.getConflictsText()
			this.hasUnknownConflicts = resolveResult.getHasUnknownConflicts()
			this.parsingError = resolveResult.getParsingError()
			this.remainingConflicts = resolveResult.getConflicts()
			this.successfullyParsedConflicts = resolveResult.successfullyParsedConflicts()
		}
	}

	hasConflict() {
		return this.remainingConflicts.length > 0 || this.hasUnknownConflicts
	}

	getConflicts() {
		return this.remainingConflicts
	}
}

export interface MergeConflictAdditionalInformation {
	resolveResult: ResolveResultAdditionalInfo,
	describeResult?: DescribeResult,
	disableStompReason?: string,
	client?: string,

	// Limited information mode for large changelists
	limitedInfoMode?: boolean
}

// resolveResult carries two unbounded fields, each of which can push a persisted
// node past Mongo's 16MB document limit on a huge integrate:
//   - remainingConflicts: one entry per file 'resolve -N' reports.
//   - conflictsText: the joined resolve output. When '-am' aborts on move/add or
//     delete pairs, resolveHelper returns the RAW p4 output as conflictsText and
//     never runs '-N' -- so remainingConflicts is empty but conflictsText alone is
//     the whole 10MB+ dump. Must cap on EITHER field independently.
// Once a conflict is this large the stomp UI is degraded to limited mode anyway,
// so the detailed data is dead weight -- drop it. Returns true if anything trimmed.
export const MAX_PERSISTED_CONFLICT_FILES = 5000
export const MAX_PERSISTED_CONFLICTS_TEXT = 256 * 1024   // 256KB

export function trimOversizedResolveResult(additionalInfo: MergeConflictAdditionalInformation): boolean {
	const rr: any = additionalInfo && additionalInfo.resolveResult
	if (!rr) {
		return false
	}
	const conflicts = rr.remainingConflicts
	const tooManyFiles = Array.isArray(conflicts) && conflicts.length > MAX_PERSISTED_CONFLICT_FILES
	const textTooBig = typeof rr.conflictsText === 'string' && rr.conflictsText.length > MAX_PERSISTED_CONFLICTS_TEXT
	if (!tooManyFiles && !textTooBig) {
		return false
	}
	if (tooManyFiles) {
		rr.remainingConflicts = conflicts.slice(0, MAX_PERSISTED_CONFLICT_FILES)
	}
	rr.conflictsText = ''
	additionalInfo.limitedInfoMode = true
	return true
}

export function isA_MergeConflictAdditionalInformation(obj: any): obj is MergeConflictAdditionalInformation {
  return (
    obj !== null &&
    typeof obj === "object" &&
    typeof obj.resolveResult === "object" &&
    (obj.describeResult === undefined || typeof obj.describeResult === "object") &&
    (obj.disableStompReason === undefined || typeof obj.disableStompReason === "string") &&
    (obj.client === undefined || typeof obj.client === "string") &&
    (obj.limitedInfoMode === undefined || typeof obj.limitedInfoMode === "boolean")
  )
}

export interface ForcedCl {
	nodeOrEdgeName: string
	sourceBranchUpperName: string
	targetBranchUpperName: string
	forcedCl: number
	previousCl: number
	culprit: string
	reason: string
	isSkip?: boolean
	skipReasonCode?: string   // 'willredo' | 'notrelevant'; absent for programmatic skips
}

export type GateInfo = {
	cl: number
	link?: string
	timestamp?: number

	// optional overrides for integration window (takes precedence over any in config)
	integrationWindow?: IntegrationWindowPane[]
	invertIntegrationWindow?: boolean

	// reason supplied when a temporary gate is set (display only; temp gate only)
	reason?: string
}

export function gatesSame(lhs: GateInfo | null, rhs: GateInfo | null) {
	if (!lhs && !rhs) {
		return true
	}

	if (!lhs || !rhs) {
		return false
	}

	if (lhs.cl !== rhs.cl) {
		return false
	}

	// neither has windows? no need to check further
	if (!lhs.integrationWindow && !rhs.integrationWindow) {
		return true
	}

	if (!lhs.integrationWindow || !rhs.integrationWindow) {
		return false
	}

	if (lhs.integrationWindow.length !== rhs.integrationWindow.length) {
		return false
	}

	if (!lhs.invertIntegrationWindow !== !rhs.invertIntegrationWindow) {
		return false
	}

	for (let n = 0; n < lhs.integrationWindow.length; ++n) {
		const lhsWindow = lhs.integrationWindow[n]
		const rhsWindow = rhs.integrationWindow[n]
		const lhsDays = lhsWindow.daysOfTheWeek || []
		const rhsDays = rhsWindow.daysOfTheWeek || []
		if (lhsWindow.startHourUTC !== rhsWindow.startHourUTC ||
				lhsWindow.durationHours !== rhsWindow.durationHours ||
				lhsDays.length !== rhsDays.length ||
				!lhsDays.every((lhsDay, index) => lhsDay === rhsDays[index])) {
			return false
		}
	}

	return true
}

export type GateEventContext = {
	from: Branch
	to: Branch
	edgeLastCl: number
}

export type BeginIntegratingToGateEvent = {
	context: GateEventContext
	info: GateInfo

	// would like to provide this for logging, but I'm not storing it in a convenient place yet
	changesRemaining: number
}

export type EndIntegratingToGateEvent = {
	context: GateEventContext
	targetCl: number
}

export type NagBlockageEvent = {
	sourceBranch: Branch
	conflict: PersistentConflict
	triager: string
	triagerEmail: Promise<string>
	ownerEmail: Promise<string>
	acknowledgerEmail?: Promise<string>
	retryDisabledReason?: string
}

export type PauseEvent = {
	nodeOrEdgeName: string
	sourceBranchUpperName: string
	targetBranchUpperName?: string
	message?: string
	owner: string
}

export type TemporaryGateEvent = {
	action: 'created' | 'moved' | 'removed'
	cl?: number
	previousCl?: number
	owner: string
	reason: string
	nodeOrEdgeName: string
	sourceBranchUpperName: string
	targetBranchUpperName?: string
}