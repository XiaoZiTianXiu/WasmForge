// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Unit tests for the per-bot log store and for the logger hook that feeds it.

import { ContextualLogger } from './logger'
import { LogStore, MAX_ENTRY_CHARS, MAX_QUERY_LIMIT, NewLogEntry, capEntryMessage, cleanEntryMessage, scrubStdin } from './log-store'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

function entry(message: string, extra: Partial<NewLogEntry> = {}): NewLogEntry {
	return { level: 'info', levelRank: 2, context: 'Test', message, ...extra }
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('LogStore')

	let fails = 0
	let assertions = 0
	let testName = ''
	const assert = (cond: boolean, msg: string) => {
		if (!cond) {
			logger.error(`"${testName}" failed: ${colors.error(msg)}`)
			++fails
		}
		++assertions
	}
	const messages = (store: LogStore, q: Parameters<LogStore['query']>[0]) => store.query(q).entries.map(e => e.message)

	testName = 'bot rings are separate and bot lookup ignores case'
	{
		const s = new LogStore()
		s.add(entry('a1', { bot: 'Alpha' }))
		s.add(entry('b1', { bot: 'beta' }))
		s.add(entry('server line'))
		assert(messages(s, { bot: 'alpha' }).join() === 'a1', 'alpha ring should hold only its own line')
		assert(messages(s, { bot: 'ALPHA' }).join() === 'a1', 'lookup should be case-insensitive')
		assert(messages(s, { bot: 'beta' }).join() === 'b1', 'beta ring should hold only its own line')
		assert(messages(s, { bot: null }).join() === 'server line', 'line without a bot must go to the server ring')
		assert(messages(s, { bot: 'nosuchbot' }).length === 0, 'unknown bot should give an empty result')
		assert(s.botKeys().sort().join() === 'alpha,beta', 'botKeys should list lower-cased bots')
	}

	testName = 'node and edge filters'
	{
		const s = new LogStore()
		s.add(entry('bot-level', { bot: 'a' }))
		s.add(entry('node X', { bot: 'a', node: 'X' }))
		s.add(entry('edge X>Y', { bot: 'a', node: 'X', edge: 'Y' }))
		s.add(entry('edge X>Z', { bot: 'a', node: 'X', edge: 'Z' }))
		s.add(entry('node Y', { bot: 'a', node: 'Y' }))
		assert(messages(s, { bot: 'a' }).length === 5, 'no filter returns everything for the bot')
		assert(messages(s, { bot: 'a', node: 'X' }).join() === 'node X,edge X>Y,edge X>Z', 'node filter keeps the node and its edges')
		assert(messages(s, { bot: 'a', node: 'X', edge: 'Y' }).join() === 'edge X>Y', 'edge filter keeps one edge')
		assert(messages(s, { bot: 'a', node: 'Y' }).join() === 'node Y', 'other node does not see X lines')
	}

	testName = 'level filter'
	{
		const s = new LogStore()
		s.add(entry('err', { bot: 'a', level: 'error', levelRank: 0 }))
		s.add(entry('warn', { bot: 'a', level: 'warn', levelRank: 1 }))
		s.add(entry('info', { bot: 'a' }))
		s.add(entry('debug', { bot: 'a', level: 'debug', levelRank: 5 }))
		assert(messages(s, { bot: 'a', maxLevelRank: 0 }).join() === 'err', 'error only')
		assert(messages(s, { bot: 'a', maxLevelRank: 1 }).join() === 'err,warn', 'warn and above')
		assert(messages(s, { bot: 'a', maxLevelRank: 2 }).join() === 'err,warn,info', 'info and above')
		assert(messages(s, { bot: 'a' }).length === 4, 'no level filter returns all')
	}

	testName = 'initial load and polling cursor'
	{
		const s = new LogStore()
		for (let i = 1; i <= 10; ++i) {
			s.add(entry(`m${i}`, { bot: 'a' }))
		}
		let r = s.query({ bot: 'a', limit: 4 })
		assert(r.entries.map(e => e.message).join() === 'm7,m8,m9,m10', 'initial load returns the newest entries, oldest first')
		assert(r.more, 'initial load should report older entries were left out')
		assert(r.nextSince === s.lastSeq, 'initial load cursor should be the head')

		s.add(entry('m11', { bot: 'a' }))
		s.add(entry('other', { bot: 'b' }))
		s.add(entry('m12', { bot: 'a' }))
		r = s.query({ bot: 'a', sinceSeq: r.nextSince })
		assert(r.entries.map(e => e.message).join() === 'm11,m12', 'polling returns only newer entries for the bot')
		assert(!r.more && r.nextSince === s.lastSeq, 'polling with nothing left moves the cursor to the head')

		// a limited poll must not skip entries
		r = s.query({ bot: 'a', sinceSeq: 0, limit: 5 })
		assert(r.entries.map(e => e.message).join() === 'm1,m2,m3,m4,m5', 'limited poll returns the oldest entries after the cursor')
		assert(r.more, 'limited poll should say there is more')
		r = s.query({ bot: 'a', sinceSeq: r.nextSince, limit: 100 })
		assert(r.entries.map(e => e.message).join() === 'm6,m7,m8,m9,m10,m11,m12', 'resuming from the cursor loses nothing')
	}

	testName = 'ring eviction by count and by size'
	{
		const s = new LogStore(5, 1_000_000)
		for (let i = 1; i <= 12; ++i) {
			s.add(entry(`m${i}`, { bot: 'a' }))
		}
		assert(messages(s, { bot: 'a' }).join() === 'm8,m9,m10,m11,m12', 'oldest entries should be evicted past the count limit')

		const t = new LogStore(1000, 100)
		for (let i = 0; i < 10; ++i) {
			t.add(entry('x'.repeat(30), { bot: 'a' }))
		}
		assert(t.query({ bot: 'a' }).entries.length === 3, 'size budget should hold three 30-char entries')

		const big = new LogStore(10, 100)
		big.add(entry('y'.repeat(500), { bot: 'a' }))
		assert(big.query({ bot: 'a' }).entries.length === 1, 'a single entry over budget is still kept')
	}

	testName = 'long entries are capped, other bots unaffected by eviction'
	{
		const s = new LogStore(3, 1_000_000)
		s.add(entry('z'.repeat(MAX_ENTRY_CHARS * 3), { bot: 'a' }))
		const msg = s.query({ bot: 'a' }).entries[0].message
		assert(msg.length < MAX_ENTRY_CHARS + 100, 'oversize message should be truncated')
		assert(msg.includes('chars omitted'), 'truncation should say so')

		s.add(entry('keep', { bot: 'quiet' }))
		for (let i = 0; i < 50; ++i) {
			s.add(entry(`noise${i}`, { bot: 'noisy' }))
		}
		assert(messages(s, { bot: 'quiet' }).join() === 'keep', 'a noisy bot must not evict a quiet bot')
	}

	testName = 'a capped entry keeps whole lines at the end'
	{
		const tail = '\ncmd: p4 where //Depot/a.txt\nCommand Completed: 10ms'
		const capped = capEntryMessage('x'.repeat(MAX_ENTRY_CHARS * 2) + tail)
		assert(capped.endsWith(tail), 'the tail should start at a line break, not in the middle of a path')
		assert(capped.length <= MAX_ENTRY_CHARS + 100, `capped length ${capped.length}`)
		assert(capped.includes('chars omitted'), 'the cut is marked')
		assert(capEntryMessage('short') === 'short', 'a short message is untouched')
		const long = 'y'.repeat(MAX_ENTRY_CHARS * 2) + '\n' + 'z'.repeat(MAX_ENTRY_CHARS)
		for (const message of [long, 'x'.repeat(MAX_ENTRY_CHARS * 2) + tail, 'a\nSTDIN:\npassword\n' + long]) {
			const once = cleanEntryMessage(message)
			assert(once.length <= MAX_ENTRY_CHARS && cleanEntryMessage(once) === once,
				`a cleaned message fits and is not cut again when the watchdog adds it (${once.length})`)
		}
	}

	testName = 'stdin is cut from the first appearance'
	{
		assert(scrubStdin('P4 Error\nSTDERR:\nbad\nSTDIN:\nuser: secret\nPassword: hunter2') === 'P4 Error\nSTDERR:\nbad\nSTDIN: [hidden]',
			'everything from STDIN on is replaced')
		assert(scrubStdin('first\nSTDIN:\none\nSTDIN:\ntwo') === 'first\nSTDIN: [hidden]', 'a second STDIN section is cut with the first')
		assert(scrubStdin('no input here') === 'no input here', 'a message without STDIN is untouched')
		const s = new LogStore()
		s.add(entry('Error\nSTDIN:\nPassword: hunter2', { bot: 'a' }))
		assert(!messages(s, { bot: 'a' }).join().includes('hunter2'), 'the store never holds stdin')
		s.add(entry('-> Writing to p4 stdin:\nPassword: hunter2', { bot: 'a' }))
		assert(messages(s, { bot: 'a' }).includes('-> Writing to p4 stdin: [hidden]'), 'a stdin echo line is stored without its content')
	}

	testName = 'a query limit is clamped'
	{
		const s = new LogStore(2000, 10_000_000)
		for (let i = 0; i < MAX_QUERY_LIMIT + 50; ++i) {
			s.add(entry(`m${i}`, { bot: 'a' }))
		}
		const r = s.query({ bot: 'a', limit: 5000 })
		assert(r.entries.length === MAX_QUERY_LIMIT && r.more, 'a huge limit returns at most the maximum')
		assert(s.query({ bot: 'a', limit: 0 }).entries.length === 1, 'a zero limit returns one line')
	}

	testName = 'several rings read as one'
	{
		const s = new LogStore()
		s.add(entry('a1', { bot: 'a' }))
		s.add(entry('b1', { bot: 'b' }))
		s.add(entry('server'))
		s.add(entry('a2', { bot: 'a' }))
		s.add(entry('b2', { bot: 'b' }))
		const many = (bots: (string | null)[], q: Omit<Parameters<LogStore['query']>[0], 'bot'> = {}) => s.queryMany(bots, q)
		assert(many(['a', 'b', null]).entries.map(e => e.message).join() === 'a1,b1,server,a2,b2', 'merged in the order logged')
		assert(many(['a', 'b']).entries.map(e => e.message).join() === 'a1,b1,a2,b2', 'a ring not asked for is left out')
		assert(many(['a', 'nosuchbot']).entries.map(e => e.message).join() === 'a1,a2', 'an unknown bot adds nothing')

		let r = many(['a', 'b', null], { limit: 2 })
		assert(r.entries.map(e => e.message).join() === 'a2,b2' && r.more, 'initial load keeps the newest lines across rings')
		r = many(['a', 'b', null], { sinceSeq: 0, limit: 2 })
		assert(r.entries.map(e => e.message).join() === 'a1,b1' && r.more, 'a poll keeps the oldest lines across rings')
		assert(r.nextSince === 2, 'and resumes right after the last one returned')
		r = many(['a', 'b', null], { sinceSeq: r.nextSince, limit: 100 })
		assert(r.entries.map(e => e.message).join() === 'server,a2,b2' && !r.more, 'the rest follows with nothing skipped')
	}

	testName = 'gap shows when lines after the cursor were evicted'
	{
		const s = new LogStore(2, 1_000_000)
		for (let i = 1; i <= 5; ++i) {
			s.add(entry(`m${i}`, { bot: 'a' }))
		}
		assert(s.query({ bot: 'a', sinceSeq: 1 }).gap, 'cursor behind the oldest kept line')
		assert(!s.query({ bot: 'a', sinceSeq: 3 }).gap, 'cursor just before the oldest kept line')
		assert(!s.query({ bot: 'a' }).gap, 'no cursor, no gap')
		assert(!s.query({ bot: 'nosuchbot', sinceSeq: 1 }).gap, 'an unknown bot has no gap')
	}

	testName = 'long run keeps accurate contents past array compaction'
	{
		const s = new LogStore(10, 1_000_000)
		for (let i = 1; i <= 5000; ++i) {
			s.add(entry(`m${i}`, { bot: 'a' }))
		}
		assert(messages(s, { bot: 'a' }).join() === 'm4991,m4992,m4993,m4994,m4995,m4996,m4997,m4998,m4999,m5000', 'ring should hold the newest 10 after many wraps')
	}

	testName = 'polling finds the cursor after the buffer has been compacted'
	{
		const s = new LogStore(10, 1_000_000)
		for (let i = 1; i <= 3000; ++i) {
			s.add(entry(`m${i}`, { bot: 'a' }))
		}
		const got = s.query({ bot: 'a', sinceSeq: 2995 }).entries.map(e => e.seq).join()
		assert(got === '2996,2997,2998,2999,3000', `got ${got}`)
	}

	testName = 'polling finds the cursor in any position'
	{
		const s = new LogStore(7, 1_000_000)
		for (let i = 1; i <= 20; ++i) {
			s.add(entry(`m${i}`, { bot: i % 2 ? 'a' : 'b' }))
		}
		// ring a holds the odd seqs 7..19
		const after = (since: number) => s.query({ bot: 'a', sinceSeq: since }).entries.map(e => e.seq).join()
		assert(after(0) === '7,9,11,13,15,17,19', `a cursor before the ring returns it all, got ${after(0)}`)
		assert(after(7) === '9,11,13,15,17,19', `a cursor on the oldest line, got ${after(7)}`)
		assert(after(10) === '11,13,15,17,19', `a cursor between two lines (a seq from another bot), got ${after(10)}`)
		assert(after(18) === '19', `a cursor just before the newest, got ${after(18)}`)
		assert(after(19) === '' && after(25) === '', 'a cursor at or past the newest returns nothing')
	}

	testName = 'logger fields reach the store and do not change printed output'
	{
		const allPrinted: string[] = []
		ContextualLogger.setCallback((m: string) => { allPrinted.push(m) })
		const botName = `LogTest${Date.now()}`
		const botLogger = new ContextualLogger(botName.toUpperCase(), undefined, { bot: botName })
		const nodeLogger = new ContextualLogger(`${botName}:N1`, undefined, { bot: botName, node: 'N1' })
		const edgeLogger = new ContextualLogger(`${botName}:N1=>N2`, undefined, { bot: botName, node: 'N1', edge: 'N2' })
		const childLogger = edgeLogger.createChild('gate')
		const plain = new ContextualLogger('Plain')

		botLogger.info('bot line')
		nodeLogger.warn('node line')
		edgeLogger.error('edge line')
		childLogger.info('child line')
		plain.info(`plain line ${botName}`)
		// the console transport emits 'logged' from setImmediate
		await new Promise(resolve => setImmediate(resolve))
		await new Promise(resolve => setImmediate(resolve))
		ContextualLogger.setCallback(null as any)

		// events for lines logged earlier in the run can still arrive here
		const printed = allPrinted.filter(l => l.toLowerCase().includes(botName.toLowerCase()))
		const ts = '\\d{4}/\\d\\d/\\d\\d \\d\\d:\\d\\d:\\d\\d\\.\\d{3}'
		assert(printed.length === 5, `expected five printed lines, got ${printed.length}`)
		assert(new RegExp(`^${ts} \\[${botName.toUpperCase()}\\]: bot line$`).test(printed[0]), `bot line printed form changed: ${printed[0]}`)
		assert(new RegExp(`^${ts} \\[${botName}:N1\\] \\[warn\\]: node line$`).test(printed[1]), `node line printed form changed: ${printed[1]}`)
		assert(new RegExp(`^${ts} \\[${botName}:N1=>N2\\] \\[error\\]: edge line$`).test(printed[2]), `edge line printed form changed: ${printed[2]}`)
		assert(new RegExp(`^${ts} \\[${botName}:N1=>N2:gate\\]: child line$`).test(printed[3]), `child line printed form changed: ${printed[3]}`)

		const store = ContextualLogger.store
		const all = store.query({ bot: botName })
		assert(all.entries.map(e => e.message).join() === 'bot line,node line,edge line,child line', `bot ring contents: ${all.entries.map(e => e.message).join()}`)
		const child = all.entries[3]
		assert(child.node === 'N1' && child.edge === 'N2', 'child logger should inherit node and edge')
		assert(all.entries[0].node === undefined && all.entries[0].edge === undefined, 'bot-level line should carry no node or edge')
		assert(all.entries[1].level === 'warn' && all.entries[1].levelRank === 1, 'level and rank should be recorded')
		assert(all.entries[3].context === `${botName}:N1=>N2:gate`, 'context should be the prefix without brackets')
		assert(messages(store, { bot: botName, node: 'N1', edge: 'N2' }).join() === 'edge line,child line', 'edge filter on live store')
		assert(messages(store, { bot: null }).some(m => m === `plain line ${botName}`), 'logger without a bot goes to the server ring')
		assert(!messages(store, { bot: botName }).some(m => m.startsWith('plain line')), 'logger without a bot must not appear under a bot')
	}

	testName = 'an unstored logger prints but never reaches the store'
	{
		const printed: string[] = []
		ContextualLogger.setCallback((m: string) => { printed.push(m) })
		const botName = `QuietTest${Date.now()}`
		const quiet = new ContextualLogger(botName, undefined, { bot: botName, unstored: true })
		quiet.info('quiet line')
		quiet.createChild('child').info('quiet child line')
		await new Promise(resolve => setImmediate(resolve))
		await new Promise(resolve => setImmediate(resolve))
		ContextualLogger.setCallback(null as any)
		assert(printed.filter(l => l.includes(botName)).length === 2, 'both lines are still printed')
		assert(ContextualLogger.store.query({ bot: botName.toLowerCase() }).entries.length === 0, 'neither is stored, nor its child\'s')
	}

	if (fails === 0) {
		logger.info(`LogStore tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`LogStore tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
