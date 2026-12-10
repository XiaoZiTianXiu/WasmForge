// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// How a changelist description names the change it was merged from. Robomerge's own tag is
// built in; every other merge tool's tag comes from the sourceTags arg, so following a new one
// needs no code change. Used by trackchange (destination search, source chain) and backout
// (origin walk, and stripping a source out of a carried description).

import { ContextualLogger, sanitizeError } from '../common/logger'
import { RoboArgs } from './roboargs'

const sourceTagsLogger = new ContextualLogger('SourceTags')

export interface SourceTagDefinition {
	// Line prefix introducing the tag. A trailing ':' is optional when matching, since
	// robomerge's own parser accepts the tag without it.
	name: string
	// Regex capturing one CL number. Applied to the rest of the tag's line, as many times as
	// it matches, so a tag naming several CLs yields them all in written order.
	cls: string
	// Whether several CLs on one line are hops back to the original rather than independent
	// sources. Only a chain can be walked as lineage: '#p4v-cherrypick 1, 2' names two peers.
	chain?: boolean
	// Whether a merge under this tag propagates onward, so backing out the original also
	// removes the change from here. Drives backout's "back out the original instead" advice.
	// A cherry-pick is a one-off and must not claim this.
	propagates?: boolean
}

// '#ROBOMERGE-SOURCE: CL <original> in <path> via CL <hop> via CL <hop>'. The path carries
// digits of its own, so only numbers introduced by 'CL' count.
const ROBOMERGE_SOURCE_TAG: SourceTagDefinition = {
	name: '#ROBOMERGE-SOURCE:',
	cls: '\\bCL[ \\t]+(\\d+)',
	chain: true,
	propagates: true
}

// Default of the sourceTags arg (robo.ts). Shared so the arg, the tests and this module cannot
// drift. Each `cls` is anchored to where its tool writes the number, since anything looser
// reads a date or a path component as a CL.
export const DEFAULT_SOURCE_TAGS: SourceTagDefinition[] = [
	{name: 'Merge-CL:', cls: '^[ \\t]*(\\d+)', propagates: true},
	{name: '#p4v-cherrypick', cls: '(?:^|,)[ \\t]*(\\d+)'},		// '#p4v-cherrypick 1, 2' names both
	{name: '#ushell-cherrypick', cls: 'of[ \\t]+(\\d+)'}		// trailing 'by <user>' can hold digits
]

interface CompiledSourceTag {
	name: string
	line: RegExp
	cls: RegExp
	chain: boolean
	propagates: boolean
}

function escapeRegex(s: string) {
	return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
}

// Capture groups in a pattern, without matching anything: an alternation with an empty branch
// always matches. Returns -1 if it does not, which a trailing backslash can cause.
function captureGroupCount(pattern: string) {
	const empty = new RegExp(`${pattern}|`).exec('')
	return empty ? empty.length - 1 : -1
}

// A bad definition is dropped with a warning rather than taken as fatal.
function compileTag(def: SourceTagDefinition): CompiledSourceTag | null {
	const describe = `source tag ${JSON.stringify(def)}`
	const drop = (why: string) => {
		sourceTagsLogger.warn(sanitizeError(`Ignoring ${describe}: ${why}`))
		return null
	}
	if (!def || typeof def.name !== 'string' || typeof def.cls !== 'string' || !def.name || !def.cls) {
		return drop(`needs a 'name' and a 'cls'`)
	}
	try {
		if (captureGroupCount(def.cls) < 1) {
			return drop(`'cls' needs a capture group for the CL number`)
		}
		// A trailing ':' is optional in the text, matching targets.ts. The word boundary keeps a
		// name off a longer word: 'Merge-CL' must not claim a line reading 'Merge-CLs 1 and 2'.
		const stem = def.name.endsWith(':') ? def.name.slice(0, -1) : def.name
		return {
			name: def.name,
			// Group 1 is the line after the tag: a tag name can hold digits of its own.
			line: new RegExp(`^[ \\t]*${escapeRegex(stem)}(?!\\w)[ \\t]*:?([^\\n]*)`, 'gim'),
			cls: new RegExp(def.cls, 'gi'),
			chain: !!def.chain,
			propagates: !!def.propagates
		}
	}
	catch (err) {
		return drop(`${err}`)
	}
}

function configuredTags(): SourceTagDefinition[] {
	const raw = RoboArgs.sourceTags
	if (!raw) {
		return DEFAULT_SOURCE_TAGS
	}
	try {
		const parsed = JSON.parse(raw)
		if (!Array.isArray(parsed)) {
			throw new Error('expected a JSON array of {name, cls}')
		}
		return parsed
	}
	catch (err) {
		sourceTagsLogger.warn(sanitizeError(`Ignoring configured source tags: ${err}`))
		return DEFAULT_SOURCE_TAGS
	}
}

let compiledTags: CompiledSourceTag[] | null = null

// Robomerge's tag first: a description can carry a tag from an earlier merge as well, and
// robomerge's own accounting is the one to trust.
function tags() {
	if (!compiledTags) {
		compiledTags = [ROBOMERGE_SOURCE_TAG, ...configuredTags()]
			.map(compileTag)
			.filter((t): t is CompiledSourceTag => t !== null)
	}
	return compiledTags
}

// Re-read the configured tags. Only needed by tests; the service reads config once at boot.
export function resetSourceTags() {
	compiledTags = null
}

// CLs this tag names, in written order. matchAll copies the regex, so the cached compiled
// objects are never left with a stale lastIndex.
function clsForTag(tag: CompiledSourceTag, description: string): number[] {
	const found: number[] = []
	for (const line of description.matchAll(tag.line)) {
		for (const match of line[1].matchAll(tag.cls)) {
			if (match[0].length === 0) {
				continue	// a zero-width match captured nothing that is really there
			}
			// First group that actually held digits: an alternation or an optional prefix puts
			// a non-numeric group ahead of the number.
			const digits = match.slice(1).find(g => g !== undefined && /^\d+$/.test(g))
			const cl = parseInt(digits || '', 10)
			if (cl > 0 && !found.includes(cl)) {
				found.push(cl)
			}
		}
	}
	return found
}

// The CLs of the first tag the description carries, in the order that tag writes them: for
// robomerge the original submit first and the immediate parent last. One tag only -- a
// description that carries a second tag from an earlier merge would otherwise invent hops
// between two unrelated chains.
export function sourceChainCLs(description: string): number[] {
	for (const tag of tags()) {
		const cls = clsForTag(tag, description)
		if (cls.length > 0) {
			// Independent sources are not lineage: take the first rather than report one as
			// the parent of the next.
			return tag.chain ? cls : cls.slice(0, 1)
		}
	}
	return []
}

// The original submit, per the first tag whose merges propagate onward. Backing that CL out
// also removes the change from here, which is what makes it worth recommending; a cherry-pick
// is a one-off, so it is not an answer to "where should I back this out instead".
export function originCL(description: string): number | undefined {
	for (const tag of tags()) {
		if (tag.propagates) {
			const cls = clsForTag(tag, description)
			if (cls.length > 0) {
				return cls[0]
			}
		}
	}
	return undefined
}

// Whether the description names `cl` as a source under any tag. Any hop of a via chain counts:
// the change did come from that CL, just not directly.
export function isMergeOf(description: string, cl: number) {
	// A tag match needs these digits present, so this is exact, and it skips the parse for
	// the overwhelming majority of candidates in trackchange's search.
	return description.includes(String(cl))
		&& tags().some(tag => clsForTag(tag, description).includes(cl))
}

// The source tag the description carries, or null. Prefers a tag that actually named a CL, so
// this agrees with what sourceChainCLs and originCL resolved.
export function findSourceTag(description: string): string | null {
	let lineOnly: string | null = null
	for (const tag of tags()) {
		if (description.match(tag.line)) {
			if (clsForTag(tag, description).length > 0) {
				return tag.name
			}
			lineOnly = lineOnly || tag.name
		}
	}
	return lineOnly
}

// Whether a line is a source attribution, so a backout can drop it rather than carry it in and
// name the backed-out change's source as its own. Driven by the same regexes as the parsing.
export function isSourceTagLine(line: string) {
	return tags().some(tag => line.match(tag.line) !== null)
}
