// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Which paths a log viewer may see: the corpus below is modelled on the lines
// common/perforce.ts really writes.

import * as fs from 'fs'
import * as path from 'path'
import { ContextualLogger } from '../common/logger'
import { LogStore } from '../common/log-store'
import { LogBot, allowedRoots, queryLogs, viewerRedactor } from './log-access'
import { ProtectionSource, clearProtectionCaches, createPathGate } from './log-protects'
import { AllowedRoot, HIDDEN_PATH, makeRedactor, toRoot } from './log-redact'
import { RoboArgs } from './roboargs'
import { Session } from './session'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

function bot(name: string, visibility: string | string[], roots: {[node: string]: string}, server?: string): LogBot {
	return {
		branchGraph: {
			botname: name,
			branches: Object.entries(roots).map(([n, rootPath]) => ({
				name: n, visibility, flowsTo: [], rootPath, config: server ? {streamServer: server} : {}
			}))
		}
	}
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('LogRedact')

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

	RoboArgs.Init({vault: '/nonexistent-vault-for-tests', nonBotLogTags: 'admin'} as any)

	const roots: AllowedRoot[] = [toRoot('//Proj/Main/...')!, toRoot('//Proj/Dev/...')!]
	const redactOne = async (message: string, r = roots, gate?: any): Promise<string | null> => {
		const out = await makeRedactor(() => r, gate)([{message}])
		return out.length ? out[0].message : null
	}
	const H = HIDDEN_PATH

	testName = 'paths under a visible root are kept, everything else is masked'
	{
		assert(await redactOne('integrating //Proj/Main/Engine/a.cpp#4') === 'integrating //Proj/Main/Engine/a.cpp#4', 'visible path with a revision is kept')
		assert(await redactOne('integrating //Proj/Secret/a.cpp#4') === `integrating ${H}`, 'a path outside every root is masked')
		assert(await redactOne('see //proj/main/x') === 'see //proj/main/x', 'the match ignores case')
		assert(await redactOne('stream //Proj/Main2/x') === `stream ${H}`, 'a sibling that shares a name prefix is masked')
		assert(await redactOne('root //Proj/Main/...') === 'root //Proj/Main/...', 'a root with its wildcard is kept')
		assert(await redactOne('root //Proj/Main') === 'root //Proj/Main', 'the stream itself is kept')
		assert(await redactOne('above //Proj/...') === `above ${H}`, 'a path above the root is masked')
		assert(await redactOne('client //robo_ws/Engine/a.cpp') === `client ${H}`, 'client syntax paths are masked')
		assert(await redactOne('up //Proj/Main/../Secret/x') === `up ${H}`, 'a parent segment is masked')
		assert(await redactOne('up //Proj/Main/%2E%2E/Secret/x') === `up ${H}`, 'an encoded parent segment is masked')
		assert(await redactOne('x //Proj/Main/a@123,@456') === 'x //Proj/Main/a@123,@456', 'a change range suffix does not change the verdict')
		assert(await redactOne('x //Secret/a@123') === `x ${H}`, 'a masked path takes its suffix with it')
		assert(await redactOne('failed on //Secret/a.') === `failed on ${H}.`, 'sentence punctuation stays outside the mask')
		assert(await redactOne('failed on (//Secret/a), then') === `failed on (${H}), then`, 'a closing paren and comma after a path stay outside the mask')
		assert(await redactOne('a //Secret/a and //Proj/Main/b and //Secret/c') === `a ${H} and //Proj/Main/b and ${H}`, 'several paths in one line are judged separately')
		assert(await redactOne('{"file":"//Secret/a"}') === `{"file":"${H}"}`, 'a path inside quotes is masked')
		assert(await redactOne('no paths here') === 'no paths here', 'a line with no path is untouched')
		assert(await redactOne('open https://swarm.example.com/changes/123') === 'open https://swarm.example.com/changes/123', 'a URL is not a depot path')
	}

	testName = 'several paths run together are judged one at a time'
	{
		assert(await redactOne('files=//Proj/Main/a,//Secret/b') === `files=//Proj/Main/a,${H}`, 'a comma-joined hidden path')
		assert(await redactOne('x //Proj/Main/a#1,//Secret/b') === `x //Proj/Main/a#1,${H}`, 'a hidden path after a revision')
		assert(await redactOne('x //Proj/Main/a@5,//Secret/b') === `x //Proj/Main/a@5,${H}`, 'a hidden path after a change number')
		assert(await redactOne('x //Proj/Main/a=//Secret/b') === `x //Proj/Main/a=${H}`, 'an equals sign joins too')
		assert(await redactOne('x //Proj/Main//Secret/b') === `x //Proj/Main${H}`, 'a doubled slash starts a new path')
		assert(await redactOne('x a(//Secret/b)') === `x a(${H})`, 'a path in parentheses after text')
		assert(await redactOne('x //Proj/Main/a@//Secret/b') === `x //Proj/Main/a@${H}`, 'a path used as a label')
		assert(await redactOne('x //Secret/a,//Proj/Main/b') === `x ${H},//Proj/Main/b`, 'a visible path after a hidden one survives')
		assert(await redactOne('"//Proj/Main/d1\\n//Secret/d2"') === `"//Proj/Main/d1\\n${H}"`, 'lines JSON-escaped into one string')
		assert(await redactOne('"//Proj/Main/d1\\n//Proj/Main/d2"') === '"//Proj/Main/d1\\n//Proj/Main/d2"', 'two visible JSON-escaped paths are kept')
		assert(await redactOne('say "//Secret/My Dir/file.txt" now') === `say "${H}" now`, 'a quoted path with a space is masked whole')
		assert(await redactOne('say "//Proj/Main/My Dir/file.txt" now') === 'say "//Proj/Main/My Dir/file.txt" now', 'a quoted visible path with a space is kept')
		assert(await redactOne('say "//Proj/Main/a //Secret/b" now') === `say "//Proj/Main/a ${H}" now`, 'a hidden path inside a quoted string')
		assert(await redactOne('"d:\\\\ROBO\\\\Robo_Main\\\\Engine\\\\a.cpp"') === `"d:\\\\ROBO\\\\Robo_Main/${H}"`, 'doubled backslashes from JSON')
		assert(await redactOne('x //Proj/Main/100%/a') === 'x //Proj/Main/100%/a', 'a bare percent sign does not hide a visible path')
		assert(await redactOne('x //Proj/Main/%%1/a') === 'x //Proj/Main/%%1/a', 'a view-mapping placeholder does not hide a visible path')
		assert(await redactOne('x //Proj/Main/..\\Secret/a') === `x ${H}`, 'a backslash parent segment is masked')
		assert(await redactOne('... depotFile //Secret/a') === `... depotFile ${H}`, 'a tagged line keeps its field name and loses the hidden path')
		assert(await redactOne('... depotFile //Proj/Main/a') === '... depotFile //Proj/Main/a', 'a tagged line with a visible path is kept')
	}

	testName = 'p4 command lines as _execP4 writes them'
	{
		const cmd = (args: string) =>
			`  cmd: p4 -zprog=robomerge -zversion=v1.2 -p edge:1666 -u robo -c Robo_Main ${args} (from d:/ROBO/Robo_Main)`
		assert(await redactOne(cmd('-ztag opened -C Robo_Main //Secret/Main/...')) === cmd('-ztag opened -C Robo_Main ' + H), 'opened -C with a hidden path')
		assert(await redactOne(cmd('integrate -b spec -s //Proj/Main/x@=12 //Proj/Dev/x')) === cmd('integrate -b spec -s //Proj/Main/x@=12 //Proj/Dev/x'), 'integrate between visible branches is kept')
		assert(await redactOne(cmd('changes -m1 //Proj/Main/...@>12')) === cmd('changes -m1 //Proj/Main/...@>12'), 'a changes range is kept')
		assert(await redactOne(cmd('print -q //Secret/a#1')) === cmd('print -q ' + H), 'print')
		assert(await redactOne(cmd('fstat -T depotFile,headType //Secret/a/...')) === cmd('fstat -T depotFile,headType ' + H), 'fstat')
		assert(await redactOne(cmd('sync -k //Secret/a/...@5')) === cmd('sync -k ' + H), 'sync')
		assert(await redactOne('Command Completed: p4 -u robo files //Secret/a/...') === `Command Completed: p4 -u robo files ${H}`, 'Command Completed echo')
		assert(await redactOne('Command still running after 12 minutes: p4 -u robo integrate //Secret/a/... //Proj/Main/a/...') === `Command still running after 12 minutes: p4 -u robo integrate ${H} //Proj/Main/a/...`, 'long-running notice')
		assert(await redactOne('d:/ROBO/Robo_Main/Engine/a.cpp - no such file(s).') === `d:/ROBO/Robo_Main/${H} - no such file(s).`, 'a local path keeps the workspace and loses the rest (Windows)')
		assert(await redactOne('/src/Robo_Main/Engine/a.cpp - no such file(s).') === `/src/Robo_Main/${H} - no such file(s).`, 'a local path keeps the workspace and loses the rest (Linux)')
		assert(await redactOne('at Object.run (/app/src/robo/ipc.js:12:3)') === 'at Object.run (/app/src/robo/ipc.js:12:3)', 'a stack frame is not a workspace path')
		assert(await redactOne('... (truncated, 500 bytes omitted) ...') === '... (truncated, 500 bytes omitted) ...', 'the truncation marker is untouched')
	}

	testName = 'error messages and stdin'
	{
		const err = 'P4 Error: p4 -u robo edit //Secret/a\nSTDERR:\n//Secret/a - file(s) not on client.\nSTDOUT:\n\nSTDIN:\nUser: robo\nPassword: hunter2\n'
		const out = await redactOne(err)
		assert(out !== null && !out.includes('hunter2') && !out.includes('Secret'), `stdin and the hidden path are gone, got ${JSON.stringify(out)}`)
		assert(out !== null && out.includes('STDERR:') && out.includes('not on client'), 'the useful part of the error stays')
		assert(await redactOne('-> Writing to p4 stdin:\nPassword: hunter2') === null, 'the stdin echo is hidden whole')
		assert(await redactOne('=== SUBMIT FAIL ===\nERR:\n//Secret/a#1 - cannot submit\nOUT:\n') === `=== SUBMIT FAIL ===\nERR:\n${H} - cannot submit\nOUT:\n`, 'submit failure block')
	}

	testName = 'lines with nothing left are hidden'
	{
		assert(await redactOne('//Secret/Main/a.cpp') === null, 'a bare path line is hidden')
		assert(await redactOne('  //Secret/Main/a.cpp#3, //Secret/b') === null, 'only paths and punctuation is hidden')
		assert(await redactOne('Files:\n\t//Secret/a\n\t//Secret/b\n\t//Secret/c\ndone') === `Files:\n[3 lines hidden]\ndone`, 'a run of path-only lines collapses to one marker')
		assert(await redactOne('Files:\n//Secret/a\n//Proj/Main/b') === `Files:\n[line hidden]\n//Proj/Main/b`, 'a single hidden line is marked')
		assert(await redactOne('//Proj/Main/a.cpp') === '//Proj/Main/a.cpp', 'a bare visible path is kept')
		assert(await redactOne('\n\n') === '\n\n', 'blank lines alone are left')
		const none = await makeRedactor(() => roots)([{message: '//Secret/a'}, {message: 'kept //Proj/Main/a'}])
		assert(none.length === 1 && none[0].message === 'kept //Proj/Main/a', 'hidden lines are dropped from the result')
	}

	testName = 'extra fields on a line pass through'
	{
		const out = await makeRedactor(() => roots)([{message: 'x //Secret/a', seq: 7, node: 'Main'} as any])
		assert(out[0].message === `x ${H}` && (out[0] as any).seq === 7 && (out[0] as any).node === 'Main', 'only the message changes')
	}

	testName = 'long and hostile messages'
	{
		const s = new LogStore()
		s.add({level: 'error', levelRank: 0, context: 'Test', bot: 'a',
			message: 'a'.repeat(20000) + '\nSTDERR:\n//Secret/long/path - error\nSTDIN:\nPassword: hunter2\n'})
		const stored = s.query({bot: 'a'}).entries[0].message
		const out = await redactOne(stored)
		assert(out !== null && !out.includes('hunter2') && !out.includes('Secret'), 'a capped message leaks neither stdin nor the hidden path')

		const started = Date.now()
		const dots = await redactOne(`x //Proj/Main/a${'.'.repeat(200000)}`)
		assert(dots !== null && dots.startsWith('x //Proj/Main/a') && Date.now() - started < 2000,
			`a long run of punctuation after a path is handled in linear time (${Date.now() - started}ms)`)

		const twice = await redactOne('e\nSTDIN:\nPassword: one\nSTDIN:\nPassword: two')
		assert(twice !== null && !twice.includes('Password'), 'a second STDIN section does not survive the first being cut')

		assert(await redactOne('x d:\\robo\\Robo_Main\\Engine\\a.cpp') === `x d:\\robo\\Robo_Main/${H}`, 'a lowercase workspace root is still recognised')
	}

	// Layer 2
	const makeSource =(opts: {user?: string | null | 'throw', levels?: {[p: string]: string | null}} = {}) => {
		const calls = {user: 0, level: [] as string[]}
		const source: ProtectionSource = {
			userFor: async () => {
				++calls.user
				if (opts.user === 'throw') throw new Error('lookup failed')
				return opts.user === undefined ? 'bob' : opts.user
			},
			level: async (_s, _u, p) => {
				calls.level.push(p)
				const found = (opts.levels || {})[p]
				return found === undefined ? 'read' : found
			},
			groupExists: async () => { throw new Error('no groups in this test') },
			groupLevel: async () => { throw new Error('no groups in this test') }
		}
		return {source, calls}
	}

	testName = 'perforce protections narrow what layer 1 allowed'
	{
		clearProtectionCaches()
		const {source, calls} = makeSource({levels: {'//Proj/Main/private/a': 'none', '//Proj/Main/b': 'list'}})
		const gate = createPathGate(source, 'bob')
		assert(await redactOne('x //Proj/Main/b', roots, gate) === 'x //Proj/Main/b', 'any level but none shows the path')
		assert(await redactOne('x //Proj/Main/private/a', roots, gate) === `x ${H}`, 'level none masks the path')
		assert(await redactOne('x //Secret/a', roots, gate) === `x ${H}`, 'layer 1 still applies')
		assert(!calls.level.some(p => p.includes('Secret')), 'perforce is never asked about a path layer 1 already refused')
		assert(await redactOne('x //Proj/Main/b#3 //Proj/Main/b#4', roots, gate) === 'x //Proj/Main/b#3 //Proj/Main/b#4', 'revisions of one file are one question')
		assert(calls.level.filter(p => p === '//Proj/Main/b').length === 1, 'a repeated path is asked about once')
	}

	testName = 'no perforce account and no default account hides the path'
	{
		clearProtectionCaches()
		const {source, calls} = makeSource({user: null})
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(source, 'contractor.bob')) === `x ${H}`, 'nothing to check against, so hidden')
		assert(calls.level.length === 0, 'no protects query is made')
	}

	testName = 'a viewer with no account is held to the default accounts they were given'
	{
		const table: {[user: string]: {[path: string]: string}} = {
			conUser: {'//Proj/Main/private': 'none'},
			c: {'//Proj/Main/x': 'none'}, f: {'//Proj/Main/x': 'read'}
		}
		const asked: string[] = []
		const build = (own: string | null | 'throw', defaults: string[], byServer = new Map([['default', defaults.map(d => `user:${d}`)]])) => {
			const {source} = makeSource({user: own})
			source.userFor = async (_s, who) => {
				if (own === 'throw' && who === 'bob') throw new Error('lookup failed')
				if (who === 'bob') return own
				return who === 'ghost' ? null : who
			}
			source.level = async (_s, u, p) => {
				asked.push(`${u}:${p}`)
				return (table[u] || {})[p] || 'read'
			}
			return createPathGate(source, 'bob', byServer)
		}

		clearProtectionCaches()
		let gate = build(null, ['conUser'])
		assert(await redactOne('x //Proj/Main/a', roots, gate) === 'x //Proj/Main/a', 'the default account can see it')
		assert(await redactOne('x //Proj/Main/private', roots, gate) === `x ${H}`, 'the default account cannot')
		assert(asked.every(a => a.startsWith('conUser:')), 'only the default account was asked about')

		assert(await redactOne('x //Proj/Main/a', roots, build(null, [])) === `x ${H}`, 'someone given no default account never borrows one that was cached for another viewer')

		clearProtectionCaches()
		asked.length = 0
		assert(await redactOne('x //Proj/Main/private', roots, build('bob', ['conUser'])) === 'x //Proj/Main/private', 'their own account decides when they have one')
		assert(asked.every(a => a.startsWith('bob:')), 'the default account is not consulted')

		clearProtectionCaches()
		asked.length = 0
		assert(await redactOne('x //Proj/Main/a', roots, build('throw', ['conUser'])) === `x ${H}`, 'a failed lookup of their own account does not fall back')
		assert(asked.length === 0, 'and nothing is asked')

		clearProtectionCaches()
		asked.length = 0
		assert(await redactOne('x //Proj/Main/a', roots, build(null, ['ghost'])) === `x ${H}`, 'a default account that does not exist is not used')
		assert(asked.length === 0, 'protects is not asked about a name that is not a user')
		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/a', roots, build(null, ['ghost', 'conUser'])) === 'x //Proj/Main/a', 'the real account beside it still counts')

		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/x', roots, build(null, ['c', 'f'])) === 'x //Proj/Main/x', 'any one of several default accounts is enough')
		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/x', roots, build(null, ['c'])) === `x ${H}`, 'a viewer who was only given the account that cannot see it does not see it')

		const onB = [toRoot('//Proj/Main/...', 'B')!]
		clearProtectionCaches()
		asked.length = 0
		assert(await redactOne('x //Proj/Main/a', onB, build(null, ['conUser'])) === `x ${H}`, 'an account given for the default server is not tried on another server')
		assert(asked.length === 0, 'and nothing is asked')
		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/a', onB, build(null, [], new Map([['B', ['user:conUser']]]))) === 'x //Proj/Main/a', 'the account given for that server is used')
		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/a', roots, build(null, [], new Map([['B', ['user:conUser']]]))) === `x ${H}`, 'and an account for server B does not cover the default server')
		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/a', roots, build(null, [], new Map([['default', ['conUser', 'admin:x', 'user:']]]))) === `x ${H}`,
			'an entry that is not user:<name> or group:<name> is ignored')

		const parsed = Session.p4UsersByServer(['default=a', 'B=b', 'B=c', 'junk', '=x'])
		assert(parsed.size === 2 && parsed.get('default')!.join() === 'a' && parsed.get('B')!.join() === 'b,c', 'entries are grouped by server and malformed ones dropped')
	}

	testName = 'a stand-in group is judged by its own protections'
	{
		const groups: {[g: string]: {[p: string]: string}} = { partners: {'//Proj/Main/private': 'none'} }
		const asked: string[] = []
		const build = (own: string | null, byServer: Map<string, string[]>, existing = ['partners']) => {
			const {source} = makeSource({user: own})
			source.userFor = async (_s, who) => who === 'bob' ? own : (who === 'ghost' ? null : who)
			source.level = async (_s, u, p) => { asked.push(`user ${u}:${p}`); return 'read' }
			source.groupExists = async (_s, g) => existing.includes(g)
			source.groupLevel = async (_s, g, p) => { asked.push(`group ${g}:${p}`); return (groups[g] || {})[p] || 'read' }
			return createPathGate(source, 'bob', byServer)
		}
		const partners = new Map([['default', ['group:partners']]])

		clearProtectionCaches()
		asked.length = 0
		let gate = build(null, partners)
		assert(await redactOne('x //Proj/Main/a', roots, gate) === 'x //Proj/Main/a', 'the group can see it')
		assert(await redactOne('x //Proj/Main/private', roots, gate) === `x ${H}`, 'the group cannot')
		assert(asked.length > 0 && asked.every(a => a.startsWith('group partners:')), 'only the group was asked about')

		clearProtectionCaches()
		asked.length = 0
		assert(await redactOne('x //Proj/Main/a', roots, build(null, partners, [])) === `x ${H}`, 'a group that does not exist is not used')
		assert(asked.length === 0, 'and protects is not asked')

		clearProtectionCaches()
		asked.length = 0
		assert(await redactOne('x //Proj/Main/private', roots, build('bob', partners)) === 'x //Proj/Main/private', 'their own account decides when they have one')
		assert(asked.every(a => a.startsWith('user bob:')), 'the group is not consulted')

		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/private', roots, build(null, new Map([['default', ['group:partners', 'user:conUser']]]))) === 'x //Proj/Main/private',
			'a group and a user together are any-of')

		clearProtectionCaches()
		const named = makeSource({user: null}).source
		named.groupExists = async (_s, g) => g === 'ghost'
		named.groupLevel = async () => 'read'
		named.level = async (_s, u) => { asked.push(`user ${u}`); return 'read' }
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(named, 'alice', new Map([['default', ['group:ghost']]]))) === 'x //Proj/Main/a',
			'alice is let in by the group ghost')
		asked.length = 0
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(named, 'group:ghost')) === `x ${H}` && asked.length === 0,
			`a viewer whose name looks like a group key does not inherit the group's cached lookup (${asked.join()})`)

		clearProtectionCaches()
		const {source: broken} = makeSource({user: null})
		broken.groupExists = async () => { throw new Error('boom') }
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(broken, 'bob', partners)) === `x ${H}`, 'a failed group lookup hides the path')
	}

	testName = 'a failed check hides the path'
	{
		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(makeSource({user: 'throw'}).source, 'bob')) === `x ${H}`, 'could not find the account')
		clearProtectionCaches()
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(makeSource({levels: {'//Proj/Main/a': null}}).source, 'bob')) === `x ${H}`, 'could not read the level')
		clearProtectionCaches()
		const throwing = makeSource().source
		throwing.level = async () => { throw new Error('boom') }
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(throwing, 'bob')) === `x ${H}`, 'a throwing lookup')
		clearProtectionCaches()
		const bad = async () => { throw new Error('gate broke') }
		assert(await redactOne('x //Proj/Main/a', roots, bad) === `x ${H}`, 'a throwing gate')
	}

	testName = 'perforce calls are never queued behind each other'
	{
		clearProtectionCaches()
		let open!: () => void
		const held = new Promise<void>(resolve => { open = resolve })
		let running = 0, peak = 0
		const slow = makeSource().source
		slow.level = async () => { peak = Math.max(peak, ++running); await held; --running; return 'read' }
		const paths = Array.from({length: 50}, (_, i) => `//Proj/Main/p${i}`)
		const pending = redactOne(paths.join(' '), roots, createPathGate(slow, 'bob'))
		await new Promise(resolve => setTimeout(resolve, 50))
		open()
		assert(await pending === paths.join(' '), 'every path is answered and shown')
		assert(peak === paths.length, `every Perforce call runs at once (${peak})`)
	}

	testName = 'a failed lookup is remembered briefly, not retried for every path'
	{
		clearProtectionCaches()
		const failing = makeSource({user: 'throw'})
		const gate = createPathGate(failing.source, 'bob')
		const out = await redactOne('//Proj/Main/a //Proj/Main/b //Proj/Main/c', roots, gate)
		assert(out === null || out === `${H} ${H} ${H}`, `every path stays hidden, got ${out}`)
		assert(failing.calls.user === 1, `one failed account lookup, not one per path (${failing.calls.user})`)
		await redactOne('//Proj/Main/d', roots, createPathGate(failing.source, 'bob'))
		assert(failing.calls.user === 1, 'a later request does not retry at once')

		const realNow = Date.now
		Date.now = () => realNow() + 31_000
		try {
			await redactOne('//Proj/Main/e', roots, createPathGate(failing.source, 'bob'))
			assert(failing.calls.user === 2, `the failure is forgotten after its short window (${failing.calls.user})`)
		}
		finally {
			Date.now = realNow
		}

		clearProtectionCaches()
		const nolevel = makeSource({levels: {'//Proj/Main/a': null}})
		await redactOne('x //Proj/Main/a', roots, createPathGate(nolevel.source, 'bob'))
		await redactOne('x //Proj/Main/a', roots, createPathGate(nolevel.source, 'bob'))
		assert(nolevel.calls.level.length === 1, `an unreadable level is not asked again at once (${nolevel.calls.level.length})`)
	}

	testName = 'protections are checked on the exact path, not a lowercased copy'
	{
		clearProtectionCaches()
		const {source} = makeSource({levels: {'//Proj/Main/Private/a': 'none', '//proj/main/private/a': 'read'}})
		const out = await redactOne('x //Proj/Main/Private/a //proj/main/private/a', roots, createPathGate(source, 'bob'))
		assert(out === `x ${H} //proj/main/private/a`, `the two spellings are judged separately, got ${out}`)
	}

	testName = 'a slow answer is waited for, not dropped'
	{
		const late = () => new Promise<boolean>(resolve => setTimeout(() => resolve(true), 200))
		assert(await makeRedactor(() => roots, late)([{message: 'x //Proj/Main/a'}]).then(l => l[0].message) === 'x //Proj/Main/a',
			'a path answered late is still shown')
	}

	testName = 'caching stops repeat questions'
	{
		clearProtectionCaches()
		const {source, calls} = makeSource()
		await redactOne('//Proj/Main/a //Proj/Main/b //Proj/Main/c', roots, createPathGate(source, 'bob'))
		assert(calls.level.length === 3, `one query per path (${calls.level.length})`)
		const again = await redactOne('//Proj/Main/a //Proj/Main/b //Proj/Main/c', roots, createPathGate(source, 'bob'))
		assert(again === '//Proj/Main/a //Proj/Main/b //Proj/Main/c' && calls.level.length === 3, 'the next request asks nothing new')
	}

	testName = 'an identity is only checked against its own account'
	{
		clearProtectionCaches()
		const {source: s1} = makeSource({user: 'alice', levels: {'//Proj/Main/a': 'none'}})
		const {source: s2} = makeSource({user: 'carol'})
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(s1, 'alice')) === `x ${H}`, 'alice is refused')
		assert(await redactOne('x //Proj/Main/a', roots, createPathGate(s2, 'carol')) === 'x //Proj/Main/a', "carol does not inherit alice's cached refusal")
	}

	testName = 'end to end: each tag set sees its own paths in its own bots'
	{
		const bots = [
			bot('PUBLIC', 'all', {Main: '//Proj/Main/...', Dev: '//Proj/Dev/...'}),
			bot('Restricted', ['fte'], {Main: '//Secret/Main/...'})
		]
		const store = new LogStore()
		const add = (message: string, b: string, node = 'Main') => store.add({level: 'info', levelRank: 2, context: 'T', message, bot: b, node})
		add('merging //Proj/Main/a and //Secret/Main/b', 'PUBLIC')
		add('//Secret/Main/only-a-path', 'PUBLIC')
		add('merging //Secret/Main/b and //Proj/Main/a', 'Restricted')
		store.add({level: 'info', levelRank: 2, context: 'T', message: 'server //Secret/Main/z //Proj/Main/z'})

		const view = async (t: string[], params: {[k: string]: string}) => {
			const tags = new Set(t)
			const r = await queryLogs(store, bots, tags, params, viewerRedactor(bots, tags))
			return r.ok ? r.result.entries.map(e => e.message) : [`${r.statusCode}`]
		}
		assert((await view([], {bot: 'PUBLIC'})).join('|') === `merging //Proj/Main/a and ${H}`, 'no tags: the secret path is masked and the bare-path line is hidden')
		assert((await view(['fte'], {bot: 'PUBLIC'})).join('|') === `merging //Proj/Main/a and ${H}`, 'a bot\'s lines are matched only against its own roots, even when another bot opens the path')
		assert((await view(['fte'], {bot: 'Restricted'})).join('|') === `merging //Secret/Main/b and ${H}`, 'fte reads the fte bot, with only its own roots open')
		assert((await view([], {bot: 'Restricted'})).join('|') === '400', 'no tags are refused the fte bot as if it did not exist')
		assert((await view(['admin'], {server: 'true'})).join('|') === 'server //Secret/Main/z //Proj/Main/z', 'admin is never masked, even without the fte tag')
		assert((await view(['admin'], {bot: 'PUBLIC'})).join('|') === 'merging //Proj/Main/a and //Secret/Main/b|//Secret/Main/only-a-path', 'nor on a bot\'s lines')
		assert((await view(['admin'], {bot: 'Restricted'})).join('|') === '400', 'but admin still only sees the bots its tags allow')
		let built = false
		await viewerRedactor(bots, new Set(['admin']), undefined, () => { built = true; return async () => false })([{message: 'x //Proj/Main/a'}])
		assert(!built, 'and perforce is never asked about an admin')
		assert((await view(['fte'], {})).join('|') === `merging //Proj/Main/a and ${H}|merging //Secret/Main/b and ${H}`,
			'the all-bots view judges each line by its own bot')
	}

	testName = 'a root path on two servers must pass on both'
	{
		const twoServers = [bot('X', 'all', {Main: '//Proj/Main/...'}, 'A'), bot('Y', 'all', {Main: '//Proj/Main/...'}, 'B')]
		const both: LogBot = { branchGraph: { botname: 'Both', branches: [
			...twoServers[0].branchGraph.branches, { ...twoServers[1].branchGraph.branches[0], name: 'Mirror' }] } }
		const store = new LogStore()
		store.add({level: 'info', levelRank: 2, context: 'T', message: 'x //Proj/Main/a', bot: 'X'})
		store.add({level: 'info', levelRank: 2, context: 'T', message: 'x //Proj/Main/a', bot: 'Both'})
		const asked: string[] = []
		const gateFor = (allow: {[server: string]: boolean}) => async (serverID: string | undefined, p: string) => {
			asked.push(`${serverID}:${p}`)
			return !!allow[serverID || 'default']
		}
		const view = async (b: string, allow: {[server: string]: boolean}) => {
			asked.length = 0
			const bots = [...twoServers, both]
			const r = await queryLogs(store, bots, new Set(), {bot: b}, makeRedactor(allowedRoots(bots, new Set()), gateFor(allow)))
			return r.ok ? r.result.entries.map(e => e.message).join('|') : `${r.statusCode}`
		}
		assert(await view('X', {A: true, B: false}) === 'x //Proj/Main/a' && asked.join() === 'A://Proj/Main/a',
			`bot X is judged on its own server only, even though bot Y has the same root on B (${asked.join()})`)
		assert(await view('X', {A: false, B: true}) === `x ${H}`, 'and a grant on the other bot\'s server does not help')
		assert(await view('Both', {A: true, B: true}) === 'x //Proj/Main/a' && asked.slice().sort().join() === 'A://Proj/Main/a,B://Proj/Main/a',
			`a bot with the root on both servers asks both (${asked.join()})`)
		assert(await view('Both', {A: true, B: false}) === `x ${H}`, 'and hides the path unless both allow it')
		assert(await view('Both', {A: false, B: true}) === `x ${H}`, 'in either order')

		const nested: LogBot = { branchGraph: { botname: 'Nested', branches: [
			{ ...twoServers[0].branchGraph.branches[0] },
			{ name: 'Wide', visibility: 'all', flowsTo: [], rootPath: '//Proj/...', config: {streamServer: 'B'} }] } }
		store.add({level: 'info', levelRank: 2, context: 'T', message: 'x //Proj/Main/a', bot: 'Nested'})
		const nestedView = async (allow: {[server: string]: boolean}) => {
			asked.length = 0
			const bots = [nested]
			const r = await queryLogs(store, bots, new Set(), {bot: 'Nested'}, makeRedactor(allowedRoots(bots, new Set()), gateFor(allow)))
			return r.ok ? r.result.entries.map(e => e.message).join('|') : `${r.statusCode}`
		}
		assert(await nestedView({A: true, B: false}) === `x ${H}` && asked.slice().sort().join() === 'A://Proj/Main/a,B://Proj/Main/a',
			`a shorter root on another server still has to pass (${asked.join()})`)
		assert(await nestedView({A: true, B: true}) === 'x //Proj/Main/a', 'and both passing shows it')

		store.add({level: 'info', levelRank: 2, context: 'T', message: 'x //Proj/Main/...@5', bot: 'Nested'})
		assert(await nestedView({A: true, B: false}) === `x ${H}|x ${H}` && asked.includes('B://Proj/Main/...'),
			`a root on one server that is only under a root on the other is still asked about there (${asked.join()})`)

		const rootStore = new LogStore()
		rootStore.add({level: 'info', levelRank: 2, context: 'T', message: 'x //Proj/Main/...', bot: 'Both'})
		asked.length = 0
		const bothBots = [...twoServers, both]
		const r = await queryLogs(rootStore, bothBots, new Set(), {bot: 'Both'}, makeRedactor(allowedRoots(bothBots, new Set()), gateFor({})))
		assert(r.ok && r.result.entries.map(e => e.message).join() === 'x //Proj/Main/...' && asked.length === 0,
			`the root on both servers is shown without asking either (${asked.join()})`)
	}

	testName = 'a branch root itself skips the perforce check'
	{
		clearProtectionCaches()
		const {source, calls} = makeSource({levels: {'//Proj/Main': 'none', '//Proj/Main/...': 'none', '//Proj/Main/': 'none', '//Proj/Main/a': 'none', '//proj/main/...': 'none'}})
		const gate = createPathGate(source, 'bob')
		assert(await redactOne('x //Proj/Main/...@12 //Proj/Main/ //Proj/Main', roots, gate) === 'x //Proj/Main/...@12 //Proj/Main/ //Proj/Main',
			'the root, with or without /... and a revision, is shown')
		assert(calls.level.length === 0 && calls.user === 0, `perforce is not asked (${calls.level.join()})`)
		assert(await redactOne('x //Proj/Main/a', roots, gate) === `x ${H}`, 'a path below the root is still checked')
		assert(await redactOne('x //proj/main/...', roots, gate) === `x ${H}`, 'another spelling of the root is checked like any other path')
	}

	testName = 'a bot\'s gate and branchmap files are shown without the perforce check'
	{
		const withGate = (name: string, visibility: string | string[], gatePath: string): LogBot => {
			const b = bot(name, visibility, {Main: `//${name}/Main/...`})
			b.branchGraph.branches[0].edgeProperties = new Map([['DEV', {lastGoodCLPath: gatePath}], ['REL', {lastGoodCLPath: 12}]])
			b.filename = `${name.toLowerCase()}.branchmap.json`
			return b
		}
		const bots = [withGate('Fn', 'all', '//Cfg/gates/fn.json'), withGate('Secret', 'none', '//Cfg/gates/secret.json')]
		const store = new LogStore()
		const lines = [
			'print -q //Cfg/gates/fn.json',
			'print -q //Cfg/gates/fn.json#3',
			'print -q //Cfg/data/fn.branchmap.json',
			'print -q //Cfg/gates/other.json',
			'print -q //Cfg/gates/fn.json/x',
			'print -q //cfg/gates/fn.json',
			'print -q //Cfg/gates/secret.json',
			'print -q //Cfg/data/secret.branchmap.json'
		]
		for (const message of lines) {
			store.add({level: 'info', levelRank: 2, context: 'T', message, bot: 'Fn'})
		}
		const asked: string[] = []
		const refuse = async (_s: string | undefined, p: string) => { asked.push(p); return false }
		const r = await queryLogs(store, bots, new Set(), {bot: 'Fn'}, makeRedactor(allowedRoots(bots, new Set(), '//Cfg/data'), refuse))
		const out = r.ok ? r.result.entries.map(e => e.message) : []
		assert(out.slice(0, 3).join('|') === lines.slice(0, 3).join('|'), `the gate file, with a revision, and the branchmap file are shown (${out.join('|')})`)
		assert(out.slice(3).every(m => m === `print -q ${H}`) && out.length === lines.length,
			'a sibling, a path below the file, and another bot\'s or a hidden bot\'s files are not')
		assert(asked.join() === '//cfg/gates/fn.json', `only another spelling of the file goes to perforce (${asked.join()})`)
		const noRoot = await queryLogs(store, bots, new Set(), {bot: 'Fn'}, makeRedactor(allowedRoots(bots, new Set()), refuse))
		assert(noRoot.ok && noRoot.result.entries[2].message === `print -q ${H}`, 'with no branchmap root configured, branchmap files are not allowed')

		const folderStore = new LogStore()
		const folderLines = ['sync //Cfg/data/...@77', 'sync //Cfg/data/secret.branchmap.json', 'sync //Cfg/data', 'sync //Cfg/data/sub/...']
		for (const message of folderLines) {
			folderStore.add({level: 'info', levelRank: 2, context: 'T', message})
			folderStore.add({level: 'info', levelRank: 2, context: 'T', message, bot: 'Fn'})
		}
		asked.length = 0
		const redact = makeRedactor(allowedRoots(bots, new Set(), '//Cfg/data'), refuse)
		const server = await queryLogs(folderStore, bots, new Set(['admin']), {server: 'true'}, redact)
		assert(server.ok && server.result.entries.map(e => e.message).join('|') === `sync //Cfg/data/...@77|sync ${H}|sync ${H}|sync ${H}` && asked.length === 0,
			`a server line may show the branchmap folder's /... and nothing else in it (${server.ok && server.result.entries.map(e => e.message).join('|')})`)
		const botLines = await queryLogs(folderStore, bots, new Set(), {bot: 'Fn'}, redact)
		assert(botLines.ok && botLines.result.entries[0].message === `sync ${H}`, 'a bot\'s line may not')
	}

	testName = 'a wildcard path is hidden unless it only ends in /...'
	{
		const open = async () => true
		assert(await redactOne('x //Proj/Main/.../Codename*', roots, open) === `x ${H}`, 'a wildcard in the middle is hidden')
		assert(await redactOne('x //Proj/Main/Code*/a', roots, open) === `x ${H}`, 'a star is hidden')
		assert(await redactOne('x //Proj/Main/Engine/...', roots, open) === 'x //Proj/Main/Engine/...', 'a trailing /... is judged normally')
	}

	testName = 'anchor: the log formats the redactor depends on still exist in perforce.ts'
	{
		const candidates = [
			path.resolve(__dirname, '../../src/common/perforce.ts'),
			path.resolve(process.cwd(), 'src/common/perforce.ts')
		]
		const file = candidates.find(f => fs.existsSync(f))
		if (!file) {
			logger.warn('LogRedact anchor guard skipped: perforce.ts source not found next to the build')
		}
		else {
			const source = fs.readFileSync(file, 'utf8')
			const anchors = [
				'`  cmd: ${p4exe} ${args.join(\' \')} `',
				'(from ${options.cwd})',
				'"Command Completed: "',
				'"P4 Error: "',
				'"STDIN:\\n"',
				'`-> Writing to p4 stdin:\\n${opts.stdin}`',
				'=== SUBMIT FAIL ===',
				"'-zprog=robomerge'",
				'Command still running after'
			]
			for (const anchor of anchors) {
				assert(source.includes(anchor),
					`perforce.ts no longer contains ${anchor}. Check log-redact.ts and these tests still cover the new wording.`)
			}
			const rootDir = source.match(/function getRootDirectoryForBranch[\s\S]*?return ([^\n]*)\n/)
			assert(!!rootDir && rootDir[1].includes('d:/ROBO/') && rootDir[1].includes('/src/'),
				'workspace directories moved: update WORKSPACE_PATH in log-redact.ts')
		}
	}

	testName = 'suffixes that are not a revision hide the path'
	{
		assert(await redactOne('x //Proj/Main/a@label') === `x ${H}`, 'a label suffix is masked')
		assert(await redactOne('x //Proj/Main/a@someclient') === `x ${H}`, 'a client suffix is masked')
		assert(await redactOne('x //Proj/Main/a#x/../Secret') === `x ${H}`, 'a smuggled parent segment is masked')
		assert(await redactOne('x //Proj/Main/a#3') === 'x //Proj/Main/a#3', 'a revision is kept')
		assert(await redactOne('x //Proj/Main/a@123') === 'x //Proj/Main/a@123', 'a changelist is kept')
		assert(await redactOne('x //Proj/Main/a#head') === 'x //Proj/Main/a#head', '#head is kept')
		assert(await redactOne('x //Proj/Main/a@2026/01/02') === 'x //Proj/Main/a@2026/01/02', 'a date is kept')
	}

	testName = 'slashes escaped by JSON do not hide a path'
	{
		const BS = String.fromCharCode(92)
		const escaped = (p: string) => p.split('/').join(BS + '/')
		assert(await redactOne('x ' + escaped('//Proj/Secret/a')) === `x ${H}`, 'an escaped path outside the roots is masked')
		assert(await redactOne('x ' + escaped('//Proj/Main/a.cpp')) === 'x //Proj/Main/a.cpp', 'an escaped visible path is shown unescaped')
	}

	if (fails === 0) {
		logger.info(`LogRedact tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`LogRedact tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
