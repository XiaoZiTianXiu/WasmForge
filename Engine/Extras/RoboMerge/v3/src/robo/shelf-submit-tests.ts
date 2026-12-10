// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from '../common/logger'
import { DescribeResult } from '../common/perforce'
import { ShelfSubmitResult } from './branch-interfaces'
import { IPC } from './ipc'
import { canSubmitShelfAs, checkShelfDescription, checkShelfOwnerName, checkShelfSubmitBlockage, checkUnshelvedShelf, perforceRefusal, refusedFiles, SHELF_SUBMIT_AS_TAG,
	shelfAsMergeDescription, shelfAsUserDescription, shelfSubmitUnavailable } from './shelf-submit'
import { nodesHolding, nodesParsing } from './shelf-submit-as-user'
import { parseDescription } from './targets'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

const ROOT = '//Test/Target/...'

function shelf(overrides: Partial<DescribeResult>): DescribeResult {
	return {
		user: 'resolver',
		status: 'pending',
		description: 'Resolve\n',
		path: '//Test/Target/...',
		entries: [{ depotFile: '//Test/Target/a.txt', action: 'edit', rev: 3, type: 'text' }],
		date: null,
		...overrides
	}
}

// One node whose bot answers submit_shelf with whatever the test sets
function fakeRobo(answer: { result: ShelfSubmitResult | null, calls: number }) {
	const bot: any = {
		isRunning: true,
		submitShelf: async () => {
			++answer.calls
			return answer.result
		}
	}
	const branch = { parent: { botname: 'BOT' }, name: 'Source', displayName: 'Source', visibility: 'all', isMonitored: true, bot }
	const graph = { branches: [branch], getBranch: (name: string) => name.toUpperCase() === 'SOURCE' ? branch : undefined }
	return { getBranchGraph: (name: string) => name.toUpperCase() === 'BOT' ? graph : null, graphBots: new Map(), VERSION_STRING: 'test' } as any
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('ShelfSubmit')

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

	// ---- R1: every edge takes a shelf unless it has disallowShelfSubmit ----
	testName = 'which edges take a shelf'
	const unavailable = (overrides: object) => shelfSubmitUnavailable({ target: 'Target', disallowed: false, approval: false, crossServer: false, ...overrides })
	assert(unavailable({}) === null, 'an edge takes a shelf by default')
	assert(/not allowed on Target/.test(unavailable({ disallowed: true }) || ''), 'disallowShelfSubmit turns it off')
	assert(/across servers/.test(unavailable({ crossServer: true }) || ''), 'a cross-server edge is refused')
	assert(/approval gate/.test(unavailable({ approval: true }) || ''), 'an approval-gated edge is refused')

	// ---- R2: a blockage a shelf can clear (SHELF_SUBMIT_KINDS), on this CL ----
	testName = 'blockage checks'
	const blockage = (overrides: object) => checkShelfSubmitBlockage({
		cl: 100, target: 'Target', blocked: true, blockageCl: 100, conflictKind: 'Merge conflict', ...overrides })
	for (const kind of ['Merge conflict', 'Exclusive check-out', 'Commit failure', 'Stomp backout restore needed', 'Integration error'] as const) {
		assert(blockage({ conflictKind: kind }) === null, `a '${kind}' on the CL is accepted`)
	}
	assert(/not blocked/.test(blockage({ blocked: false, blockageCl: undefined, conflictKind: undefined })!), 'an unblocked edge is refused')
	assert(/does not match blockage change CL "99"/.test(blockage({ blockageCl: 99 })!), 'a different blocked CL is refused')
	for (const kind of ['Approval required', 'Syntax error', 'Blocked', 'Disallowed files', 'Unit Test error', 'Transfer error'] as const) {
		assert(/a shelf can only resolve 'Merge conflict'/.test(blockage({ conflictKind: kind }) || ''), `a '${kind}' blockage is refused`)
	}
	assert(/an unrecorded failure/.test(blockage({ conflictKind: undefined })!), 'a blockage with no conflict record is refused')

	// ---- R3: the shelf itself ----
	testName = 'shelf description checks'
	assert(checkShelfDescription(shelf({}), 200, ROOT) === null, 'a valid shelf is accepted, whatever its description says')
	assert(/does not exist/.test(checkShelfDescription(null, 200, ROOT)!), 'a missing CL is refused')
	assert(/not a pending changelist/.test(checkShelfDescription(shelf({ status: 'submitted' }), 200, ROOT)!), 'a submitted CL is refused')
	assert(/no shelved files/.test(checkShelfDescription(shelf({ entries: [] }), 200, ROOT)!), 'an empty shelf is refused')
	const outside = checkShelfDescription(shelf({ entries: [
		{ depotFile: '//Test/Target/a.txt', action: 'edit', rev: 1, type: 'text' },
		{ depotFile: '//Test/TargetOther/b.txt', action: 'edit', rev: 1, type: 'text' }] }), 200, ROOT)
	assert(!!outside && /has 1 file\(s\) outside/.test(outside) && !outside.includes('TargetOther'),
		`files outside the target are counted, not named (the shelf could be anyone's): ${outside}`)
	assert(checkShelfDescription(shelf({ entries: [{ depotFile: '//test/target/A.txt', action: 'edit', rev: 1, type: 'text' }] }), 200, ROOT) === null,
		'the target check ignores case')

	testName = 'the unshelved shelf'
	const check = (overrides: any) => checkUnshelvedShelf({ cl: 100, shelfCl: 200, notIntegrated: [], unshelvedCount: 5, shelvedCount: 5, ...overrides })
	const leftOut = check({ shelvedCount: 7 })
	assert(!!leftOut && /2 file\(s\) in shelf CL 200 could not be unshelved/.test(leftOut), `shelved files the workspace left out are refused: ${leftOut}`)
	assert(check({}) === null, 'a whole shelf that integrates all of the CL is taken: whether it is current is Perforce\'s to say at submit')
	const notIntegrated = check({ notIntegrated: ['//Test/Target/other.txt'] })
	assert(!!notIntegrated && /does not integrate all of CL 100/.test(notIntegrated) && notIntegrated.includes('//Test/Target/other.txt'),
		`a file the shelf did not integrate is named: ${notIntegrated}`)
	const both = check({ notIntegrated: ['x'], shelvedCount: 6 })
	assert(!!both && both.split('\n').length === 2, 'every problem is reported')
	const many = check({ notIntegrated: Array.from({ length: 25 }, (_, i) => `//Test/Target/f${i}.txt`) })
	assert(!!many && many.includes('f19.txt') && !many.includes('f20.txt') && many.endsWith('and 5 more'),
		`a long list is cut short, as it is stored and DM'd: ${many}`)

	testName = "Perforce's refusal, as recorded"
	const trigger = perforceRefusal(200, [
		"Submit validation failed -- fix problems then use 'p4 submit -c 4242'.",
		"'check-includes' validation failed: D:\\RoboMerge\\ws\\ROBOMERGE_X\\Engine\\a.cpp(12): missing copyright header",
		'  File "/p4/common/bin/triggers/check.py", line 88, in main',
		'see \\\\buildshare\\triggers\\check.log',
		'ROBOMERGE_X has a stale lock'
	].join('\n'), 'ROBOMERGE_X')
	assert(trigger.startsWith('Perforce refused to submit shelf CL 200:') && trigger.includes('Submit validation failed')
		&& trigger.includes("'check-includes' validation failed:") && trigger.includes('missing copyright header'),
		`a trigger's refusal keeps Perforce's words and the trigger's reason: ${trigger}`)
	assert(trigger.includes("'check-includes' validation failed: [path on RoboMerge's machine](12): missing copyright header"),
		`a local path is replaced whole, workspace name and all: ${trigger}`)
	assert(!trigger.includes("p4 submit -c") && !trigger.includes('D:\\') && !trigger.includes('\\\\buildshare') && !trigger.includes('/p4/common'),
		`p4's resubmit hint and paths on RoboMerge's (or the trigger's) machine are replaced: ${trigger}`)
	assert(!trigger.includes('ROBOMERGE_X') && trigger.includes("RoboMerge's workspace has a stale lock"), `RoboMerge's workspace isn't named: ${trigger}`)
	assert(!/sync its files, resolve, reshelve/.test(trigger), `a trigger's refusal isn't mistaken for the target moving on: ${trigger}`)

	// fstat as Perforce gives it after the failed submit: workRev already moved to head for the scheduled
	// resolve, haveRev still the revision shelved against; an add's workRev is the revision it would become
	const afterFailedSubmit = [
		{ depotFile: '//Test/Target/b.txt', action: 'edit', haveRev: '6', workRev: '7', headRev: '7', headAction: 'edit' },
		{ depotFile: '//Test/Target/same.txt', action: 'edit', haveRev: '3', workRev: '3', headRev: '3', headAction: 'edit' },
		{ depotFile: '//Test/Target/kept-deleted.txt', action: 'delete', haveRev: '5', workRev: '5', headRev: '5', headAction: 'delete' },
		{ depotFile: '//Test/Target/new.txt', action: 'branch', workRev: '1', headRev: '1', headAction: 'add' },
		{ depotFile: '//Test/Target/readded.txt', action: 'add', workRev: '4', headRev: '4', headAction: 'add' },
		{ depotFile: '//Test/Target/fresh.txt', action: 'add', workRev: '1' },
		{ depotFile: '//Test/Target/back.txt', action: 'add', workRev: '4', headRev: '3', headAction: 'delete' },
		{ depotFile: '//Test/Target/gone-since.txt', action: 'edit', haveRev: '3', workRev: '4', headRev: '4', headAction: 'delete' }
	]
	const files = refusedFiles(afterFailedSubmit, ['//Test/Target/c.txt'])
	assert(files.stale.join('|') === '//Test/Target/b.txt (shelved at #6, target at #7)|//Test/Target/new.txt (now exists at #1)'
		+ '|//Test/Target/readded.txt (now exists at #4)|//Test/Target/gone-since.txt (shelved at #3, target at #4)',
		`the files the target moved on from are named; a file kept deleted, a fresh add and a re-add over a delete aren't: ${files.stale.join('|')}`)
	const stale = perforceRefusal(200, "Out of date files must be resolved or reverted.\nSubmit failed -- fix problems above then use 'p4 submit -c 4242'.", 'ROBOMERGE_X', files)
	assert(stale.includes('Out of date files must be resolved') && stale.includes('Out of date against the target: //Test/Target/b.txt (shelved at #6, target at #7)')
		&& stale.includes('Still to resolve: //Test/Target/c.txt') && /sync its files, resolve, reshelve, and ask again/.test(stale)
		&& !stale.includes('p4 submit -c'), `an out-of-date refusal names the files and says what to do: ${stale}`)
	const pending = perforceRefusal(200, "Merges still pending -- use 'resolve' to merge files.")
	assert(pending.includes('Merges still pending') && !pending.includes("use 'resolve'") && /reshelve/.test(pending),
		`p4's advice about RoboMerge's changelist is replaced by the resolver's: ${pending}`)
	assert(/no reason RoboMerge can show/.test(perforceRefusal(200, '\n  \n')), 'an empty refusal still says something')
	const long = perforceRefusal(200, Array.from({ length: 30 }, (_, i) => `//Test/Target/f${i}.txt - locked by someone`).join('\n'))
	assert(long.includes('f19.txt') && !long.includes('f20.txt') && long.includes('and 10 more line(s)'), `a long refusal is cut short: ${long}`)
	const huge = perforceRefusal(200, 'x'.repeat(10000))
	assert(huge.length < 4200 && huge.endsWith('...'), `a huge refusal is capped: ${huge.length}`)
	const hugeStale = perforceRefusal(200, 'Out of date files must be resolved or reverted. ' + 'x'.repeat(10000), undefined, files)
	assert(hugeStale.length < 5000 && /sync its files, resolve, reshelve/.test(hugeStale) && hugeStale.includes('b.txt (shelved at #6'),
		`the cap leaves RoboMerge's own lines in: ${hugeStale.slice(-300)}`)
	const paths = perforceRefusal(200, [
		'see https://host/path/x?y=1 and/or 1/2 files',
		'<D:\\x\\y.cpp> [/opt/x/y] (D:\\x\\z.cpp)',
		'//ROBOMERGE_X/Engine/a.cpp - locked'
	].join('\n'), 'ROBOMERGE_X')
	assert(paths.includes('see https://host/path/x?y=1 and/or 1/2 files'), `URLs and ordinary slashes are left alone: ${paths}`)
	assert(paths.includes("<[path on RoboMerge's machine]> [[local path]] ([path on RoboMerge's machine])"), `bracketed local paths are replaced: ${paths}`)
	assert(paths.includes("//RoboMerge's workspace/Engine/a.cpp - locked"), `a client path names the workspace generically: ${paths}`)

	// The submitted CL flows on: its new tags must parse, not raise "Unknown command"
	testName = 'the resolve tag is a known robomerge tag'
	const parsed = parseDescription('Fix\n#ROBOMERGE-CONFLICT resolved by ART (v2)\n', {
		isDefaultBot: true, graphBotName: 'BOT', cl: 300, aliasesUpper: [], macros: {}, logger })
	assert(parsed.errors.length === 0, `the resolve tag must not be a syntax error: ${parsed.errors.join('; ')}`)
	assert(!parsed.descFinal.some(line => /ROBOMERGE-CONFLICT/.test(line)), 'and it is not carried into further merges')

	// ---- R4: 403 only for an authorization failure ----
	testName = 'submit_shelf op status codes'
	const answer: { result: ShelfSubmitResult | null, calls: number } = { result: null, calls: 0 }
	const ipc = new IPC(fakeRobo(answer))
	const op = (query: { [key: string]: string }) => ipc.handle({ name: 'doNodeOp',
		args: ['BOT', 'Source', 'submit_shelf', { who: 'resolver.bot', tags: 'fte', cl: '100', target: 'Target', shelfCl: '200', ...query }] })

	answer.result = { success: false, message: 'resolver.bot may not act on blockages to Target', code: 'forbidden' }
	assert((await op({})).statusCode === 403, 'an authorization failure is a 403')
	answer.result = { success: false, message: 'Shelf CL 200 does not exist' }
	const refused = await op({})
	assert(refused.statusCode === 400 && refused.message === 'Shelf CL 200 does not exist', 'any other refusal is a 400 with the reason')
	answer.result = { success: true, message: 'Shelf 200 is queued to submit CL 100 to Target' }
	const queued = await op({})
	assert(queued.statusCode === 200 && queued.message === answer.result.message, 'a queued request is a 200 with the message')

	let passedResolvedBy: any = 'unset'
	const fake = fakeRobo(answer)
	fake.getBranchGraph('BOT').getBranch('Source').bot.submitShelf = async (...args: any[]) => {
		passedResolvedBy = args[6]
		return answer.result
	}
	const forwarding = new IPC(fake)
	await forwarding.handle({ name: 'doNodeOp', args: ['BOT', 'Source', 'submit_shelf',
		{ who: 'resolver.bot', tags: 'fte', cl: '100', target: 'Target', shelfCl: '200', resolvedBy: 'ART' }] })
	assert(passedResolvedBy === 'ART', `resolvedBy reaches the bot, saw ${passedResolvedBy}`)
	await forwarding.handle({ name: 'doNodeOp', args: ['BOT', 'Source', 'submit_shelf',
		{ who: 'resolver.bot', tags: 'fte', cl: '100', target: 'Target', shelfCl: '200', resolvedBy: '' }] })
	assert(passedResolvedBy === undefined, 'an empty resolvedBy is no resolvedBy')

	answer.calls = 0
	assert((await op({ shelfCl: 'x' })).statusCode === 400, 'a non-numeric shelfCl is a 400')
	assert((await op({ shelfCl: '12 34' })).statusCode === 400, 'a typo that starts with a number is not that number')
	assert((await op({ cl: '100abc' })).statusCode === 400, 'nor is a cl with trailing junk')
	assert((await op({ target: '' })).statusCode === 400, 'a missing target is a 400')
	assert(answer.calls === 0, 'bad parameters never reach the bot')

	// ---- submit_shelf_as ----
	testName = 'submit_shelf_as unshelved checks'
	assert(checkUnshelvedShelf({ shelfCl: 200, unshelvedCount: 5, shelvedCount: 5 }) === null,
		'with no CL there is nothing to integrate')
	const asUserLeftOut = checkUnshelvedShelf({ shelfCl: 200, unshelvedCount: 4, shelvedCount: 5 })
	assert(!!asUserLeftOut && /could not be unshelved/.test(asUserLeftOut), `a shelved file the workspace left out is still refused: ${asUserLeftOut}`)

	testName = 'submit_shelf_as permission and user'
	assert(canSubmitShelfAs(new Set(['fte', SHELF_SUBMIT_AS_TAG])) && canSubmitShelfAs(new Set(['admin'])), 'the shelfsubmit tag or admin may')
	assert(!canSubmitShelfAs(new Set(['fte'])), 'branch access alone may not')
	assert(checkShelfOwnerName('some.user') === null && checkShelfOwnerName('svc-build_1') === null, 'plain user names are accepted')
	for (const bad of ['', 'two words', 'a...', 'a..b','a\n#ROBOMERGE-OWNER: x', '-flag', 'x'.repeat(65)]) {
		assert(checkShelfOwnerName(bad) !== null, `"${bad}" is refused`)
	}

	testName = 'submit_shelf_as description'
	const asUserDescription = shelfAsUserDescription('Fix the build\n#ROBOMERGE-OWNER: someone\n #robomerge-author: other\n' +
		'#ROBOMERGE-SOURCE: CL 1 in //Test/Other/...\n#ROBOMERGE: #disregardexcludedauthors\n#jira UE-1\n', 'some.user', 'art.agent')
	assert(asUserDescription === 'Fix the build\n#ROBOMERGE: #disregardexcludedauthors\n#jira UE-1\n' +
		'#ROBOMERGE-AUTHOR: some.user\n#ROBOMERGE-SUBMITTED-BY: art.agent\n',
		`robomerge tags are replaced, commands and other tags kept: ${JSON.stringify(asUserDescription)}`)
	const asUserParsed = parseDescription(asUserDescription, {
		isDefaultBot: true, graphBotName: 'BOT', cl: 301, aliasesUpper: [], macros: {}, logger })
	assert(asUserParsed.errors.length === 0, `the submitted-by tag must not be a syntax error: ${asUserParsed.errors.join('; ')}`)
	assert(!asUserParsed.descFinal.some(line => /ROBOMERGE-SUBMITTED-BY/.test(line)), 'and it is not carried into further merges')

	testName = 'the merge takes the shelf\'s description'
	const fromShelf = shelfAsMergeDescription('\r\nFix the build\r\n#ROBOMERGE-SOURCE: CL 1 in //Test/Other/...\r\n#ROBOMERGE-AUTHOR: other\r\n' +
		'#ROBOMERGE[BOT]: -Other\r\n#rb someone\r\n\r\n')
	assert(fromShelf === 'Fix the build\n#rb someone', `every #ROBOMERGE line and the line ends go, the rest is kept: ${JSON.stringify(fromShelf)}`)
	assert(shelfAsMergeDescription('#ROBOMERGE-AUTHOR: other\n') === null, 'a shelf with only robomerge lines falls back to the source text')
	assert(shelfAsMergeDescription('') === null, 'so does one with no description')

	testName = 'submit_shelf_as refusals'
	const asUserOp = (query: { [key: string]: string }) => ipc.handle({ name: 'submitShelfAs',
		args: [{ who: 'art.agent', tags: 'fte', shelfCl: '200', user: 'some.user', ...query }] })
	const notAllowed = await asUserOp({})
	assert(notAllowed.statusCode === 403 && /not authorized/.test(notAllowed.message), `no shelfsubmit tag is a 403: ${notAllowed.statusCode}`)
	assert((await asUserOp({ tags: `fte,${SHELF_SUBMIT_AS_TAG}`, shelfCl: '12 34' })).statusCode === 400, 'a malformed shelfCl is a 400')
	assert((await asUserOp({ tags: `fte,${SHELF_SUBMIT_AS_TAG}`, user: '' })).statusCode === 400, 'a missing user is a 400')
	assert((await asUserOp({ tags: `fte,${SHELF_SUBMIT_AS_TAG}`, serverId: 'nosuchserver' })).statusCode === 400, 'an unknown server is a 400')
	assert((await ipc.handle({ name: 'submitShelfAs', args: [{ who: 'art.agent', shelfCl: '200', user: 'some.user' }] })).statusCode === 400,
		'a query without the caller\'s tags is refused')

	testName = 'submit_shelf_as finds the stream'
	const node = (name: string, rootPath: string, overrides: object = {}) => ({ name, rootPath, stream: rootPath.slice(0, -4), visibility: ['fte'],
		config: { streamServer: undefined }, ...overrides })
	const bots: any[] = [{ branchGraph: { branches: [
		node('Main', '//Test/Main/...'),
		node('Sub', '//Test/Main/Engine/...'),
		node('Hidden', '//Test/Hidden/...', { visibility: ['admin'] }),
		node('Other', '//Test/Other/...', { config: { streamServer: 'other' } }),
		node('NoStream', '//Test/Plain/...', { stream: undefined })
	] } }]
	const holding = (files: string[]) => nodesHolding(bots, undefined, files, new Set(['fte']), logger).map(branch => branch.name).join(',')
	assert(holding(['//Test/Main/a.txt']) === 'Main', 'a node whose root holds the file')
	assert(holding(['//test/main/Engine/b.txt', '//Test/Main/Engine/c.txt']) === 'Main,Sub', 'every node holding all the files, ignoring case')
	assert(holding(['//Test/Main/a.txt', '//Test/MainOther/b.txt']) === '', 'a file outside the root (not just a longer name)')
	assert(holding(['//Test/Hidden/a.txt']) === '', 'a node the caller can\'t see')
	assert(holding(['//Test/Other/a.txt']) === '', 'a node on another server')
	assert(holding(['//Test/Plain/a.txt']) === '', 'a node that is not a stream')
	const parsing = (files: string[]) => nodesParsing(bots, undefined, files).map(branch => branch.name).join(',')
	assert(parsing(['//Test/Main/a.txt', '//Test/Main/Engine/b.txt']) === 'Main,Sub', 'every node holding any file parses the description')
	assert(parsing(['//Test/Hidden/a.txt', '//Test/Plain/b.txt']) === 'Hidden,NoStream', 'hidden and non-stream nodes parse it too')

	logger.info(`Ran ${assertions} shelf submit assertions, ${fails} failed`)
	return fails
}
