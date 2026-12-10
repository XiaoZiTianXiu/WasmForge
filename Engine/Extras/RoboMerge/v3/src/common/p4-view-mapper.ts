// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Maps source depot paths to target depot paths using a Perforce branch View,
// for cross-server transfers where p4 integrate -b cannot be used.
//
// The branchspec lives on the target server. Perforce will not let a View be
// created with a depot that does not exist on that server, so the source
// server's depot name often cannot appear literally on the source side; the
// author substitutes a real target-server depot as a placeholder. We therefore
// treat the depot component of the source side as a wildcard when matching.
//
// Reverse branchspecs are not supported: left is always source, right is target.

interface Rule {
	exclude: boolean
	sourceRegex: RegExp
	// undefined for exclude rules (no target needed)
	render?: (captures: RegExpExecArray) => string
}

export interface ViewMapResult {
	included: boolean
	targetPath?: string
}

// escape a single character for use as a regex literal
function escapeRegexChar(c: string): string {
	return c.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
}

// pull one (optionally double-quoted) path token off the front of s,
// returning [path, remainder]
function takePath(s: string): [string, string] {
	if (s[0] === '"') {
		const end = s.indexOf('"', 1)
		if (end < 0) {
			throw new Error(`Unterminated quote in view path: ${s}`)
		}
		return [s.slice(1, end), s.slice(end + 1)]
	}
	const m = s.match(/^(\S+)(.*)$/)
	if (!m) {
		return ['', s]
	}
	return [m[1], m[2]]
}

function parseViewLine(rawLine: string): { exclude: boolean, left: string, right: string } {
	let line = rawLine.trim()

	let marker = ''
	if (line[0] === '-' || line[0] === '+' || line[0] === '&') {
		marker = line[0]
		line = line.slice(1)
	}
	if (marker === '+' || marker === '&') {
		throw new Error(`Overlay/ditto mappings (+/&) are not supported for transfer: ${rawLine}`)
	}

	const [left, rest] = takePath(line)
	const [right, remainder] = takePath(rest.trim())
	if (!left || !right || remainder.trim().length > 0) {
		throw new Error(`Could not parse view line into two paths: ${rawLine}`)
	}

	return { exclude: marker === '-', left, right }
}

// Compile the source side of a mapping into a matching regex. The depot
// component (first segment after //) becomes a non-capturing [^/]* so it does
// not shift the positional numbering of the real wildcards. '...' captures
// across slashes, '*' captures within a path segment.
function compileSource(path: string): { regex: RegExp, wildcardCount: number } {
	if (!path.startsWith('//')) {
		throw new Error(`View path must start with //: ${path}`)
	}
	const afterSlashes = path.slice(2)
	const firstSlash = afterSlashes.indexOf('/')
	if (firstSlash < 0) {
		throw new Error(`View path has no depot/path separator: ${path}`)
	}
	const rest = afterSlashes.slice(firstSlash) // includes leading '/'

	let regex = '^//[^/]*' // // followed by wildcarded depot
	let wildcardCount = 0
	let i = 0
	while (i < rest.length) {
		if (rest.startsWith('...', i)) {
			regex += '(.*)'
			wildcardCount++
			i += 3
		}
		else if (rest[i] === '*') {
			regex += '([^/]*)'
			wildcardCount++
			i += 1
		}
		else {
			regex += escapeRegexChar(rest[i])
			i += 1
		}
	}
	regex += '$'
	return { regex: new RegExp(regex), wildcardCount }
}

// Compile the target side into a renderer. A bare '...'/'*' consumes the next
// source capture in order; '%%n' references source capture n (1-based).
// captures is the RegExpExecArray from the source regex, so captures[n] is the
// nth wildcard (captures[0] is the full match).
function compileTarget(path: string, sourceWildcardCount: number): (captures: RegExpExecArray) => string {
	type Op = { lit: string } | { cap: number }
	const ops: Op[] = []
	let cursor = 1 // next sequential source capture
	let litBuf = ''
	const flush = () => {
		if (litBuf.length > 0) {
			ops.push({ lit: litBuf })
			litBuf = ''
		}
	}

	let i = 0
	while (i < path.length) {
		const positional = path.startsWith('%%', i) ? path.slice(i).match(/^%%(\d+)/) : null
		if (positional) {
			const n = parseInt(positional[1])
			if (n < 1 || n > sourceWildcardCount) {
				throw new Error(`Positional %%${n} out of range in target path: ${path}`)
			}
			flush()
			ops.push({ cap: n })
			i += positional[0].length
		}
		else if (path.startsWith('...', i)) {
			if (cursor > sourceWildcardCount) {
				throw new Error(`More target wildcards than source captures in: ${path}`)
			}
			flush()
			ops.push({ cap: cursor++ })
			i += 3
		}
		else if (path[i] === '*') {
			if (cursor > sourceWildcardCount) {
				throw new Error(`More target wildcards than source captures in: ${path}`)
			}
			flush()
			ops.push({ cap: cursor++ })
			i += 1
		}
		else {
			litBuf += path[i]
			i += 1
		}
	}
	flush()

	return (captures: RegExpExecArray) =>
		ops.map(op => 'lit' in op ? op.lit : (captures[op.cap] ?? '')).join('')
}

export class P4ViewMapper {
	constructor(private readonly rules: Rule[]) {}

	// Evaluate a source depot path against the view. Last matching line wins.
	map(depotPath: string): ViewMapResult {
		let included = false
		let winner: Rule | null = null
		let winnerCaptures: RegExpExecArray | null = null

		for (const rule of this.rules) {
			const m = rule.sourceRegex.exec(depotPath)
			if (m) {
				included = !rule.exclude
				winner = rule
				winnerCaptures = m
			}
		}

		if (!included || !winner || !winner.render || !winnerCaptures) {
			return { included: false }
		}
		return { included: true, targetPath: winner.render(winnerCaptures) }
	}
}

// Build a mapper from raw branch View lines (each "LEFT RIGHT"). Throws on
// overlay/ditto markup or malformed mappings so callers can fail the transfer
// with a clear message rather than guess.
export function buildViewMapper(viewLines: string[]): P4ViewMapper {
	const rules: Rule[] = viewLines.map(line => {
		const { exclude, left, right } = parseViewLine(line)
		const { regex, wildcardCount } = compileSource(left)
		return {
			exclude,
			sourceRegex: regex,
			render: exclude ? undefined : compileTarget(right, wildcardCount)
		}
	})
	return new P4ViewMapper(rules)
}
