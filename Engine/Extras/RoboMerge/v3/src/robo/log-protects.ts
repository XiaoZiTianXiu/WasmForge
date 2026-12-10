// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Layer 2 of log redaction: may the viewer's own Perforce account see this path?
//
// A viewer is held to the protections table of their own Perforce account. One with no
// account on the path's server is held to the stand-in Perforce users and groups for that
// server (p4Protections in ldap.cfg.json) of the groups they are actually in, and sees a path
// if any of those can. A stand-in is never reached through a shared tag, and one server's
// stand-in is never tried on another. No account and no stand-in hides the path, as does any
// failure to find out.

import { ContextualLogger, sanitizeError } from '../common/logger'
import { PerforceContext } from '../common/perforce'
import { PathGate } from './log-redact'

export interface ProtectionSource {
	// The Perforce user this identity maps to, null when it has none. Rejects when that
	// could not be determined.
	userFor(serverID: string | undefined, who: string): Promise<string | null>
	// Highest access the user has anywhere under the path ('none', 'list', 'read', ...),
	// null when it could not be read.
	level(serverID: string | undefined, user: string, path: string): Promise<string | null>
	// Whether the Perforce group exists. Rejects when that could not be determined.
	groupExists(serverID: string | undefined, group: string): Promise<boolean>
	// Same as level, for a group.
	groupLevel(serverID: string | undefined, group: string, path: string): Promise<string | null>
	// Tells the operator something is wrong with the configured accounts. Never given a
	// viewer or a path.
	report?(serverID: string | undefined, problem: string): void
}

const USER_CACHE_MS = 5 * 60 * 1000
const LEVEL_CACHE_MS = 2 * 60 * 1000
// A failed lookup is remembered briefly so a poll does not retry it for every path.
const FAILURE_CACHE_MS = 30 * 1000
const MAX_CACHE_ENTRIES = 5000
const CALL_TIMEOUT_MS = 10 * 1000
// Mapping an email lists every user on the server the first time, which can be slow.
const EMAIL_LOOKUP_TIMEOUT_MS = 60 * 1000

class TtlCache<V> {
	private entries = new Map<string, { expires: number, value: Promise<V> }>()

	constructor(private ttlMs: number) {}

	get(key: string): Promise<V> | undefined {
		const hit = this.entries.get(key)
		if (hit && Date.now() < hit.expires) {
			return hit.value
		}
		this.entries.delete(key)
		return undefined
	}

	set(key: string, value: Promise<V>, ttlMs = this.ttlMs) {
		if (this.entries.size >= MAX_CACHE_ENTRIES && !this.entries.has(key)) {
			this.entries.delete(this.entries.keys().next().value!)
		}
		this.entries.set(key, { expires: Date.now() + ttlMs, value })
	}

	// Records a failure for a short time, unless the entry has since been replaced.
	setIfCurrent(key: string, value: Promise<V>, ttlMs: number) {
		if (this.entries.get(key)?.value === value) {
			this.entries.set(key, { expires: Date.now() + ttlMs, value })
		}
	}

	clear() {
		this.entries.clear()
	}
}

const personaCache = new TtlCache<string | null>(USER_CACHE_MS)
const levelCache = new TtlCache<string | null>(LEVEL_CACHE_MS)

export function clearProtectionCaches() {
	personaCache.clear()
	levelCache.clear()
}

// A timed-out call's p4 process finishes in the background.
async function withTimeout<V>(call: () => Promise<V>, timeoutMs = CALL_TIMEOUT_MS): Promise<V> {
	let timer: NodeJS.Timeout | undefined
	try {
		return await Promise.race([
			call(),
			new Promise<V>((_resolve, reject) => {
				timer = setTimeout(() => reject(new Error('Perforce call timed out')), timeoutMs)
			})
		])
	}
	finally {
		clearTimeout(timer!)
	}
}

function serverKey(serverID: string | undefined) {
	return serverID || 'default'
}

export function createPathGate(
		source: ProtectionSource, who: string, defaultAccounts = new Map<string, string[]>()): PathGate {

	const personaFor = (serverID: string | undefined, name = who): Promise<string | null> => {
		const key = `${serverKey(serverID)}\nuser:${name}`
		let hit = personaCache.get(key)
		if (!hit) {
			const lookup = withTimeout(() => source.userFor(serverID, name), name.includes('@') ? EMAIL_LOOKUP_TIMEOUT_MS : CALL_TIMEOUT_MS)
			hit = lookup
			personaCache.set(key, lookup)
			lookup.catch(() => personaCache.setIfCurrent(key, lookup, FAILURE_CACHE_MS))
		}
		return hit
	}

	const groupFor = (serverID: string | undefined, group: string): Promise<string | null> => {
		const key = `${serverKey(serverID)}\ngroup:${group}`
		let hit = personaCache.get(key)
		if (!hit) {
			const lookup = withTimeout(() => source.groupExists(serverID, group)).then(exists => exists ? group : null)
			hit = lookup
			personaCache.set(key, lookup)
			lookup.catch(() => personaCache.setIfCurrent(key, lookup, FAILURE_CACHE_MS))
		}
		return hit
	}

	// A stand-in that does not exist on the server, or cannot be checked, is skipped: protects
	// would judge a name it does not know by the `user *` or `group *` lines alone.
	// Candidates are "user:<name>" or "group:<name>".
	const defaultsFor = async (serverID: string | undefined): Promise<string[]> => {
		const found: string[] = []
		for (const entry of defaultAccounts.get(serverKey(serverID)) || []) {
			const split = entry.indexOf(':')
			const kind = entry.slice(0, split), name = entry.slice(split + 1)
			if (split <= 0 || !name || (kind !== 'user' && kind !== 'group')) {
				continue
			}
			try {
				const resolved = kind === 'user' ? await personaFor(serverID, name) : await groupFor(serverID, name)
				if (resolved === null) {
					source.report?.(serverID, kind === 'group'
						? 'a stand-in group for log viewers does not exist or has no members'
						: 'a stand-in user for log viewers does not exist')
				}
				else if (!found.includes(`${kind}:${resolved}`)) {
					found.push(`${kind}:${resolved}`)
				}
			}
			catch {
				source.report?.(serverID, `could not look up a stand-in ${kind} for log viewers`)
			}
		}
		return found
	}

	const canSee = async (serverID: string | undefined, candidate: string, path: string): Promise<boolean> => {
		// Exact case: protections on a case-sensitive server can treat //A/x and //a/x differently.
		const key = `${serverKey(serverID)}\n${candidate}\n${path}`
		let hit = levelCache.get(key)
		if (!hit) {
			const name = candidate.slice(candidate.indexOf(':') + 1)
			const lookup = withTimeout(() => candidate.startsWith('group:')
				? source.groupLevel(serverID, name, path)
				: source.level(serverID, name, path)).catch(() => null)
			hit = lookup
			levelCache.set(key, lookup)
			lookup.then(level => { if (level === null) levelCache.setIfCurrent(key, lookup, FAILURE_CACHE_MS) })
		}
		const level = (((await hit) || '')).trim().toLowerCase()
		return level !== '' && level !== 'none'
	}

	return async (serverID, path) => {
		let candidates: string[]
		try {
			const own = await personaFor(serverID)
			candidates = own !== null ? [`user:${own}`] : await defaultsFor(serverID)
		}
		catch {
			return false
		}
		for (const candidate of candidates) {
			if (await canSee(serverID, candidate, path)) {
				return true
			}
		}
		return false
	}
}

const REPORT_EVERY_MS = 5 * 60 * 1000
const lastReport = new Map<string, number>()

export function perforceProtectionSource(logger: ContextualLogger): ProtectionSource {
	// One line per server and problem every few minutes, not one per path.
	const report = (serverID: string | undefined, problem: string) => {
		const key = `${serverKey(serverID)}\n${problem}`
		const now = Date.now()
		if (now - (lastReport.get(key) || 0) < REPORT_EVERY_MS) {
			return
		}
		lastReport.set(key, now)
		logger.warn(sanitizeError(`Log viewer access check on Perforce server '${serverKey(serverID)}': ${problem}`))
	}
	return {
		report,
		async userFor(serverID, who) {
			const p4 = PerforceContext.getServerContext(logger, serverID)
			let user = who
			if (user.includes('@')) {
				const resolved = await p4.getUserByEmail(user)
				if (resolved === undefined) {
					throw new Error('Could not map the email to a Perforce user')
				}
				if (resolved === null) {
					return null
				}
				user = resolved
			}
			// protects accepts a name that is not a user, and a wildcard in it would match
			// someone else, so require the record to be the name asked for.
			const record = await p4.getUserStrict(user, 0)
			if (!record || typeof record.User !== 'string' || record.User.toLowerCase() !== user.toLowerCase()) {
				return null
			}
			return record.User
		},

		async level(serverID, user, path) {
			let level: string | null = null
			try {
				level = await PerforceContext.getServerContext(logger, serverID).maxProtectionLevel(user, path, 0)
			}
			catch {
			}
			if (level === null) {
				report(serverID, 'could not check protections')
			}
			return level
		},

		async groupExists(serverID, group) {
			return PerforceContext.getServerContext(logger, serverID).groupExists(group, 0)
		},

		async groupLevel(serverID, group, path) {
			const level = await PerforceContext.getServerContext(logger, serverID).maxGroupProtectionLevel(group, path, 0)
			if (level === null) {
				report(serverID, 'could not check group protections')
			}
			return level
		}
	}
}
