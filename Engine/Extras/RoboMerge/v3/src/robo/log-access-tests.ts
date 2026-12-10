// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Who can read which log lines: bot visibility, the server-log tag list, input validation.

import { ContextualLogger, isNpmLogLevel } from '../common/logger'
import { LogStore } from '../common/log-store'
import { answerLogQueriesFrom, LogBot, listLogSources, listP4Tasks, planLogQuery, queryLogs } from './log-access'
import { Redactor } from './log-redact'
import { RoboArgs } from './roboargs'
import { applyTweakable } from './tweakables'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

function bot(name: string, visibility: string | string[], nodes: {[node: string]: string[]}): LogBot {
	return {
		branchGraph: {
			botname: name,
			branches: Object.entries(nodes).map(([n, flowsTo]) => ({name: n, visibility, flowsTo}))
		}
	}
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('LogAccess')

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

	const bots = [
		bot('PUBLIC', 'all', {Main: ['Dev', 'Release'], Dev: ['Main'], Release: []}),
		bot('Restricted', ['fte'], {Main: ['Dev'], Dev: []}),
		bot('HIDDEN', 'none', {Main: []})
	]
	const store = new LogStore()
	const add = (message: string, extra: {bot?: string, node?: string, edge?: string, level?: string, levelRank?: number} = {}) =>
		store.add({level: 'info', levelRank: 2, context: 'Test', message, ...extra})
	add('public bot', {bot: 'PUBLIC'})
	add('public main', {bot: 'PUBLIC', node: 'Main'})
	add('public main to dev', {bot: 'PUBLIC', node: 'Main', edge: 'Dev'})
	add('public main to release', {bot: 'PUBLIC', node: 'Main', edge: 'Release'})
	add('restricted bot', {bot: 'Restricted'})
	add('hidden bot', {bot: 'HIDDEN'})
	add('server line')
	add('public warning', {bot: 'PUBLIC', level: 'warn', levelRank: 1})

	const tags = (...t: string[]) => new Set(t)
	const keep: Redactor = async lines => lines
	const messagesFor = async (t: Set<string>, params: {[k: string]: string}): Promise<string[] | string> => {
		const r = await queryLogs(store, bots, t, params, keep)
		return r.ok ? r.result.entries.map(e => e.message) : `${r.statusCode}`
	}

	RoboArgs.Init({vault: '/nonexistent-vault-for-tests', nonBotLogTags: 'admin'} as any)

	testName = 'sources follow bot visibility'
	{
		const none = listLogSources(bots, tags())
		assert(none.bots.map(b => b.name).join() === 'PUBLIC', `no tags see only public bots, saw ${none.bots.map(b => b.name)}`)
		const fte = listLogSources(bots, tags('fte'))
		assert(fte.bots.map(b => b.name).join() === 'PUBLIC,Restricted', `fte sees public and fte bots, saw ${fte.bots.map(b => b.name)}`)
		const admin = listLogSources(bots, tags('admin', 'fte'))
		assert(!admin.bots.some(b => b.name === 'HIDDEN'), 'a bot with visibility none is listed to nobody, admin included')
		const main = fte.bots[0].nodes.find(n => n.name === 'Main')!
		assert(main.edges.join() === 'Dev,Release', `edges listed for a node, saw ${main.edges}`)
		assert(fte.bots[0].nodes.map(n => n.name).join() === 'Dev,Main,Release', 'nodes are sorted by name')
	}

	testName = 'sources report the level the server is logging at'
	{
		const level = listLogSources(bots, tags()).logLevel
		assert(isNpmLogLevel(level), `logLevel is one of the logger's levels, saw ${level}`)
	}

	testName = 'sources carry display names and spell edges like the nodes'
	{
		const named: LogBot = {
			branchGraph: {
				botname: 'NAMED',
				branches: [
					{name: 'Main', displayName: 'Zeta Main', visibility: 'all', flowsTo: ['DEV-BETA', 'BOGUS']},
					{name: 'Dev-Beta', displayName: 'Alpha Beta', visibility: 'all', flowsTo: []},
					{name: 'Plain', visibility: 'all', flowsTo: []}
				]
			}
		}
		const nodes = listLogSources([named], tags()).bots[0].nodes
		assert(nodes.map(n => n.displayName).join() === 'Alpha Beta,Plain,Zeta Main', `sorted by display name, saw ${nodes.map(n => n.displayName)}`)
		assert(nodes.find(n => n.name === 'Plain')!.displayName === 'Plain', 'display name falls back to the name')
		assert(nodes.find(n => n.name === 'Main')!.edges.join() === 'Dev-Beta', 'edges use the target node name, and unknown targets are dropped')
	}

	testName = 'server log needs the configured tag, admin always has it'
	{
		assert(!listLogSources(bots, tags()).server, 'nobody gets the server log by default')
		assert(!listLogSources(bots, tags('fte')).server, 'fte does not get the server log by default')
		assert(listLogSources(bots, tags('admin')).server, 'admin gets the server log')

		const applied = applyTweakable('nonBotLogTags', 'fte, contractor')
		assert(applied.ok, 'the tag list is accepted')
		assert(listLogSources(bots, tags('fte')).server, 'fte gets the server log once listed')
		assert(listLogSources(bots, tags('contractor')).server, 'any listed tag works')
		assert(!listLogSources(bots, tags()).server, 'a caller with no tags still does not')
		assert(listLogSources(bots, tags('admin')).server, 'admin keeps access')

		applyTweakable('nonBotLogTags', 'somebody-else')
		assert(listLogSources(bots, tags('admin')).server, 'admin cannot be locked out by editing the list')
		assert(!listLogSources(bots, tags('fte')).server, 'fte loses access when removed from the list')

		const bad = applyTweakable('nonBotLogTags', 'ok; drop table')
		assert(!bad.ok, 'a malformed tag list is refused')
		RoboArgs.clearOverride('nonBotLogTags')
		assert(!listLogSources(bots, tags('fte')).server, 'clearing the override restores the default')
	}

	testName = 'a bot query returns only that bot'
	{
		assert((await messagesFor(tags(), {bot: 'PUBLIC'}) as string[]).join() === 'public bot,public main,public main to dev,public main to release,public warning',
			'public bot lines only')
		assert((await messagesFor(tags(), {bot: 'public'}) as string[]).length === 5, 'bot names are matched without regard to case')
		assert((await messagesFor(tags('fte'), {bot: 'Restricted'}) as string[]).join() === 'restricted bot', 'fte reads the fte bot')
		const entry = ((await queryLogs(store, bots, tags(), {bot: 'PUBLIC'}, keep)) as any).result.entries[1]
		assert(!('bot' in entry), 'the bot field is not part of what a viewer receives')
		assert(entry.node === 'Main', 'node is part of what a viewer receives')
	}

	testName = 'a bot the caller cannot see is refused like one that does not exist'
	{
		assert(await messagesFor(tags(), {bot: 'Restricted'}) === '400', 'no tags cannot read the fte bot')
		assert(await messagesFor(tags('fte'), {bot: 'HIDDEN'}) === '400', 'fte cannot read a hidden bot')
		assert(await messagesFor(tags('admin'), {bot: 'HIDDEN'}) === '400', 'admin cannot read a hidden bot either')
		const refusal = async (t: Set<string>, name: string) => ((await queryLogs(store, bots, t, {bot: name}, keep)) as any).message
		assert((await refusal(tags(), 'Restricted')).replace('Restricted', 'X') === (await refusal(tags(), 'NoSuchBot')).replace('NoSuchBot', 'X'),
			'the refusal for a hidden bot reads the same as for a missing bot')
	}

	testName = 'server log access'
	{
		assert(await messagesFor(tags('fte'), {server: 'true'}) === '403', 'fte is refused the server log by default')
		assert((await messagesFor(tags('admin'), {server: 'true'}) as string[]).join() === 'server line', 'admin reads only server lines')
		assert(await messagesFor(tags('admin'), {server: 'true', bot: 'PUBLIC'}) === '400', 'server cannot be combined with a bot')
		assert(await messagesFor(tags('admin'), {node: 'Main'}) === '400', 'a node without a bot is refused')
		assert((await messagesFor(tags('fte'), {server: 'false', bot: 'PUBLIC'}) as string[]).join() === 'public bot,public main,public main to dev,public main to release,public warning', 'server=false is an ordinary bot query')
	}

	testName = 'no bot means every bot the caller can see'
	{
		const publicLines = 'public bot,public main,public main to dev,public main to release'
		assert((await messagesFor(tags(), {}) as string[]).join() === `${publicLines},public warning`,
			'no tags: the public bot only, no server lines')
		assert((await messagesFor(tags('fte'), {}) as string[]).join() === `${publicLines},restricted bot,public warning`,
			'fte: both bots in the order they were logged, no server lines, no hidden bot')
		assert((await messagesFor(tags('admin'), {}) as string[]).join() === `${publicLines},server line,public warning`,
			'admin: the visible bots plus server lines, but not the fte bot without that tag')
		assert((await messagesFor(tags('admin', 'fte'), {}) as string[]).join() === `${publicLines},restricted bot,server line,public warning`,
			'admin with fte: everything visible, never the hidden bot')

		const page = await queryLogs(store, bots, tags('admin', 'fte'), {since: '0', limit: '3', epoch: String(store.epoch)}, keep) as any
		assert(page.result.entries.map((e: any) => e.message).join() === 'public bot,public main,public main to dev' && page.result.more,
			'a full page of the oldest lines says there is more')
		assert(page.result.nextSince === 3, `the cursor resumes after the last line returned, got ${page.result.nextSince}`)
		const rest = await queryLogs(store, bots, tags('admin', 'fte'), {since: '3', limit: '100', epoch: String(store.epoch)}, keep) as any
		assert(rest.result.entries.map((e: any) => e.message).join() === 'public main to release,restricted bot,server line,public warning' && !rest.result.more,
			'the next page continues in order with nothing skipped')

		const newest = await queryLogs(store, bots, tags('admin', 'fte'), {limit: '3'}, keep) as any
		assert(newest.result.entries.map((e: any) => e.message).join() === 'restricted bot,server line,public warning' && newest.result.more,
			'without a cursor the newest lines are returned, and more means older ones were left out')
	}

	testName = 'a cursor that fell behind the buffer is reported'
	{
		const tiny = new LogStore(2, 1_000_000)
		const tinyBots = [bot('Tiny', 'all', {Main: []})]
		for (let i = 1; i <= 5; ++i) {
			tiny.add({level: 'info', levelRank: 2, context: 'Test', message: `line ${i}`, bot: 'Tiny'})
		}
		const behind = await queryLogs(tiny, tinyBots, tags(), {bot: 'Tiny', since: '1', epoch: String(tiny.epoch)}, keep) as any
		assert(behind.result.gap === true, 'lines after the cursor were pushed out, so gap is true')
		const current = await queryLogs(tiny, tinyBots, tags(), {bot: 'Tiny', since: '3', epoch: String(tiny.epoch)}, keep) as any
		assert(current.result.gap === false, 'a cursor at the oldest kept line has no gap')
		const initial = await queryLogs(tiny, tinyBots, tags(), {bot: 'Tiny'}, keep) as any
		assert(initial.result.gap === false, 'an initial load has no cursor, so no gap')
		const all = await queryLogs(tiny, tinyBots, tags(), {since: '1', epoch: String(tiny.epoch)}, keep) as any
		assert(all.result.gap === true, 'the gap is reported when reading all bots too')
	}

	testName = 'node and edge selection'
	{
		assert((await messagesFor(tags(), {bot: 'PUBLIC', node: 'Main'}) as string[]).join() === 'public main,public main to dev,public main to release',
			'node keeps its own lines and its edges')
		assert((await messagesFor(tags(), {bot: 'PUBLIC', node: 'main', edge: 'dev'}) as string[]).join() === 'public main to dev',
			'edge narrows to one edge, ignoring case')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', node: 'Nope'}) === '400', 'unknown node is refused')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', node: 'Release', edge: 'Main'}) === '400', 'an edge the node does not have is refused')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', edge: 'Dev'}) === '400', 'an edge needs its node')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', node: 'Dev', edge: 'Main'}) !== '400', 'a real edge is accepted')
	}

	testName = 'level and paging parameters'
	{
		assert((await messagesFor(tags(), {bot: 'PUBLIC', minLevel: 'warn'}) as string[]).join() === 'public warning', 'level filter applies')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', minLevel: 'loud'}) === '400', 'unknown level is refused')
		assert((await messagesFor(tags(), {bot: 'PUBLIC', levels: 'warn'}) as string[]).join() === 'public warning', 'levels keeps only the listed level')
		assert((await messagesFor(tags(), {bot: 'PUBLIC', levels: 'info'}) as string[]).join() === 'public bot,public main,public main to dev,public main to release', 'levels drops the unlisted levels')
		assert((await messagesFor(tags(), {bot: 'PUBLIC', levels: 'warn,info'}) as string[]).join() === 'public bot,public main,public main to dev,public main to release,public warning', 'levels takes several levels')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', levels: 'warn,loud'}) === '400', 'an unknown entry in levels is refused')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', levels: 'toString'}) === '400', 'an inherited name is not a level in levels either')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', levels: 'warn', minLevel: 'warn'}) === '400', 'levels and minLevel together are refused')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', since: 'abc'}) === '400', 'non-numeric since is refused')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', limit: '-1'}) === '400', 'negative limit is refused')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', epoch: '1e3'}) === '400', 'exponent notation is refused')

		const first = await queryLogs(store, bots, tags(), {bot: 'PUBLIC', limit: '2'}, keep) as any
		assert(first.result.entries.length === 2 && first.result.more, 'limit applies and says there is more')
		add('later public line', {bot: 'PUBLIC'})
		const next = await queryLogs(store, bots, tags(), {bot: 'PUBLIC', since: String(first.result.nextSince), epoch: String(store.epoch)}, keep) as any
		assert(next.result.entries.map((e: any) => e.message).join() === 'later public line', 'polling returns only what is new')
		assert(!next.result.reset, 'a matching epoch is not a reset')

		const stale = await queryLogs(store, bots, tags(), {bot: 'PUBLIC', since: '999999', epoch: String(store.epoch + 1)}, keep) as any
		assert(stale.result.reset === true, 'a cursor from another run is reported as reset')
		assert(stale.result.entries.map((e: any) => e.message).join() === 'public bot,public main,public main to dev,public main to release,public warning,later public line', 'a reset reloads from the newest lines instead of returning nothing')

		const ahead = await queryLogs(store, bots, tags(), {bot: 'PUBLIC', since: '999999', epoch: String(store.epoch)}, keep) as any
		assert(ahead.result.reset === true, 'a cursor ahead of the newest line is reported as reset')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', minLevel: 'constructor'}) === '400', 'an object property name is not a level')
		assert(await messagesFor(tags(), {bot: 'PUBLIC', minLevel: 'toString'}) === '400', 'an inherited name is not a level')
	}

	testName = 'levels edge cases'
	{
		const lv = new LogStore()
		const lvBots = [bot('LV', 'all', {Main: []})]
		const lvAdd = (level: string, levelRank: number, message: string) =>
			lv.add({level, levelRank, context: 'Test', message, bot: 'LV'})
		lvAdd('error', 0, 'e')
		lvAdd('warn', 1, 'w')
		lvAdd('info', 2, 'i')
		lvAdd('debug', 5, 'd')
		const lvMessages = async (params: {[k: string]: string}) => {
			const r = await queryLogs(lv, lvBots, tags(), params, keep)
			return r.ok ? r.result.entries.map(e => e.message).join() : `${r.statusCode}`
		}
		assert(await lvMessages({levels: 'error'}) === 'e', 'error is rank 0 and still selectable')
		assert(await lvMessages({levels: 'debug'}) === 'd', 'a single quiet level')
		assert(await lvMessages({levels: 'warn,error'}) === 'e,w', 'several levels come back in log order')
		assert(await lvMessages({levels: 'warn,warn'}) === 'w', 'a repeated level counts once')
		assert(await lvMessages({levels: 'error,,warn'}) === '400', 'an empty entry in the middle is refused')
		assert(await lvMessages({levels: 'warn,'}) === '400', 'a trailing comma is refused')
		assert(await lvMessages({levels: ','}) === '400', 'only commas is refused')
		assert(await lvMessages({levels: ' warn'}) === '400', 'a padded name is refused')
		assert(await lvMessages({levels: ''}) === 'e,w,i,d', 'an empty levels means no level filter')
		assert(await lvMessages({minLevel: '', levels: 'warn'}) === 'w', 'an empty minLevel does not clash with levels')
	}

	testName = 'a buffer that dropped lines is noticed whichever bot lost them'
	{
		const tiny = new LogStore(2, 1_000_000)
		const tinyBots = [bot('A', 'all', {Main: []}), bot('B', 'all', {Main: []})]
		for (let i = 1; i <= 5; ++i) {
			tiny.add({level: 'info', levelRank: 2, context: 'Test', message: `a${i}`, bot: 'A'})
		}
		tiny.add({level: 'info', levelRank: 2, context: 'Test', message: 'b1', bot: 'B'})
		const gap = async (b: LogBot[], since: number) =>
			((await queryLogs(tiny, b, tags(), {since: String(since), epoch: String(tiny.epoch)}, keep)) as any).result.gap
		assert(await gap(tinyBots, 1) === true, 'bot A dropped lines the cursor had not reached')
		assert(await gap([tinyBots[1], tinyBots[0]], 1) === true, 'the answer does not depend on which bot is read last')
		assert(await gap(tinyBots, 3) === false, 'a cursor at the newest dropped line has lost nothing')
		assert(await gap([tinyBots[1]], 1) === false, 'a bot that dropped nothing reports no gap')
	}

	testName = 'tag groups that do not overlap'
	{
		const groups = [bot('PUB', 'all', {Main: []}), bot('CON', ['contractor'], {Main: []}), bot('FTE', ['fte'], {Main: []})]
		const gs = new LogStore()
		for (const name of ['PUB', 'CON', 'FTE']) {
			gs.add({level: 'info', levelRank: 2, context: 'Test', message: name.toLowerCase(), bot: name})
		}
		const gMessages = async (t: Set<string>, params: {[k: string]: string}) => {
			const r = await queryLogs(gs, groups, t, params, keep)
			return r.ok ? r.result.entries.map(e => e.message).join() : `${r.statusCode}`
		}
		assert(await gMessages(tags('contractor'), {}) === 'pub,con', 'a contractor reads the public bot and the contractor bot')
		assert(await gMessages(tags('fte'), {}) === 'pub,fte', 'an fte reads the public bot and the fte bot, not the contractor bot')
		assert(await gMessages(tags('admin'), {}) === 'pub', 'admin alone reads only the public bot')
		assert(await gMessages(tags('fte'), {bot: 'CON'}) === '400', 'an fte cannot ask for the contractor bot by name')
		assert(await gMessages(tags('contractor'), {bot: 'FTE'}) === '400', 'a contractor cannot ask for the fte bot by name')
		const sources = (t: Set<string>) => listLogSources(groups, t).bots.map(b => b.name).join()
		assert(sources(tags('contractor')) === 'CON,PUB', 'the contractor source list matches what they can read')
	}

	testName = 'server lines through the query'
	{
		const ss = new LogStore()
		ss.add({level: 'info', levelRank: 2, context: 'Test', message: 'pl', bot: 'PUBLIC'})
		ss.add({level: 'info', levelRank: 2, context: 'Test', message: 'sys'})
		const sMessages = async (t: Set<string>, params: {[k: string]: string}) => {
			const r = await queryLogs(ss, bots, t, params, keep)
			return r.ok ? r.result.entries.map(e => e.message).join() : `${r.statusCode}`
		}
		assert(applyTweakable('nonBotLogTags', 'contractor').ok, 'the tag list is accepted')
		assert(await sMessages(tags('contractor'), {server: 'true'}) === 'sys', 'a listed tag reads the server lines')
		assert(await sMessages(tags('contractor'), {}) === 'pl,sys', 'a listed tag sees them in the all-bots view too')
		assert(await sMessages(tags('fte'), {}) === 'pl', 'an unlisted tag never sees them in the all-bots view')
		assert(await sMessages(tags('admin'), {bot: 'PUBLIC'}) === 'pl', 'a single bot never includes server lines, even for admin')
		RoboArgs.clearOverride('nonBotLogTags')
		assert(await sMessages(tags('contractor'), {server: 'true'}) === '403', 'removing the tag removes the access')
		assert(await sMessages(tags('admin'), {server: '1'}) === 'sys', 'server=1 asks for the server lines')
		assert(await sMessages(tags('admin'), {server: 'TRUE'}) === 'pl,sys', 'only exact true or 1 asks for server lines only')
	}

	testName = 'redaction and paging'
	{
		const rs = new LogStore()
		rs.add({level: 'info', levelRank: 2, context: 'Test', message: 'secret', bot: 'public'})
		rs.add({level: 'info', levelRank: 2, context: 'Test', message: 'open', bot: 'public'})
		const hideFirst: Redactor = async lines => lines.filter(l => l.message !== 'secret')
		const page = await queryLogs(rs, bots, tags(), {since: '0', limit: '1', epoch: String(rs.epoch)}, hideFirst) as any
		assert(page.result.entries.length === 0 && page.result.more === true && page.result.nextSince === 1,
			'a page whose only line is hidden is empty but the cursor still moves past it')
		const all = await queryLogs(rs, bots, tags(), {}, hideFirst) as any
		assert(all.result.entries.map((e: any) => e.message).join() === 'open',
			'a line logged under a differently cased bot name still lands in that bot, and is redacted')
	}

	testName = 'p4 tasks follow log visibility'
	{
		const start = new Date(1000)
		const later = new Date(2000)
		const nodeLogger = new ContextualLogger('public:Main', undefined, {bot: 'public', node: 'Main', edge: 'Dev'}).createChild('P4')
		assert(nodeLogger.fields.bot === 'public' && nodeLogger.fields.edge === 'Dev', 'a child logger keeps its parent\'s bot, node and edge')
		const commands = [
			{logger: nodeLogger, cmd: 'p4 public', start: later},
			{logger: {fields: {bot: 'Restricted'}}, cmd: 'p4 restricted', start},
			{logger: {fields: {bot: 'HIDDEN'}}, cmd: 'p4 hidden', start},
			{logger: {fields: {}}, cmd: 'p4 server', start},
			{logger: new ContextualLogger('IPC', undefined, {unstored: true}).createChild('P4'), cmd: 'p4 protects -M -u someone', start}
		]
		const listed = async (t: Set<string>, redact = keep) =>
			(await listP4Tasks(commands, bots, t, redact)).map(v => v.cmd).join()
		assert(await listed(tags()) === 'p4 public', 'no tags see only the public bot')
		assert(await listed(tags('fte')) === 'p4 restricted,p4 public', 'fte adds the fte bot, oldest first, but no commands with no bot')
		assert(await listed(tags('admin')) === 'p4 server,p4 public', 'admin adds the commands with no bot, not bots its tags do not allow')
		assert(await listed(tags('admin', 'fte')) === 'p4 restricted,p4 server,p4 public',
			'a bot nobody can see stays hidden, as do the log viewer\'s own lookups')

		const view = (await listP4Tasks(commands, bots, tags(), keep)).find(v => v.bot)
		assert(JSON.stringify(view) === JSON.stringify({cmd: 'p4 public', start: later, bot: 'PUBLIC', node: 'Main', edge: 'Dev'}),
			`only plain fields are returned, with the bot spelled as configured (${JSON.stringify(view)})`)

		const seen: (string | undefined)[] = []
		const masking: Redactor = async lines => lines.map(l => { seen.push(l.bot); return { ...l, message: 'masked' } })
		const masked = await listP4Tasks(commands, bots, tags('admin', 'fte'), masking)
		assert(masked.length === 3 && masked.every(v => v.cmd === 'masked') && seen.join() === 'PUBLIC,Restricted,',
			`every command goes through the redactor under its own bot, a server command under none (${seen.join()})`)
	}

	testName = 'getLogs is answered from the web process store'
	{
		const ws = new LogStore()
		ws.add({level: 'warn', levelRank: 1, context: 'WebApp', message: 'bearer refused'})
		ws.add({level: 'info', levelRank: 2, context: 'Test', message: 'pl //depot/x', bot: 'PUBLIC', time: 5})
		// Stands in for the bot process; each reply goes through JSON as it would over IPC. It masks
		// for every caller, admin included, so the masking is visible.
		const sent: string[] = []
		let botProcess = true
		let redactReply: any = undefined
		const send = async (name: string, args?: any[]) => {
			sent.push(name)
			if (!botProcess) {
				return null
			}
			const query = args![0]
			const t = new Set<string>(query.tags.split(',').filter(Boolean))
			if (name === 'planLogQuery') {
				const planned = planLogQuery(bots, t, query)
				return JSON.parse(JSON.stringify(planned.ok ? {statusCode: 200, message: 'OK', data: planned.plan} : planned))
			}
			if (name === 'redactLogLines') {
				const lines: any[] = JSON.parse(JSON.stringify(args![1]))
				return redactReply !== undefined ? redactReply
					: {statusCode: 200, message: 'OK', data: lines.map(l => ({...l, message: l.message.replace('//depot/x', '[hidden]')}))}
			}
			return {statusCode: 200, message: 'OK', data: name}
		}
		const answer = answerLogQueriesFrom(ws, send)
		const messages = (r: any) => r && r.statusCode === 200 ? r.data.entries.map((e: any) => e.message).join() : `${r && r.statusCode}`

		assert(messages(await answer('getLogs', [{tags: 'admin', server: 'true'}])) === 'bearer refused',
			'a line logged only in the web process is in the server log')
		assert(messages(await answer('getLogs', [{tags: 'admin'}])) === 'bearer refused,pl [hidden]',
			'the all-bots view has both, masked by the bot process')
		assert(sent.join() === 'planLogQuery,redactLogLines,planLogQuery,redactLogLines', `the bot process plans and masks (${sent.join()})`)
		const levels = await answer('getLogs', [{tags: '', levels: 'warn'}])
		assert(messages(levels) === '' && levels.data.epoch === ws.epoch, 'the plan survives IPC, and the epoch is the web store\'s')
		const view = (await answer('getLogs', [{tags: '', bot: 'PUBLIC'}])).data.entries[0]
		assert(view.time === 5 && view.message === 'pl [hidden]', 'a line keeps the time it was logged, not the time it was stored')
		assert(messages(await answer('getLogs', [{tags: '', bot: 'HIDDEN'}])) === '400', 'a refused plan is passed on')
		assert((await answer('getBranches', [{tags: ''}])).data === 'getBranches', 'other messages go straight through')
		sent.length = 0
		await answer('getLogs', [{tags: '', bot: 'PUBLIC', since: String(ws.lastSeq), epoch: String(ws.epoch)}])
		assert(sent.join() === 'planLogQuery', 'a poll with no new lines asks for no masking')

		redactReply = {statusCode: 400, message: 'Missing caller identity'}
		assert(messages(await answer('getLogs', [{tags: 'admin'}])) === '400', 'a refused redaction is passed on, with no lines')
		redactReply = null
		assert(await answer('getLogs', [{tags: 'admin'}]) === null, 'a bot process gone during masking gives no lines')
		redactReply = undefined
		const failedInProcess = answerLogQueriesFrom(ws, async (name, args) => name === 'redactLogLines' ? undefined : send(name, args))
		assert(await failedInProcess('getLogs', [{tags: 'admin'}]) === null,
			'a redaction that failed in a single-process server (no reply at all) gives no lines, not an empty page')
		botProcess = false
		assert(await answer('getLogs', [{tags: 'fte'}]) === null, 'no bot process gives null, which the web app turns into a 503')
		assert(messages(await answer('getLogs', [{tags: 'fte,admin'}])) === 'bearer refused,pl //depot/x',
			'with no bot process an admin reads every ring in the store, unmasked')
		assert(messages(await answer('getLogs', [{tags: 'admin', server: 'true'}])) === 'bearer refused', 'and the server log alone')
		assert(messages(await answer('getLogs', [{tags: 'admin', bot: 'public', node: 'Main'}])) === '',
			'a node is matched as written, with no branch graph to check it against')
		assert(messages(await answer('getLogs', [{tags: 'admin', bot: 'Gone'}])) === '400', 'a bot with no lines is unknown')
		assert(messages(await answer('getLogs', [{tags: 'admin', minLevel: 'loud'}])) === '400', 'the filters are still checked')
		botProcess = true
		const starting = answerLogQueriesFrom(ws, async (name, args) =>
			name === 'planLogQuery' ? {statusCode: 503, message: 'Robomerge still starting up'} : send(name, args))
		assert(messages(await starting('getLogs', [{tags: 'admin', server: '1'}])) === 'bearer refused', 'nor while it is starting up')
		assert(messages(await starting('getLogs', [{tags: 'fte'}])) === '503', 'when anyone else gets the startup reply')
	}

	if (fails === 0) {
		logger.info(`LogAccess tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`LogAccess tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
