// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// User-facing backout facility. Reverses an already-submitted changelist by
// landing a new [Backout] changelist on the same stream, attributed to the
// requesting user and submitted by the bot. This is the server-side equivalent
// of the P4VUtils Safe Backout tool (undo + convert-to-edit), writing the same
// [Backout] - CL{N} marker that the downstream stomp backout-restore feature
// keys on (see backout-restore.ts / targets.ts detectBackout).

import { promises as fs } from 'fs'
import { ContextualLogger, sanitizeError } from '../common/logger'
import {
	DescribeResult, EdgeServer, getRootDirectoryForBranch, isExecP4Error, OpenedFileRecord,
	PerforceContext, Workspace
} from '../common/perforce'
import * as p4util from '../common/p4util'
import { findSourceTag, isSourceTagLine, originCL } from './source-tags'

// --------------------------------------------------------------------------
// Pure helpers (unit-tested in backout-tests.ts)
// --------------------------------------------------------------------------

export type BackoutSeverity = 'block' | 'warning' | 'info'

export type BackoutWarningKind =
	| 'not-original'
	| 'version-file'
	| 'binary-not-at-head'
	| 'binary-head-unknown'
	| 'backout-of-backout'
	| 'opened-elsewhere'
	| 'refused'

export interface BackoutWarning {
	kind: BackoutWarningKind
	severity: BackoutSeverity
	message: string
	depotFile?: string
}

// Files that drive asset versioning; backing these out is flagged (warning).
const VERSION_FILE_REGEX = /(\/|Object|Custom)Versions?\.(h|inl)$/i

// Split a list of file arguments so a single p4 invocation never overflows the
// command line. Chunking by character length (not file count) is required
// because depot paths vary wildly in length -- a fixed count overflows the
// Windows ~32KB limit for long paths (the ENAMETOOLONG case). The limit is kept
// well under 32KB to leave room for the p4 command prefix.
const MAX_ARG_CHARS = 16000

function chunkByArgLength(args: string[]): string[][] {
	const out: string[][] = []
	let cur: string[] = []
	let curLen = 0
	for (const a of args) {
		const len = a.length + 1 // + separating space
		if (cur.length > 0 && curLen + len > MAX_ARG_CHARS) {
			out.push(cur)
			cur = []
			curLen = 0
		}
		cur.push(a)
		curLen += len
	}
	if (cur.length > 0) {
		out.push(cur)
	}
	return out
}

// "1 file" / "N files"
export function pluralFiles(n: number): string {
	return `${n} file${n === 1 ? '' : 's'}`
}

export function isVersionFile(depotFile: string): boolean {
	return VERSION_FILE_REGEX.test(depotFile)
}

export function isLockedBinary(type: string): boolean {
	// +l (exclusive-open) filetypes, e.g. 'binary+l'
	return /\+\w*l/i.test(type)
}

// Build the [Backout] changelist description. Must begin with the marker that
// targets.ts detectBackout() recognizes ('[Backout] ... CL<n>'), so downstream
// auto-restore fires. Mirrors a reconsider: #ROBOMERGE-OWNER is the requester
// (drives conflict handling), #ROBOMERGE-AUTHOR records the original author, and
// the author is also #fyi'd. After submit the CL is re-owned to the author (see
// performBackout), matching how robomerge owns every change it makes.
export function generateBackoutDescription(
		targetCl: number, originalDescription: string, author: string, requester: string): string {

	// Strip tags we do not want to carry into the backout CL.
	const tagsToRemove = ['#lockdown', '#Synced-CL', '#ROBOMERGE-OWNER', '#ROBOMERGE-AUTHOR']
	const cleaned = (originalDescription || '').split('\n')
		.filter(line => !tagsToRemove.some(tag => line.trim().toLowerCase().startsWith(tag.toLowerCase()))
			&& !isSourceTagLine(line))
		.join('\n')
		.trimEnd()

	const lines = [`[Backout] - CL${targetCl}`]
	if (requester) {
		lines.push(`#ROBOMERGE-OWNER: ${requester}`)
	}
	if (author && author !== 'robomerge') {
		lines.push(`#ROBOMERGE-AUTHOR: ${author}`)
		lines.push(`#fyi ${author}`)
	}
	lines.push(
		'Original CL Desc',
		'-----------------------------------------------------------------',
		cleaned)

	return lines.join('\n') + '\n'
}

// Read-only safety classification from a describe record plus the head revisions
// of any locked-binary files (fetched separately so this stays pure).
export function classifyBackoutSafety(
		describe: DescribeResult,
		binaryHeadRevByFile: Map<string, number>,
		binaryChecked: boolean = true): BackoutWarning[] {

	const warnings: BackoutWarning[] = []
	const desc = describe.description || ''

	// Backout-of-backout: hard block, recommend acting on the original instead.
	if (/^\s*\[Backout\]/i.test(desc)) {
		warnings.push({
			kind: 'backout-of-backout',
			severity: 'block',
			message: 'This changelist is itself a [Backout]. To reverse it and restore the original ' +
				'change, use the Safe Restore tool in P4V.'
		})
	}

	// Not the original submit (an integration or a cherry-pick): warn + (caller offers
	// redirect). Backing such a CL out where it landed is unsafe.
	const matchedTag = findSourceTag(desc)
	if (matchedTag) {
		warnings.push({
			kind: 'not-original',
			severity: 'warning',
			message: `This changelist did not originate on this stream (found ${matchedTag}). ` +
				'To be safe, backout the change where it was originally submitted.'
		})
	}

	for (const entry of describe.entries) {
		if (isVersionFile(entry.depotFile)) {
			warnings.push({
				kind: 'version-file',
				severity: 'warning',
				message: 'Affects asset versioning; a backout can have wide-reaching effects.',
				depotFile: entry.depotFile
			})
		}

		if (binaryChecked && isLockedBinary(entry.type)) {
			const headRev = binaryHeadRevByFile.get(entry.depotFile)
			if (headRev !== undefined && headRev !== entry.rev) {
				// A locked (+l) binary can only be reversed when it is at head; a
				// newer revision exists, so a clean backout is not possible.
				warnings.push({
					kind: 'binary-not-at-head',
					severity: 'block',
					message: `This changelist edits revision #${entry.rev} of a binary file, but a ` +
						`newer revision (#${headRev}) has since been submitted. Binary files can only ` +
						`be backed out when the changelist holds their latest revision.`,
					depotFile: entry.depotFile
				})
			}
			else if (headRev === undefined) {
				// Head revision lookup failed -- cannot confirm safety.
				warnings.push({
					kind: 'binary-head-unknown',
					severity: 'warning',
					message: 'Robomerge could not read the latest revision of this locked binary file ' +
						'(a Perforce lookup failed), so it cannot confirm the file is safe to backout.',
					depotFile: entry.depotFile
				})
			}
		}
	}

	return warnings
}

export function hasBlockingWarning(warnings: BackoutWarning[]): boolean {
	return warnings.some(w => w.severity === 'block')
}

// Non-blocking warnings the caller has not acknowledged. The confirmation page puts these
// in front of a person before it will show the confirm button; a REST or MCP caller sees
// nothing unless it asks, so execute refuses until each kind is named back. Deliberately
// keyed on kind, not message: the caller has to have read what the warning WAS.
export function unacknowledgedWarnings(warnings: BackoutWarning[], acknowledge?: string): BackoutWarning[] {
	const acknowledged = new Set((acknowledge || '').split(',').map(s => s.trim().toLowerCase()).filter(Boolean))
	const seen = new Set<string>()
	return warnings.filter(w => {
		if (w.severity !== 'warning' || acknowledged.has(w.kind.toLowerCase()) || seen.has(w.kind)) {
			return false
		}
		seen.add(w.kind)
		return true
	})
}

// Collapse per-file warnings into path-free, count-based messages for the
// client. No depot paths or revision details are exposed (the page must never
// show changelist contents); the user still learns the nature and magnitude of
// each issue.
export function toClientWarnings(warnings: BackoutWarning[]): BackoutWarning[] {
	const out: BackoutWarning[] = []
	const counts = new Map<BackoutWarningKind, number>()
	for (const w of warnings) {
		if (w.kind === 'binary-not-at-head' || w.kind === 'binary-head-unknown' || w.kind === 'version-file') {
			counts.set(w.kind, (counts.get(w.kind) || 0) + 1)
		}
		else {
			// Already path-free (not-original, backout-of-backout, opened-elsewhere).
			out.push({ kind: w.kind, severity: w.severity, message: w.message })
		}
	}
	const n = (k: BackoutWarningKind) => counts.get(k) || 0
	if (n('binary-not-at-head') > 0) {
		const c = n('binary-not-at-head')
		out.push({ kind: 'binary-not-at-head', severity: 'block',
			message: `${c} locked binary ${c === 1 ? 'file is' : 'files are'} not at the head revision, ` +
				`so this changelist cannot be safely backed out.` })
	}
	if (n('binary-head-unknown') > 0) {
		const c = n('binary-head-unknown')
		out.push({ kind: 'binary-head-unknown', severity: 'warning',
			message: `Robomerge could not verify the head revision of ${c} locked binary ${c === 1 ? 'file' : 'files'} ` +
				`in this changelist.` })
	}
	if (n('version-file') > 0) {
		const c = n('version-file')
		out.push({ kind: 'version-file', severity: 'warning',
			message: `This changelist edits ${c} asset-versioning ${c === 1 ? 'file' : 'files'}; a backout can have ` +
				`wide-reaching effects.` })
	}
	return out
}

// Partition opened files for convert-to-edit (mirrors P4VUtils ConvertToEditCommand
// action mapping). Unknown actions are returned separately so the caller can abort.
export interface ConvertToEditPartition {
	deletes: OpenedFileRecord[]
	adds: OpenedFileRecord[]
	edits: OpenedFileRecord[]
	moveAdds: OpenedFileRecord[]
	moveDeletes: OpenedFileRecord[]
	unknown: OpenedFileRecord[]
}

export function partitionForConvertToEdit(opened: OpenedFileRecord[]): ConvertToEditPartition {
	const result: ConvertToEditPartition = {
		deletes: [], adds: [], edits: [], moveAdds: [], moveDeletes: [], unknown: []
	}
	for (const rec of opened) {
		// strip any '+keyword' suffix; action can be e.g. 'move/add'
		switch (rec.action) {
			case 'delete': result.deletes.push(rec); break
			case 'branch':
			case 'add': result.adds.push(rec); break
			case 'edit':
			case 'integrate': result.edits.push(rec); break
			case 'move/add': result.moveAdds.push(rec); break
			case 'move/delete': result.moveDeletes.push(rec); break
			default: result.unknown.push(rec); break
		}
	}
	return result
}

// --------------------------------------------------------------------------
// Origin resolution (same-server source-tag chain, see source-tags.ts)
// --------------------------------------------------------------------------

export interface OriginalSubmitResult {
	originalCl: number   // resolved original submit (== input if already original)
	isOriginal: boolean  // true if the input CL was already the original submit
	chain: number[]      // CLs walked from input down to the original (inclusive)
}

// Walk the upstream source chain to find the original submit. Same-server only;
// a chain that crosses a server boundary stops at the boundary and reports the
// deepest CL reached as the best-known original.
export async function resolveOriginalSubmit(
		p4: PerforceContext, cl: number, logger: ContextualLogger): Promise<OriginalSubmitResult> {

	const chain: number[] = [cl]
	let current = cl
	const MAX_DEPTH = 50

	for (let depth = 0; depth < MAX_DEPTH; ++depth) {
		let desc: DescribeResult
		try {
			desc = await p4.describe(current, { maxFiles: 1 })
		}
		catch (err) {
			logger.warn(sanitizeError(`Backout: failed to describe CL ${current} during origin walk: ${err}`))
			break
		}
		// Only a merge that propagates onward counts here: the point of the walk is to find a
		// CL whose backout also removes the change from where the user is looking.
		const parent = originCL(desc.description || '')
		if (!parent || chain.includes(parent)) {
			break
		}
		chain.push(parent)
		current = parent
	}

	return { originalCl: current, isOriginal: current === cl, chain }
}

// --------------------------------------------------------------------------
// Verification (read-only) — feeds the confirmation page
// --------------------------------------------------------------------------

export interface BackoutFileInfo {
	depotFile: string
	action: string
	type: string
	rev: number
}

export interface BackoutVerification {
	success: boolean
	message?: string
	cl: number
	stream?: string
	author?: string
	description?: string
	files: BackoutFileInfo[]
	totalFileCount?: number  // full count when files[] is capped for the client
	warnings: BackoutWarning[]
	original: OriginalSubmitResult
	openedElsewhere: { depotFile: string, user: string, client: string }[]
	swarmURL?: string
}

// Policy gate: whether this caller may back out this changelist. Supplied by the caller
// (which has graph access and the caller's tags) so backout.ts stays free of graph and
// session concerns. Required, not optional: the gate is an authorization check, so
// forgetting it must be a compile error rather than a silently unguarded call.
//
// Gets the depot path, which the caller's own Perforce access is checked against, and the
// file list, which is checked for rootPath coverage.
export type BackoutPolicy =
	(stream: string | undefined, path: string | undefined, depotFiles: string[]) =>
	Promise<{ allowed: boolean, reason?: string }>

export async function verifyBackout(
		p4: PerforceContext, cl: number, logger: ContextualLogger,
		authorize: BackoutPolicy): Promise<BackoutVerification> {

	const empty = (message: string): BackoutVerification => ({
		success: false, message, cl, files: [], warnings: [],
		original: { originalCl: cl, isOriginal: true, chain: [cl] }, openedElsewhere: []
	})

	// These run before the gate, so they share one message: a caller the gate would refuse
	// must not learn whether the changelist is pending, shelved, empty, or missing.
	const ineligible = `CL ${cl} is not a submitted changelist with files, so it cannot be backed out.`
	let describe: DescribeResult
	try {
		describe = await p4.describe(cl)
	}
	catch (err) {
		logger.warn(sanitizeError(`Backout: could not describe CL ${cl}: ${err}`))
		return empty(ineligible)
	}

	if (describe.status !== 'submitted' || !describe.entries || describe.entries.length === 0) {
		return empty(ineligible)
	}

	// Determine the stream via the depot's StreamDepth (handles any stream depth).
	// Guarded: getStreamName indexes into the path, so a changelist p4 reports no common
	// path for would throw here rather than reach the gate below.
	const streamName = describe.path ? await p4.getStreamName(describe.path) : undefined
	const stream = (typeof streamName === 'string') ? streamName : undefined

	// Policy gate: who the caller is, and whether backout is disabled for any file in the
	// changelist. Runs unconditionally -- an unresolvable stream is a denial, not a case to
	// skip -- and short-circuits before the expensive per-file checks.
	const gate = await authorize(stream, describe.path, describe.entries.map(e => e.depotFile))
	if (!gate.allowed) {
		// A refusal returns nothing about the changelist: no author, no description, no
		// file list, and not even the stream. Otherwise verify is an information-disclosure
		// primitive for changelists the caller cannot see.
		return {
			success: true, cl, files: [], totalFileCount: 0,
			warnings: [{ kind: 'refused', severity: 'block', message: gate.reason! }],
			original: { originalCl: cl, isOriginal: true, chain: [cl] },
			openedElsewhere: []
		}
	}

	// Locked-binary head-revision check is safety-critical and ALWAYS runs,
	// regardless of changelist size. The fstat is chunked so a large changelist
	// does not overflow the argument list.
	const binaryFiles = describe.entries.filter(e => isLockedBinary(e.type))
	const binaryHeadRevByFile = new Map<string, number>()
	const fstatBatches = chunkByArgLength(binaryFiles.map(e => e.depotFile))
	const fstatResults = await Promise.all(fstatBatches.map(batch =>
		p4.fstat(null, batch, { quiet: true }).catch(err => {
			logger.warn(sanitizeError(`Backout: fstat of binary files failed for CL ${cl}: ${err}`))
			return [] as any[]
		})))
	for (const fstats of fstatResults) {
		for (const rec of fstats as any[]) {
			if (rec.depotFile && rec.headRev !== undefined) {
				binaryHeadRevByFile.set(rec.depotFile, parseInt(rec.headRev, 10))
			}
		}
	}

	const warnings = classifyBackoutSafety(describe, binaryHeadRevByFile)
	const original = await resolveOriginalSubmit(p4, cl, logger)

	// Files opened elsewhere is informational only; above this size it is skipped
	// (the safety-critical binary check above still runs).
	const OPENED_CHECK_LIMIT = 1000
	const openedElsewhere: { depotFile: string, user: string, client: string }[] = []
	if (describe.entries.length <= OPENED_CHECK_LIMIT) {
		try {
			const batches = chunkByArgLength(describe.entries.map(e => e.depotFile))
			const results = await Promise.all(batches.map(batch => p4.opened(null, batch, true)))
			for (const openedRecs of results) {
				for (const rec of openedRecs) {
					if (rec.user) {
						openedElsewhere.push({ depotFile: rec.depotFile, user: rec.user, client: rec.client })
					}
				}
			}
		}
		catch (err) {
			logger.warn(sanitizeError(`Backout: opened-elsewhere check failed for CL ${cl}: ${err}`))
		}
		if (openedElsewhere.length > 0) {
			warnings.push({
				kind: 'opened-elsewhere',
				severity: 'info',
				message: pluralFiles(openedElsewhere.length) + ' currently open in another workspace.'
			})
		}
	}

	return {
		success: true,
		cl,
		stream,
		author: describe.user,
		description: describe.description,
		files: describe.entries.map(e => ({ depotFile: e.depotFile, action: e.action, type: e.type, rev: e.rev })),
		warnings,
		original,
		openedElsewhere,
		swarmURL: p4.swarmURL
	}
}

// --------------------------------------------------------------------------
// Execution — create the [Backout] CL and submit it
// --------------------------------------------------------------------------

export interface BackoutResult {
	success: boolean
	message: string
	backoutCl?: number
}

// Acquire (create or clean) a dedicated commit workspace rooted at the given
// stream. Separate from the node's read client so it never races the tick.
// purpose names the workspace, so each kind of submit gets its own; edgeServer
// puts it on that edge server.
export async function acquireCommitWorkspace(
		p4: PerforceContext, stream: string, botname: string, logger: ContextualLogger,
		purpose = 'BACKOUT', edgeServer?: EdgeServer): Promise<Workspace> {

	const user = (p4.username || 'robomerge').toUpperCase()
	// Hash the full stream path so streams that normalize to the same token
	// (e.g. //d/a-b vs //d/a.b) don't collide on one workspace.
	const streamHash = (stream.split('').reduce((a, b) => { a = ((a << 5) - a) + b.charCodeAt(0); return a & a }, 0) >>> 0).toString(36)
	let workspaceName = [user, process.platform.toUpperCase(), 'ROBOMERGE', botname, purpose,
		stream.replace(/[\/\.\-\s]/g, '_'), streamHash, ...(edgeServer ? [edgeServer.id.toUpperCase()] : [])].join('_').replace(/_+/g, '_')

	const directory = getRootDirectoryForBranch(workspaceName)
	const workspace: Workspace = { name: workspaceName, directory }
	const edgeServerAddress = edgeServer && edgeServer.address

	const existing = await p4.find_workspace_by_name(workspaceName, { includeUnloaded: true, edgeServerAddress })
	if (existing.length > 0) {
		if (existing[0].IsUnloaded) {
			await p4.reloadWorkspace(workspaceName, edgeServerAddress)
		}
		await p4util.cleanWorkspace(logger, p4, botname, workspace, `${stream}/...`, edgeServerAddress)
	}
	else {
		await p4.newGraphBotWorkspace(workspaceName, { Stream: stream }, edgeServer)
	}
	return workspace
}

// Convert an undo changelist's integrated files into plain edit/add/delete
// actions (port of P4VUtils ConvertToEditCommand). Returns false on failure.
async function convertToEdit(
		p4: PerforceContext, workspace: Workspace, cl: number, logger: ContextualLogger): Promise<boolean> {

	const opened = await p4.opened(workspace, cl) as OpenedFileRecord[]
	if (opened.length === 0) {
		logger.error(`Backout: CL ${cl} has no opened files to convert.`)
		return false
	}

	// Abort if anything still needs resolving.
	const toResolve = await p4.listFilesToResolve(workspace, cl)
	if (toResolve.length > 0) {
		logger.error(`Backout: CL ${cl} has ${toResolve.length} file(s) needing resolve; cannot convert to edit.`)
		return false
	}

	// Resolve client->local paths (read-only; batches run concurrently).
	const clientToLocal = new Map<string, string>()
	const whereResults = await Promise.all(
		chunkByArgLength(opened.map(o => o.clientFile)).map(batch => p4.where(workspace, batch) as Promise<any[]>))
	for (const where of whereResults) {
		for (const w of where) {
			if (w.clientFile && w.path) {
				clientToLocal.set(w.clientFile, w.path)
			}
		}
	}

	const part = partitionForConvertToEdit(opened)
	if (part.unknown.length > 0) {
		logger.error(`Backout: CL ${cl} has files with unknown actions; cannot convert to edit: ` +
			part.unknown.map(u => `${u.action} ${u.depotFile}`).join(', '))
		return false
	}
	// Validate move pairs up front so we abort before opening anything.
	for (const o of part.moveAdds) {
		if (!o.movedFile) {
			logger.error(`Backout: move/add ${o.depotFile} has no paired movedFile; cannot convert.`)
			return false
		}
	}

	// Revert (keep workspace files) so we can re-open without integration credit.
	await p4.revert(workspace, cl, ['-k'])

	// Prep before re-opening, all independent so run together: sync files resolved
	// against a rev they were not synced to, and clear the read-only flag from adds.
	const notSynced = opened.filter(o => o.haveRev !== o.rev && o.action !== 'branch' && o.action !== 'add')
	await Promise.all([
		...notSynced.map(o => p4.sync(workspace, `${o.depotFile}#${o.rev}`, { opts: ['-k'] })),
		...part.adds.map(o => {
			const local = clientToLocal.get(o.clientFile)
			return local ? fs.chmod(local, 0o644).catch(() => { /* best effort */ }) : Promise.resolve()
		})
	])

	// Re-open everything concurrently: deletes, adds, edits, and moves.
	const reopenOps: Promise<unknown>[] = []
	for (const batch of chunkByArgLength(part.deletes.map(o => o.depotFile))) {
		reopenOps.push(p4.delete(workspace, cl, batch, true))
	}
	for (const batch of chunkByArgLength(part.adds.map(o => clientToLocal.get(o.clientFile) || o.depotFile))) {
		reopenOps.push(p4.add(workspace, cl, batch))
	}
	for (const batch of chunkByArgLength(part.edits.map(o => o.depotFile))) {
		reopenOps.push(p4.edit(workspace, cl, batch, [], true))
	}
	for (const o of part.moveAdds) {
		// Open the source (paired) file for edit -k, then move -k to the target.
		const localTarget = clientToLocal.get(o.clientFile) || o.depotFile
		reopenOps.push(
			p4.edit(workspace, cl, o.movedFile!, ['-k'], true)
				.then(() => p4.move(workspace, cl, o.movedFile!, localTarget, ['-k'], true)))
	}
	await Promise.all(reopenOps)

	// Restore filetypes that changed during re-open.
	const reopened = await p4.opened(workspace, cl) as OpenedFileRecord[]
	if (reopened.length !== opened.length) {
		logger.error(`Backout: CL ${cl} reopened ${reopened.length} file(s) but expected ${opened.length}; aborting.`)
		return false
	}
	const reopenedByDepot = new Map(reopened.map(r => [r.depotFile, r]))
	await Promise.all(opened.map(o => {
		const r = reopenedByDepot.get(o.depotFile)
		if (r && r.type !== o.type) {
			return p4.run(workspace, 'reopen', cl, [o.depotFile], ['-t', o.type])
		}
		return null
	}))

	return true
}

// Perform the backout: create the [Backout] CL, undo the target CL into it,
// convert to edit, and submit. requester is the user who triggered the backout
// (recorded via #fyi); the backout itself is attributed to the original author.
export async function performBackout(
		p4: PerforceContext, botname: string, targetCl: number, requester: string,
		logger: ContextualLogger, authorize: BackoutPolicy,
		verified?: BackoutVerification): Promise<BackoutResult> {

	// A caller that already verified (to check the warnings were acknowledged) passes its
	// result in, so a large changelist is not described and fstat-ed twice.
	const verification = verified || await verifyBackout(p4, targetCl, logger, authorize)
	if (!verification.success) {
		return { success: false, message: verification.message || `Cannot backout CL ${targetCl}` }
	}
	if (hasBlockingWarning(verification.warnings)) {
		const blocks = verification.warnings.filter(w => w.severity === 'block').map(w => w.message).join(' ')
		return { success: false, message: `Backout blocked: ${blocks}` }
	}
	if (!verification.stream) {
		return { success: false, message: `Could not determine the stream for CL ${targetCl}.` }
	}

	const stream = verification.stream
	const originalFileCount = verification.files.length
	const depotFiles = verification.files.map(f => f.depotFile)

	let workspace: Workspace
	try {
		workspace = await acquireCommitWorkspace(p4, stream, botname, logger)
	}
	catch (err) {
		return { success: false, message: `Could not prepare a workspace for the backout: ${err}` }
	}

	const description = generateBackoutDescription(targetCl, verification.description || '', verification.author || '', requester)

	let newCl: number
	try {
		newCl = await p4.new_cl(workspace, description)
	}
	catch (err) {
		return { success: false, message: `Could not create the backout changelist: ${err}` }
	}

	const cleanup = async () => {
		// Revert and delete are attempted independently so a revert failure
		// still lets us delete the empty CL. Both wrappers tolerate an
		// already-gone CL ('Change N unknown'), so this is safe to re-run.
		try {
			await p4.revert(workspace, newCl, [])
		}
		catch (err) {
			logger.warn(sanitizeError(`Backout: revert of CL ${newCl} during cleanup failed: ${err}`))
		}
		try {
			await p4.deleteCl(workspace, newCl)
		}
		catch (err) {
			logger.warn(sanitizeError(`Backout: delete of CL ${newCl} during cleanup failed: ${err}`))
		}
	}

	try {
		// Sync the affected files to head so undo + convert-to-edit operate on
		// present local files (sync takes many files; batches run concurrently).
		await Promise.all(chunkByArgLength(depotFiles)
			.map(batch => p4.sync(workspace, batch, { okToFail: true })))
		// Undo the target CL. 'p4 undo' takes a SINGLE file[revRange], so this is
		// one wildcard call scoped to the stream: '@=targetCl' selects exactly the
		// revisions submitted in that change (other files have none and are skipped).
		await p4.undo(workspace, newCl, `${stream}/...@=${targetCl}`, { okToFail: true })

		// P4VUtils safety check: undo must open the same number of files, else an
		// exclusive checkout (or similar) blocked it.
		const openedAfterUndo = await p4.opened(workspace, newCl) as OpenedFileRecord[]
		if (openedAfterUndo.length !== originalFileCount) {
			await cleanup()
			return {
				success: false,
				message: `Undo of CL ${targetCl} opened ${openedAfterUndo.length} of ${pluralFiles(originalFileCount)} ` +
					`(likely an exclusive checkout). Backout aborted.`
			}
		}

		if (!await convertToEdit(p4, workspace, newCl, logger)) {
			await cleanup()
			return { success: false, message: `Could not convert the backout of CL ${targetCl} to plain edits. Backout aborted.` }
		}

		const submitResult = await p4.submit(workspace, newCl)
		if (typeof submitResult === 'number' && submitResult > 0) {
			// Re-own the submitted CL to the original author (matches how robomerge
			// owns every change it makes; see edgebot performMerge). Non-fatal --
			// the #ROBOMERGE-AUTHOR tag still records the intended author.
			const author = verification.author
			if (author && author !== 'robomerge') {
				try {
					await p4.editOwner(workspace, submitResult, author, { changeSubmitted: true })
				}
				catch (err) {
					logger.warn(sanitizeError(`Backout: could not set owner of CL ${submitResult} to ${author}: ${err}`))
				}
			}
			logger.info(`Backout of CL ${targetCl} requested by ${requester}, submitted as CL ${submitResult}, attributed to ${author}`)
			return { success: true, message: `Backout of CL ${targetCl} submitted as CL ${submitResult}.`, backoutCl: submitResult }
		}

		// submit() returns 0 for transient/no-op cases (out-of-date, merges
		// pending, nothing to submit) where a retry is expected; a string is a
		// hard failure (lock failed, validation trigger). Either way roll back.
		await cleanup()
		if (submitResult === 0) {
			return { success: false, message: `The backout of CL ${targetCl} could not be submitted, ` +
				`possibly due to a concurrent change on the stream. Please try again.` }
		}
		return { success: false, message: `Submit of the backout failed: ${submitResult}. Backout aborted.` }
	}
	catch (err) {
		if (isExecP4Error(err)) {
			logger.error(sanitizeError(`Backout of CL ${targetCl} failed: ${err[0]}`))
		}
		else {
			logger.error(sanitizeError(`Backout of CL ${targetCl} failed: ${err}`))
		}
		await cleanup()
		return { success: false, message: `Backout of CL ${targetCl} failed and was rolled back.` }
	}
}
