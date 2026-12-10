// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Branch, BranchArg, BranchGraphInterface, OperationResult, ShelfSubmitResult, StompVerification, UnlockVerification } from "./branch-interfaces";
import { BlockagePauseInfoMinimal, BranchStatus } from "./status-types"
import { TickJournal } from "./tick-journal";
import { Membership } from "./targets";


export interface Bot {
	start(): Promise<void>;
	tick(): Promise<boolean>;

	fullName: string;
	fullNameForLogging: string

	isRunning: boolean;
	isActive: boolean;

	lastCl: number

	tickCount: number

	tickJournal?: TickJournal;
}

export interface NodeBotIPC extends BotIPC {
	reconsider(instigator: string, changeCl: number, additionalArgs?: Partial<ReconsiderArgs>): void

	checkSkip(changeCl: number, targetBranchName: string): OperationResult
	createShelf(owner: string, workspace: string, changeCl: number, targetBranchName: string, skipAfterShelf?: boolean, ownerEmail?: string): Promise<OperationResult>

	verifyStomp(changeCl: number, targetBranchName: string): Promise<StompVerification>
	stompChanges(owner: string, changeCl: number, targetBranchName: string, ownerEmail?: string): Promise<OperationResult>

	verifyUnlock(changeCl: number, targetBranchName: string): Promise<UnlockVerification>
	unlockChanges(owner: string, changeCl: number, targetBranchName: string): Promise<OperationResult>

	approveAndSubmit(owner: string, changeCl: number, targetBranchName: string, ownerEmail?: string, userTags?: string[]): Promise<OperationResult>
	getApprovalInfo(who: string, targetBranchName: string, ownerEmail?: string, userTags?: string[]): Promise<{ membership: Membership, description: string } | null>

	submitShelf(who: string, changeCl: number, targetBranchName: string, shelfCl: number, whoEmail?: string, userTags?: string[], resolvedBy?: string): Promise<ShelfSubmitResult>
	canSubmitShelf(targetBranchName: string, userTags?: string[]): boolean
}



export interface BotIPC extends Bot, IPCControls {
}

export interface IPCControls {
	block(info: BlockagePauseInfoMinimal): void
	unblock(reason: string): void

	pause(message: string, owner: string): void
	unpause(requester: string): void

	reconsider(instigator: string, changeCl: number, additionalArgs?: Partial<ReconsiderArgs>): void

	acknowledge(acknowledger: string, changeCl: number) : OperationResult
	unacknowledge(changeCl: number) : OperationResult
	
	forceSetLastClWithContext(value: number, culprit: string, reason: string, unblock?: boolean, isSkip?: boolean, skipReasonCode?: string): number
	setGateCl(value: number, culprit: string, reason: string): Promise<number | null>

	setTemporaryGate(value: number, culprit: string, reason: string): Promise<number | null>
	clearTemporaryGate(culprit: string, reason: string): void
}

export interface EdgeBotInterface {
	getIPCControls(): IPCControls

	bypassGateWindow(sense: boolean): void
}

export interface NodeBotInterface extends NodeBotIPC {
	branch: Branch
	lastCl: number

	readonly branchGraph: BranchGraphInterface
	//readonly edges: Map<string, EdgeBot>
	hasEdge(branchName: BranchArg): boolean
	getEdgeIPCControls(branchName: BranchArg): IPCControls | null
	getImmediateEdge(branchName: BranchArg): EdgeBotInterface | null

	getNumConflicts(): number
	reparseOutstandingSyntaxErrorsForRetry(): Promise<number>
	applyStatus(status: BranchStatus): Promise<void>

}

// queued change vs reconsider:

//  reconsider is the name of user facing 'queue change' operation, but also the top level call to add to the queue,
//  used by stomp etc.

// slightly sneaky that since NodeBot.reconsider's additional args are optional, it fulfils both of these, i.e.
// implements the base bot reconsider function, and it also the 'queue change' function.

// ReconsiderArgs are the additional args used by stomp etc. I'm adding commandOverride to them, even though that's a
// slightly different pattern (unless it breaks something)

export type ReconsiderArgs = {
	additionalFlags: string[]
	workspace: string
	targetBranchName: string
	description: string
	commandOverride: string
	shelfCl: number // submit_shelf: the resolver's shelf
	resolvedBy: string // submit_shelf: an automated resolver's name for the description
	resolverDescription: string // submit_shelf: the shelf's description when queued, the merge's text in place of the source change's
}

export type QueuedChange = Partial<ReconsiderArgs> & {
	cl: number
	who: string
	timestamp: number 
}
