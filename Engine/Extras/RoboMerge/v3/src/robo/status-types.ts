// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

type ReconsiderArgs = {
	additionalFlags: string[]
	workspace: string
	targetBranchName: string
	description: string
	commandOverride: string
	shelfCl: number
	resolvedBy: string
}

type QueuedChange = Partial<ReconsiderArgs> & {
	cl: number
	who: string
	timestamp: number 
}



export type FailureKind =
	'Integration error' |
	'Transfer error' |
	'Exclusive check-out' |
	'Merge conflict' |
	'Commit failure' |
	'Syntax error' |
	'Disallowed files' |
	'Approval required' |
	'Blocked' |
	'Unit Test error' |
	'Stomp backout restore needed'

// Which resolution operations are valid for a blockage
export interface BlockageOps {
	acknowledge: boolean
	shelf: boolean
	stomp: boolean
	skip: boolean
	unlock: boolean
	approve: boolean
	submitShelf: boolean
}

// Kinds for which re-running the merge to produce a shelf is meaningful (a
// mergeable target-side failure). Excludes 'Exclusive check-out' (a file lock,
// not a merge) and the no-target kinds (syntax errors etc., which have no action).
const SHELF_KINDS: ReadonlySet<FailureKind> = new Set<FailureKind>([
	'Merge conflict',
	'Stomp backout restore needed',
	'Commit failure',
	'Transfer error',
])

// Kinds a resolver's shelf can clear through submit_shelf: the same-server kinds RoboMerge would
// shelve for someone to finish, plus 'Exclusive check-out', a merge whose retry found its
// exclusive files open (often in the resolver's own workspace while it merged), whose shelf still
// holds the whole resolve, and 'Integration error', where the resolver's integrate gets through
// what RoboMerge's didn't, or the resolver makes by hand what p4 won't integrate (such as a move
// out of the target's view). Not 'Transfer error': submit_shelf doesn't support cross-server edges.
export const SHELF_SUBMIT_KINDS: ReadonlySet<FailureKind> = new Set<FailureKind>([
	'Merge conflict',
	'Stomp backout restore needed',
	'Commit failure',
	'Exclusive check-out',
	'Integration error',
])

export function computeBlockageOps(args: {
	kind: FailureKind,
	hasAction: boolean,       // is there an integration target (a MergeAction)?
	disallowSkip?: boolean,
	approverConfigured?: boolean,
	shelfSubmitConfigured?: boolean,
}): BlockageOps {
	const { kind, hasAction } = args
	return {
		acknowledge: true,
		shelf: hasAction && SHELF_KINDS.has(kind),
		stomp: hasAction && kind === 'Merge conflict',
		skip: hasAction && !args.disallowSkip,
		unlock: hasAction && kind === 'Exclusive check-out',
		approve: hasAction && kind === 'Approval required' && !!args.approverConfigured,
		submitShelf: hasAction && SHELF_SUBMIT_KINDS.has(kind) && !!args.shelfSubmitConfigured,
	}
}

export enum AvailableTypeEnum {
	'available'
}

export interface AvailableInfo {
	type: keyof typeof AvailableTypeEnum
	startedAt: Date
}

export enum BlockagePauseTypeEnum {
	'branch-stop'
}

export enum ManualPauseTypeEnum {
	'manual-lock'
}

export interface ManualPauseInfo {
	type: keyof typeof ManualPauseTypeEnum
	owner: string
	message: string
	startedAt: Date
}

export interface BlockagePauseInfoMinimal {
	type: keyof typeof BlockagePauseTypeEnum
	owner: string
	message: string

	change?: number
}

export interface BlockagePauseInfo extends BlockagePauseInfoMinimal {
	startedAt: Date
	endsAt?: Date

	// used for blockages
	author?: string
	targetBranchName?: string
	targetStream?: string  // Used by create shelf feature to filter user workspaces
	sourceCl?: number
	source?: string
	additionalInfo?: any
	ops?: BlockageOps   // server-computed op availability 

	// Set when the Acknowledge button is clicked
	acknowledger?: string
	acknowledgedAt?: Date

	retryDisabledReason?: string
}

export type PauseStatusFields = {
	available: AvailableInfo
	blockage: BlockagePauseInfo
	manual_pause: ManualPauseInfo // careful	, startedAt gets written out as string
}

export type AnyStateInfo = ManualPauseInfo | BlockagePauseInfo | AvailableInfo

export type BotStatusFields = Partial<PauseStatusFields> & {
	display_name: string
	last_cl: number
	swarmURL?: string

	headCL?: number

	is_active: boolean
	is_available: boolean
	is_blocked: boolean
	is_paused: boolean

	status_msg?: string
	status_since?: string

	lastBlockage?: number

	retry_cl?: number
	deferred_cl?: number
	deferred_visible?: boolean
}

export type EdgeStatusFields = BotStatusFields & {
	name: string
	target: string
	targetStream?: string
	rootPath: string

	resolver: string
	disallowSkip: boolean
	incognitoMode: boolean
	excludeAuthors: string[]
	excludeDescriptions: string[]

	lastGoodCL?: number
	lastGoodCLPath?: string | number
	lastGoodCLJobLink?: string
	lastGoodCLDate?: Date
	waitingForCISLink?: string
	temporaryGateCL?: number
	temporaryGateDate?: Date          // when the temp gate was set (for the chip tooltip)
	temporaryGateReason?: string      // reason supplied when the temp gate was set

	serverID: string

	num_changes_remaining: number
	num_changes_remaining_bound?: 'lower' | 'upper'
}

export type NodeStatusFields = BotStatusFields & {
	queue: QueuedChange[]

	conflicts: ConflictStatusFields[]
	edges: { [key: string]: EdgeStatusFields }

	serverID: string

	tick_count: number
}

// only includes stuff directly used by web code
export type BranchDefForStatus = {
	// BranchBase
	name: string
	rootPath: string

	// Branch
	upperName: string
	visibility: string | string[]

	isMonitored: boolean


	aliases: any
	blockAssetTargets: string[]
	bot: string
	config: any //NodeOptions
	defaultFlow: string[]
	graphFilteredTargets: string[]
	flowsTo: string[]
	forceFlowTo: string[]
}

export type BranchStatus = Partial<NodeStatusFields> & {
	def: BranchDefForStatus
	bot: string

	branch_spec_cl: number
}

export type ConflictStatusFields = {
	cl: number
	sourceCl: number
	target?: string
	targetStream?: string 
	kind: FailureKind
	disableStompReason?: string
	author: string
	owner: string
	slackLinks: string[]
	ops?: BlockageOps
	nagCount: number
	shelfSubmit?: ShelfSubmitStatus
}

// submit_shelf: the latest request to submit a shelf for a conflict, and how it went
export type ShelfSubmitStatus = {
	shelfCl: number
	by: string
	requestedBy?: string // who actually asked, when an automated resolver is named in by
	state: 'queued' | 'submitted' | 'refused'
	message?: string
	submittedCl?: number
}

type GraphBotError = {
	nodeBot: string
	error: string
}

export interface GraphBotState {
	isRunningBots: boolean
	lastBranchspecCl?: number
	lastError?: GraphBotError
	aliases?: string[]
}

export type User = {userName: string, displayName: string, privileges?: string[]}
export type UserStatusData = {
	started: Date
	version: string
	user: User
	branches: BranchStatus[]
	botStates: [string, GraphBotState][]
	insufficientPrivelege?: boolean
}
