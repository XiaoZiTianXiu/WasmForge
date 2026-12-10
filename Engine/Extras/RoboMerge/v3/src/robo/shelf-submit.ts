// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { DescribeResult } from '../common/perforce'
import { isSourceTagLine } from './source-tags'
import { FailureKind, SHELF_SUBMIT_KINDS } from './status-types'

// submit_shelf: a person or an automated resolver integrates a blocked change, resolves it and
// shelves the result; RoboMerge checks the shelf against the blockage and submits it as the
// merge. These are the checks that need no Perforce access, so they can be unit tested.

// Every edge takes a submitted shelf unless it has disallowShelfSubmit. Also refused across servers,
// and on an approval-gated edge, where the resolved merge would be shelved for an approval nobody
// can act on (the edge stays blocked).
export function shelfSubmitUnavailable(args: { target: string, disallowed: boolean, approval: boolean, crossServer: boolean }): string | null {
	if (args.disallowed) {
		return `Shelf submit is not allowed on ${args.target}`
	}
	if (args.crossServer) {
		return `Shelf submit is not supported across servers (to ${args.target})`
	}
	if (args.approval) {
		return `Shelf submit is not supported on ${args.target}, which has an approval gate`
	}
	return null
}

// Which blockages a shelf can clear: SHELF_SUBMIT_KINDS (status-types.ts). Whatever the kind, the
// shelf must still integrate everything p4 would (checkUnshelvedShelf), and a submit that fails
// (files still locked, a trigger) leaves the edge blocked. Approvals, filters, disallowed files and
// syntax errors have nothing for a resolver to merge, or are gates a shelf mustn't bypass.
export function checkShelfSubmitBlockage(args: {
	cl: number, target: string, blocked: boolean, blockageCl?: number, conflictKind?: FailureKind
}): string | null {
	if (!args.blocked) {
		return `${args.target} is not blocked, nothing to resolve`
	}
	if (args.blockageCl !== args.cl) {
		return `Requested change CL "${args.cl}" does not match blockage change CL "${args.blockageCl}"`
	}
	if (!args.conflictKind || !SHELF_SUBMIT_KINDS.has(args.conflictKind)) {
		return `CL ${args.cl} to ${args.target} is blocked by ${args.conflictKind ? `a '${args.conflictKind}'` : 'an unrecorded failure'}; a shelf can only resolve ${[...SHELF_SUBMIT_KINDS].map(k => `'${k}'`).join(', ')}`
	}
	return null
}

// A pending changelist with shelved files
export function checkShelfPending(shelf: DescribeResult | null, shelfCl: number): string | null {
	if (!shelf) {
		return `Shelf CL ${shelfCl} does not exist (a shelf made on an edge server must be promoted)`
	}
	if (shelf.status !== 'pending') {
		return `CL ${shelfCl} is not a pending changelist`
	}
	if (shelf.entries.length === 0) {
		return `CL ${shelfCl} has no shelved files`
	}
	return null
}

// The shelf itself, before it is unshelved: pending, has shelved files, every file in the target
// branch. Whether it is a resolve of the blocked CL is checked once unshelved (checkUnshelvedShelf).
export function checkShelfDescription(shelf: DescribeResult | null, shelfCl: number, targetRoot: string): string | null {
	const pendingError = checkShelfPending(shelf, shelfCl)
	if (pendingError || !shelf) {
		return pendingError
	}
	// Case-insensitive, as servers may be. The paths aren't named: the shelf could be anyone's,
	// in a depot the caller can't see.
	const prefix = (targetRoot.endsWith('...') ? targetRoot.slice(0, -3) : targetRoot).toLowerCase()
	const outside = shelf.entries.filter(entry => !entry.depotFile.toLowerCase().startsWith(prefix)).length
	if (outside > 0) {
		return `Shelf CL ${shelfCl} has ${outside} file(s) outside ${targetRoot}`
	}
	return null
}

const MAX_LISTED_PATHS = 20

// The refusal is persisted in the conflict and DM'd, so a huge merge mustn't list every file
export function listPaths(paths: string[]) {
	return paths.length <= MAX_LISTED_PATHS ? paths.join(', ')
		: `${paths.slice(0, MAX_LISTED_PATHS).join(', ')} and ${paths.length - MAX_LISTED_PATHS} more`
}

// Checks the shelf once it is unshelved into RoboMerge's own changelist, for what only RoboMerge
// can know. notIntegrated: files a preview integrate of the CL would still open, i.e. files the
// shelf has no integration record for (a file the resolution drops still needs one, as a null merge).
// shelvedCount / unshelvedCount: files in the shelf and files opened from it, so any the workspace
// view left out (e.g. a path in a different case on a case-sensitive server) are noticed rather
// than silently not submitted. Whether the shelf is resolved and current against the target is
// Perforce's call: the shelf is submitted as handed over, and Perforce's refusal is the answer.
// submit_shelf_as has no CL to integrate, so passes neither cl nor notIntegrated.
export function checkUnshelvedShelf(args: { cl?: number, shelfCl: number, notIntegrated?: string[], unshelvedCount: number,
	shelvedCount: number }): string | null {
	const problems: string[] = []
	if (args.unshelvedCount < args.shelvedCount) {
		problems.push(`${args.shelvedCount - args.unshelvedCount} file(s) in shelf CL ${args.shelfCl} could not be unshelved into the target workspace`)
	}
	if (args.notIntegrated && args.notIntegrated.length > 0) {
		problems.push(`Shelf CL ${args.shelfCl} does not integrate all of CL ${args.cl}; still to integrate (null merge any the resolution drops): ${listPaths(args.notIntegrated)}`)
	}
	return problems.length > 0 ? problems.join('\n') : null
}

const MAX_REFUSAL_LINES = 20
const MAX_REFUSAL_CHARS = 4000

// What made Perforce refuse, from fstat of the files opened from the shelf after the failed submit:
// files opened at an older revision than the target's head, and files still to resolve. For the
// message only: whether to submit was Perforce's call.
export function refusedFiles(opened: { depotFile: string, action?: string, haveRev?: string | number, headRev?: string | number, headAction?: string }[],
	unresolved: string[]) {
	// An add is stale when the file now exists at head; anything else when it was opened at another
	// revision than head (a delete kept on a deleted head isn't). haveRev, not workRev: the failed
	// submit has already moved workRev to head to schedule the resolve.
	const isAdd = (action?: string) => /add|branch|import/.test(action || '')
	const stale = opened
		.filter(file => isAdd(file.action)
			? file.headRev !== undefined && file.headAction !== undefined && !/delete/.test(file.headAction)
			: file.haveRev !== undefined && file.headRev !== undefined && Number(file.haveRev) !== Number(file.headRev))
		.map(file => isAdd(file.action) ? `${file.depotFile} (now exists at #${file.headRev})`
			: `${file.depotFile} (shelved at #${file.haveRev}, target at #${file.headRev})`)
	return { stale, unresolved }
}

// Perforce's refusal of a shelf's submit, as recorded on the conflict and DM'd: Perforce's own words,
// with RoboMerge's workspace name and paths on RoboMerge's machine replaced, without p4's advice to
// resubmit or resolve (that's about RoboMerge's changelist, not the resolver's), naming the files
// that made it refuse when it was the target moving on or files left to resolve.
export function perforceRefusal(shelfCl: number, output: string, workspace?: string,
	files: { stale?: string[], unresolved?: string[] } = {}): string {
	const conflict = /Out of date files must be resolved|Merges still pending/.test(output)
		|| !!(files.stale && files.stale.length) || !!(files.unresolved && files.unresolved.length)
	// local paths first: the workspace name is in them, and its replacement would end the match
	let lines = output.split(/\r?\n/)
		.map(line => line
			.replace(/\s*--\s*fix problems[^']*use 'p4 submit -c \d+'\.?\s*$/i, '')
			.replace(/\s*--\s*use 'resolve' to merge files\.?\s*$/i, '')
			.replace(/(^|[\s'"(=<\[])(?:[A-Za-z]:[\\/]|\\\\)[^\s'"(),<>\[\]]*/g, "$1[path on RoboMerge's machine]")
			.replace(/(^|[\s'"(=<\[])\/(?!\/)[\w.@+~-]+(?:\/[^\s'"(),<>\[\]]*)?/g, "$1[local path]"))
		.map(line => workspace ? line.split(workspace).join("RoboMerge's workspace") : line)
		.filter(line => line.trim())
	if (lines.length > MAX_REFUSAL_LINES) {
		lines = [...lines.slice(0, MAX_REFUSAL_LINES), `... and ${lines.length - MAX_REFUSAL_LINES} more line(s)`]
	}
	// Perforce's part is capped before RoboMerge's own lines go on, so those always show
	let perforceText = lines.join('\n')
	if (perforceText.length > MAX_REFUSAL_CHARS) {
		perforceText = perforceText.slice(0, MAX_REFUSAL_CHARS) + '...'
	}
	lines = perforceText ? [perforceText] : []
	if (files.stale && files.stale.length) {
		lines.push(`Out of date against the target: ${listPaths(files.stale)}`)
	}
	if (files.unresolved && files.unresolved.length) {
		lines.push(`Still to resolve: ${listPaths(files.unresolved)}`)
	}
	if (conflict) {
		lines.push('The target changed since the shelf was made, or the shelf has files still to resolve: sync its files, resolve, reshelve, and ask again.')
	}
	const body = lines.length ? lines.join('\n') : '(Perforce gave no reason RoboMerge can show; see the RoboMerge log)'
	return `Perforce refused to submit shelf CL ${shelfCl}:\n${body}`
}

// submit_shelf_as: RoboMerge submits any shelf to the stream its files are in, owned by a named user (for an
// agent fixing a build, with no blockage behind it). Callers need this tag, which a bot-group
// gives, or admin.
export const SHELF_SUBMIT_AS_TAG = 'shelfsubmit'

export function canSubmitShelfAs(tags: Set<string>) {
	return tags.has(SHELF_SUBMIT_AS_TAG) || tags.has('admin')
}

// A Perforce user name, as it goes into the description
export function checkShelfOwnerName(user: string): string | null {
	// no '...', a Perforce wildcard
	return /^(?!.*\.\.)[A-Za-z0-9][\w.-]{0,63}$/.test(user) ? null : `"${user}" is not a valid Perforce user name`
}

// The shelf's description without any RoboMerge tags or source lines it carries, which would
// misattribute the change or make it look like a merge, plus who it is for and who asked.
// #ROBOMERGE: commands are kept, so the change merges on as its description says.
export function shelfAsUserDescription(shelfDescription: string, user: string, requester: string) {
	return `${withoutRoboMergeTags(shelfDescription)}\n#ROBOMERGE-AUTHOR: ${user}\n#ROBOMERGE-SUBMITTED-BY: ${requester}\n`
}

function withoutRoboMergeTags(text: string) {
	return (text || '').split('\n')
		.filter(line => !/^\s*#ROBOMERGE-/i.test(line) && !isSourceTagLine(line))
		.join('\n')
		.trimEnd()
}

// submit_shelf: the shelf's description is the merge's text, in place of the source change's (so a
// resolver can fix text a submit trigger rejected), and RoboMerge adds its tags on top as for any
// merge. Every #ROBOMERGE line goes, commands included: RoboMerge adds them again from the source
// change. Null if nothing is left, and the source change's text is used.
export function shelfAsMergeDescription(shelfDescription: string): string | null {
	const text = (shelfDescription || '').replace(/\r\n/g, '\n').split('\n')
		.filter(line => !/^\s*#ROBOMERGE/i.test(line) && !isSourceTagLine(line))
		.join('\n')
		.trim()
	return text || null
}
