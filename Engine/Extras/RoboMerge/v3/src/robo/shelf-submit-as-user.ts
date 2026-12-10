// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger, sanitizeError } from '../common/logger'
import { DescribeResult, PerforceContext, Workspace } from '../common/perforce'
import { acquireCommitWorkspace } from './backout'
import { Branch } from './branch-interfaces'
import { GraphBot } from './graphbot'
import { checkShelfOwnerName, checkShelfPending, checkUnshelvedShelf, perforceRefusal, refusedFiles, shelfAsUserDescription } from './shelf-submit'
import { Status } from './status'
import { combineMacros, parseDescription } from './targets'

export interface ShelfAsUserResult {
	success: boolean
	message: string
	submittedCl?: number
}

// Requests to the same stream share its commit workspace, so they run one after another
const streamQueues = new Map<string, Promise<unknown>>()

function oneAtATime<T>(key: string, work: () => Promise<T>): Promise<T> {
	const result = (streamQueues.get(key) || Promise.resolve()).then(work)
	const done = result.catch(() => {})
	streamQueues.set(key, done)
	done.then(() => {
		if (streamQueues.get(key) === done) {
			streamQueues.delete(key)
		}
	})
	return result
}

// submit_shelf_as: someone's shelf (an agent's build fix, say) goes into its stream as it is, like
// a backout: not tied to a node. The stream is the one a RoboMerge node the caller can see manages
// every shelved file in. RoboMerge unshelves it into its own changelist, checks there is nothing to
// resolve and nothing shelved against an older revision than head, submits it, makes user its owner
// and then tries to delete the shelf. requester is who asked, for the description. Never throws.
export async function submitShelfAsUser(p4: PerforceContext, graphBots: Iterable<GraphBot>, shelfCl: number,
		user: string, requester: string, tags: Set<string>, logger: ContextualLogger): Promise<ShelfAsUserResult> {
	let result: ShelfAsUserResult
	try {
		result = await checkAndSubmit(p4, [...graphBots], shelfCl, user, requester, tags, logger)
	}
	catch (err) {
		logger.printException(err, `submit_shelf_as of shelf ${shelfCl} threw`)
		result = { success: false, message: `Could not submit shelf ${shelfCl} (see the RoboMerge log)` }
	}
	logger.info(sanitizeError(`submit_shelf_as by ${requester}: shelf ${shelfCl} as ${user}, ` +
		(result.success ? `submitted as CL ${result.submittedCl}` : `refused: ${result.message}`)))
	return result
}

// The stream nodes on this server, visible to the caller, whose root holds every shelved file.
// Several bots may monitor the same files; each would parse the submitted description.
export function nodesHolding(graphBots: GraphBot[], serverID: string | undefined, depotFiles: string[], tags: Set<string>, logger: ContextualLogger) {
	return branchesOnServer(graphBots, serverID).filter(branch => branch.stream
		&& depotFiles.every(file => underRoot(branch, file)) && Status.includeBranch(branch.visibility, tags, logger))
}

// Every node that will parse the submitted change's description: any of its files under the root,
// visible to the caller or not
export function nodesParsing(graphBots: GraphBot[], serverID: string | undefined, depotFiles: string[]) {
	return branchesOnServer(graphBots, serverID).filter(branch => depotFiles.some(file => underRoot(branch, file)))
}

function branchesOnServer(graphBots: GraphBot[], serverID: string | undefined) {
	return graphBots.flatMap(graphBot => graphBot.branchGraph.branches)
		.filter(branch => branch.rootPath && PerforceContext.sameServerID(branch.config.streamServer, serverID))
}

function underRoot(branch: Branch, depotFile: string) {
	return depotFile.toLowerCase().startsWith(branch.rootPath.replace(/\/\.\.\.$/, '').toLowerCase() + '/')
}

async function checkAndSubmit(p4: PerforceContext, graphBots: GraphBot[], shelfCl: number,
		user: string, requester: string, tags: Set<string>, logger: ContextualLogger): Promise<ShelfAsUserResult> {
	const nameError = checkShelfOwnerName(user)
	if (nameError) {
		return { success: false, message: nameError }
	}

	let shelf: DescribeResult | null = null
	try {
		shelf = await p4.describe(shelfCl, { summaryOnly: true, includeShelved: true })
	}
	catch (err) {
		if (!/unknown|no such changelist/i.test(String(err))) {
			// not the p4 error: the CL could be anyone's
			logger.warn(sanitizeError(`submit_shelf_as could not describe shelf CL ${shelfCl}: ${err}`))
			return { success: false, message: `Could not read shelf CL ${shelfCl}` }
		}
	}
	const pendingError = checkShelfPending(shelf, shelfCl)
	if (pendingError) {
		return { success: false, message: pendingError }
	}
	// One message whether no node holds the files or only nodes the caller can't see do
	const depotFiles = shelf!.entries.map(entry => entry.depotFile)
	const nodes = nodesHolding(graphBots, p4.serverID, depotFiles, tags, logger)
	if (nodes.length === 0) {
		return { success: false, message: `Shelf CL ${shelfCl} is not all in one stream that RoboMerge manages for you` }
	}
	const branch = nodes[0]
	const stream = branch.stream!

	// The user as Perforce spells it. An exact match only, should p4 users ever match a pattern.
	try {
		const record = await p4.getUserStrict(user)
		if (!record || typeof record.User !== 'string' || record.User.toLowerCase() !== user.toLowerCase()) {
			return { success: false, message: `There is no Perforce user ${user}` }
		}
		user = record.User
	}
	catch (err) {
		logger.warn(sanitizeError(`submit_shelf_as could not look up Perforce user ${user}: ${err}`))
		return { success: false, message: `Could not look up Perforce user ${user}` }
	}

	// A RoboMerge merge would lose its source and flow as a new change, leaving its edge blocked
	if (/^\s*#ROBOMERGE-SOURCE\b/im.test(shelf!.description)) {
		return { success: false, message: `Shelf CL ${shelfCl} is a RoboMerge merge; use submit_shelf to resolve a blocked merge` }
	}
	const description = shelfAsUserDescription(shelf!.description, user, requester)
	for (const node of nodesParsing(graphBots, p4.serverID, depotFiles)) {
		const errors = descriptionErrors(node, description, logger)
		if (errors.length > 0) {
			// a node the caller can't see isn't named
			return { success: false, message: Status.includeBranch(node.visibility, tags, logger)
				? `The shelf's description would block ${node.name}: ${errors.join('; ')}`
				: `The shelf's description would block a RoboMerge branch` }
		}
	}

	return await oneAtATime(`${p4.serverID}:${stream.toLowerCase()}`,
		() => unshelveAndSubmit(p4, branch.parent.botname, branch, stream, shelf!, description, shelfCl, user, logger))
}

// A command RoboMerge can't parse would block the node with a syntax error once submitted
function descriptionErrors(branch: Branch, description: string, logger: ContextualLogger): string[] {
	const botConfig = branch.parent.config
	const parsed = parseDescription(description, {
		parser: branch.changelistParser,
		isDefaultBot: branch.isDefaultBot,
		graphBotName: branch.parent.botname,
		cl: 0,
		aliasesUpper: botConfig.aliases.map(alias => alias.toUpperCase()),
		macros: combineMacros(branch.macros, botConfig.macros),
		logger
	})
	return parsed.errors
}

// A request whose cleanup failed may have left a changelist with files open in the workspace,
// which would make every later unshelve fail
async function revertLeftovers(p4: PerforceContext, workspace: Workspace) {
	for (const change of await p4.get_pending_changes(workspace.name) as { change: number }[]) {
		await p4.revert(workspace, change.change, [])
		await p4.deleteCl(workspace, change.change)
	}
}

async function unshelveAndSubmit(p4: PerforceContext, botname: string, branch: Branch, stream: string, shelf: DescribeResult,
		description: string, shelfCl: number, user: string, logger: ContextualLogger): Promise<ShelfAsUserResult> {
	let workspace: Workspace
	let newCl: number
	try {
		workspace = await acquireCommitWorkspace(p4, stream, botname, logger, 'SHELF')
		await revertLeftovers(p4, workspace)
		// the shelf's own type: a restricted shelf's description stays restricted once submitted
		// (and on servers that force restricted changes every shelf is restricted)
		newCl = await p4.new_cl(workspace, description, undefined, undefined, shelf.changeType === 'restricted' ? 'restricted' : 'public')
	}
	catch (err) {
		logger.warn(sanitizeError(`submit_shelf_as could not prepare a changelist in ${stream}: ${err}`))
		return { success: false, message: `Could not prepare a changelist for shelf ${shelfCl} (see the RoboMerge log)` }
	}

	// revert and delete separately, so a failed revert still lets the empty CL go
	const cleanup = async () => {
		try {
			await p4.revert(workspace, newCl, [])
		}
		catch (err) {
			logger.warn(sanitizeError(`submit_shelf_as: revert of CL ${newCl} during cleanup failed: ${err}`))
		}
		try {
			await p4.deleteCl(workspace, newCl)
		}
		catch (err) {
			logger.warn(sanitizeError(`submit_shelf_as: delete of CL ${newCl} during cleanup failed: ${err}`))
		}
	}

	try {
		await p4.sync(workspace, branch.rootPath + '#0')
		await p4.unshelve(workspace, shelfCl, newCl)

		// Everything opened, wherever it is: the shelf may have been reshelved since it was checked,
		// and the stream's view may map paths outside it (import+)
		const allOpened = await p4.opened(workspace, newCl)
		const prefix = (branch.rootPath.endsWith('...') ? branch.rootPath.slice(0, -3) : branch.rootPath).toLowerCase()
		const outsideRoot = allOpened.filter(file => !file.depotFile.toLowerCase().startsWith(prefix)).length
		if (outsideRoot > 0 || allOpened.length > shelf.entries.length) {
			await cleanup()
			return { success: false, message: `Shelf CL ${shelfCl} changed while RoboMerge was submitting it` }
		}

		// by changelist rather than per path, so a large shelf can't overflow the command line
		const opened = await p4.fstat(workspace, ['-Ro', '-e', newCl.toString(), branch.rootPath]) as any[]
		const problem = checkUnshelvedShelf({ shelfCl, unshelvedCount: opened.length, shelvedCount: shelf.entries.length })
		if (problem) {
			await cleanup()
			return { success: false, message: problem }
		}

		// submitted as handed over: Perforce decides whether it's resolved and current, and says why not
		let submitted = await p4.submit(workspace, newCl, undefined, { reportConflicts: true })
		if (submitted === 0) {
			// the changelist is gone, which after a dropped connection usually means the submit went in
			try {
				const change: any = await p4.describe(newCl, { summaryOnly: true, originalNumber: true })
				submitted = change.status === 'submitted' ? Number(change.change) || 0 : 0
			}
			catch (err) {
				logger.warn(sanitizeError(`submit_shelf_as: could not look up changelist ${newCl} by its original number: ${err}`))
				submitted = 0
			}
		}
		if (typeof submitted !== 'number' || submitted <= 0) {
			// the files behind a refusal, for the message, before the changelist is cleaned up
			let refused = {}
			if (typeof submitted === 'string') {
				try {
					const now = await p4.fstat(workspace, ['-Ro', '-e', newCl.toString(), branch.rootPath]) as any[]
					const unresolved = await p4.fstat(workspace, ['-Ro', '-Ru', '-e', newCl.toString(), branch.rootPath]) as any[]
					refused = refusedFiles(now, unresolved.map(file => file.depotFile as string))
				}
				catch (err) {
					logger.warn(sanitizeError(`submit_shelf_as: could not list the files behind the refusal of shelf ${shelfCl}: ${err}`))
				}
			}
			await cleanup()
			if (submitted === 0) {
				return { success: false, message: `Perforce did not submit shelf ${shelfCl}: changelist ${newCl} has nothing to submit or no longer exists (see the RoboMerge log)` }
			}
			logger.warn(sanitizeError(`submit_shelf_as: submit of shelf ${shelfCl} in CL ${newCl} failed: ${submitted}`))
			return { success: false, message: perforceRefusal(shelfCl, String(submitted), workspace.name, refused) }
		}

		// Not fatal: the #ROBOMERGE-AUTHOR tag still names the user
		let owned = `owned by ${user}`
		try {
			await p4.editOwner(workspace, submitted, user, { changeSubmitted: true })
		}
		catch (err) {
			logger.warn(sanitizeError(`submit_shelf_as: could not set owner of CL ${submitted} to ${user}: ${err}`))
			owned = `but RoboMerge could not make ${user} its owner (#ROBOMERGE-AUTHOR names them)`
		}
		await deleteShelf(p4, botname, stream, workspace, shelfCl, submitted, logger)
		return { success: true, message: `Shelf ${shelfCl} submitted to ${branch.name} as CL ${submitted}, ${owned}`, submittedCl: submitted }
	}
	catch (err) {
		logger.warn(sanitizeError(`submit_shelf_as: shelf ${shelfCl} to ${branch.name} failed in CL ${newCl}: ${err}`))
		await cleanup()
		return { success: false, message: `Could not submit shelf ${shelfCl} (see the RoboMerge log)` }
	}
}

// Deleting another user's shelf needs admin, so a failure is only logged. A promoted shelf made in
// a workspace on an edge server can only be deleted on that edge, from a workspace of RoboMerge's.
async function deleteShelf(p4: PerforceContext, botname: string, stream: string, workspace: Workspace,
		shelfCl: number, submittedCl: number, logger: ContextualLogger) {
	try {
		const shelfClient = (await p4.getChange(shelfCl)).client as string
		const edgeServer = await p4.getWorkspaceEdgeServer(shelfClient)
		if (edgeServer === false) {
			logger.warn(`Submitted CL ${submittedCl}, but could not delete shelf ${shelfCl}: its workspace's edge server has no address`)
		}
		else if (edgeServer) {
			const edgeWorkspace = await acquireCommitWorkspace(p4, stream, botname, logger, 'SHELF', edgeServer)
			await p4.delete_shelved(edgeWorkspace, shelfCl, edgeServer.address)
		}
		else {
			await p4.delete_shelved(workspace, shelfCl)
		}
	}
	catch (err) {
		logger.warn(sanitizeError(`Submitted CL ${submittedCl}, but could not delete shelf ${shelfCl}: ${err}`))
	}
}
