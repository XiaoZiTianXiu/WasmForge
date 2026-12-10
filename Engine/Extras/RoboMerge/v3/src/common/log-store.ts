// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// In-memory structured log history, kept per bot so that access to a bot's logs
// can follow access to the bot. Entries come from the Console transport 'logged'
// hook in logger.ts, so a buffer holds exactly what stdout saw.
//
// An entry with no `bot` field goes to the "server" ring (startup, web server,
// mailer, anything not tied to a bot). Anything that forgets to carry a bot field
// therefore lands in the restricted ring rather than a bot's.

export interface LogFields {
	bot?: string
	node?: string
	edge?: string
}

export interface LogEntry extends LogFields {
	seq: number
	time: number
	level: string
	levelRank: number
	context: string
	message: string
}

export type NewLogEntry = Omit<LogEntry, 'seq' | 'time'> & { time?: number }

export interface LogQuery {
	// Lower-cased bot name, or null for the server ring.
	bot: string | null
	node?: string
	edge?: string
	// Entries with a levelRank above this are dropped (error=0 ... silly=6).
	maxLevelRank?: number
	// When set, only entries with exactly one of these level ranks are kept.
	levelRanks?: ReadonlySet<number>
	sinceSeq?: number
	limit?: number
}

export interface LogQueryResult {
	entries: LogEntry[]
	// Cursor to pass as sinceSeq on the next poll.
	nextSince: number
	// Without a cursor: older matching entries were left out by `limit`. With a cursor:
	// newer matching entries are waiting after nextSince.
	more: boolean
	// With a cursor: lines after it were pushed out of the buffer before they were read.
	gap: boolean
}

export const MAX_ENTRY_CHARS = 8192
export const DEFAULT_RING_ENTRIES = 3000
export const DEFAULT_RING_CHARS = 1_500_000
export const DEFAULT_QUERY_LIMIT = 500
export const MAX_QUERY_LIMIT = 500

// A P4 Error message ends with the form or password that was piped to p4 on stdin.
// Cut it at its first appearance, before the entry is stored or capped.
export function scrubStdin(message: string): string {
	const stdin = message.indexOf('\nSTDIN:\n')
	return stdin >= 0 ? message.slice(0, stdin) + '\nSTDIN: [hidden]' : message
}

export function capEntryMessage(message: string): string {
	if (message.length <= MAX_ENTRY_CHARS) {
		return message
	}
	const head = Math.floor(MAX_ENTRY_CHARS * 0.75)
	// Room for the marker, so a capped message fits and is never cut again (the bot process caps
	// before forwarding, and the watchdog's store caps what it adds).
	const tailChars = MAX_ENTRY_CHARS - head - 64
	// Keep whole lines at the end: a tail that starts mid-path would hide that
	// it is a path from the redactor.
	const lineBreak = message.indexOf('\n', message.length - tailChars)
	const tail = lineBreak >= 0 ? message.substring(lineBreak) : ''
	const capped = message.substring(0, head) +
		`\n... (${message.length - head - tail.length} chars omitted) ...` +
		(tail || '\n')
	// Substrings and concatenations keep the whole original string alive; copy into a flat one.
	return Buffer.from(capped, 'utf8').toString('utf8')
}

// What the store keeps of a message: stdin hidden, length capped. Safe to apply twice.
export function cleanEntryMessage(message: string): string {
	const cleaned = capEntryMessage(scrubStdin(message.startsWith('-> Writing to p4 stdin:') ? '-> Writing to p4 stdin: [hidden]' : message))
	// a slice can keep the whole original (stdin included) in memory
	return cleaned !== message ? Buffer.from(cleaned, 'utf8').toString('utf8') : cleaned
}

class Ring {
	private entries: LogEntry[] = []
	private start = 0
	private chars = 0
	// Seq of the newest entry pushed out of this ring, 0 if none has been.
	evictedSeq = 0

	constructor(private readonly maxEntries: number, private readonly maxChars: number) {}

	get length() {
		return this.entries.length - this.start
	}

	push(entry: LogEntry) {
		this.entries.push(entry)
		this.chars += entry.message.length
		while (this.length > this.maxEntries || (this.chars > this.maxChars && this.length > 1)) {
			this.chars -= this.entries[this.start].message.length
			this.evictedSeq = this.entries[this.start].seq
			// release the reference now; the array is compacted below
			this.entries[this.start] = undefined as any
			++this.start
		}
		if (this.start > 1024 && this.start * 2 > this.entries.length) {
			this.entries = this.entries.slice(this.start)
			this.start = 0
		}
	}

	at(index: number): LogEntry {
		return this.entries[this.start + index]
	}

	// Index of the first entry logged after seq. Seqs only grow within a ring.
	firstAfter(seq: number): number {
		let lo = 0, hi = this.length
		while (lo < hi) {
			const mid = (lo + hi) >>> 1
			if (this.at(mid).seq <= seq) {
				lo = mid + 1
			}
			else {
				hi = mid
			}
		}
		return lo
	}
}

export class LogStore {
	// Changes whenever the process restarts, so a client holding a cursor from an
	// earlier run can tell that its sequence numbers no longer mean anything.
	readonly epoch = Date.now()

	private seq = 0
	private readonly serverRing: Ring
	private readonly botRings = new Map<string, Ring>()

	constructor(
		private readonly ringEntries = DEFAULT_RING_ENTRIES,
		private readonly ringChars = DEFAULT_RING_CHARS) {
		this.serverRing = new Ring(ringEntries, ringChars)
	}

	get lastSeq() {
		return this.seq
	}

	add(raw: NewLogEntry) {
		const entry: LogEntry = {
			...raw,
			seq: ++this.seq,
			time: raw.time ?? Date.now(),
			message: cleanEntryMessage(raw.message),
		}

		if (!entry.bot) {
			this.serverRing.push(entry)
			return
		}

		const key = entry.bot.toLowerCase()
		let ring = this.botRings.get(key)
		if (!ring) {
			ring = new Ring(this.ringEntries, this.ringChars)
			this.botRings.set(key, ring)
		}
		ring.push(entry)
	}

	// Lower-cased names of bots that have logged anything.
	botKeys(): string[] {
		return [...this.botRings.keys()]
	}

	query(q: LogQuery): LogQueryResult {
		return this.queryMany([q.bot], q)
	}

	// Several rings read as one, in the order the lines were logged (null is the server ring).
	queryMany(bots: (string | null)[], q: Omit<LogQuery, 'bot'>): LogQueryResult {
		const limit = Math.max(1, Math.min(q.limit ?? DEFAULT_QUERY_LIMIT, MAX_QUERY_LIMIT))
		const maxRank = q.maxLevelRank ?? Number.MAX_SAFE_INTEGER
		const since = q.sinceSeq

		const matches = (e: LogEntry) =>
			e.levelRank <= maxRank &&
			(q.levelRanks === undefined || q.levelRanks.has(e.levelRank)) &&
			(q.node === undefined || e.node === q.node) &&
			(q.edge === undefined || e.edge === q.edge)

		let merged: LogEntry[] = []
		let more = false
		let gap = false

		for (const bot of bots) {
			const ring = bot === null ? this.serverRing : this.botRings.get(bot.toLowerCase())
			if (!ring) {
				continue
			}
			const out: LogEntry[] = []

			if (since === undefined) {
				// Initial load: the newest `limit` matches, oldest first.
				for (let i = ring.length - 1; i >= 0; --i) {
					const e = ring.at(i)
					if (!matches(e)) {
						continue
					}
					if (out.length === limit) {
						more = true
						break
					}
					out.push(e)
				}
				out.reverse()
			}
			else {
				// Polling: the oldest `limit` matches after the cursor, so nothing is skipped.
				for (let i = ring.firstAfter(since); i < ring.length; ++i) {
					const e = ring.at(i)
					if (!matches(e)) {
						continue
					}
					if (out.length === limit) {
						more = true
						break
					}
					out.push(e)
				}
				gap = gap || since < ring.evictedSeq
			}
			merged = merged.concat(out)
		}

		if (bots.length > 1) {
			merged.sort((a, b) => a.seq - b.seq)
		}
		if (merged.length > limit) {
			more = true
			merged = since === undefined ? merged.slice(merged.length - limit) : merged.slice(0, limit)
		}

		// With a cursor and more to fetch, resume right after the last entry returned;
		// otherwise everything that matched up to now has been seen.
		const nextSince = since !== undefined && more ? merged[merged.length - 1].seq : this.seq
		return { entries: merged, nextSince, more, gap }
	}
}
