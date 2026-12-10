// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Unit tests for the pure backout helpers. The live mechanics (undo +
// convert-to-edit + submit against real Perforce) are covered by the functional
// test; here we cover description generation, the safety classification, the
// convert-to-edit action partition, the origin-resolution walk, the authorization
// policy and its Perforce protects check, and warning acknowledgement (driven by
// small PerforceContext stubs).

import { ContextualLogger } from '../common/logger'
import { DescribeResult, OpenedFileRecord, PerforceContext } from '../common/perforce'
import { detectBackout } from './targets'
import {
	classifyBackoutSafety, generateBackoutDescription, isLockedBinary, isVersionFile,
	partitionForConvertToEdit, resolveOriginalSubmit, toClientWarnings, unacknowledgedWarnings, verifyBackout
} from './backout'
import {
	authorizeBackout, backoutDecision, backoutDisabledForChangelist, backoutDisabledReason,
	callerHasPerforceAccess, protectionAllowsBackout
} from './backout-policy'
import { RoboArgs } from './roboargs'
import { DEFAULT_SOURCE_TAGS, resetSourceTags } from './source-tags'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

// For the verification tests, whose subject is the per-file checks rather than the
// gate. The gate's own behaviour is covered by the backoutDecision tests below.
const allowAnyStream = async () => ({allowed: true})

function makeDescribe(opts: Partial<DescribeResult>): DescribeResult {
	return {
		user: opts.user || 'someone',
		status: opts.status || 'submitted',
		description: opts.description || '',
		path: opts.path || '//depot/stream/...',
		entries: opts.entries || [],
		date: null
	}
}

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('Backout')

	let fails = 0
	let assertions = 0
	let testName = ''
	const assert = (cond: boolean, msg: string, details: string[] = []) => {
		if (!cond) {
			logger.error(`"${testName}" failed: ${colors.error(msg)}` +
				(details || []).map(s => `\t${s}\n`).join(''))
			++fails
		}
		++assertions
	}

	// Most decision tests are not about which files the changelist touches, so they pass
	// one file at the stream root, on the default server. The tests that ARE about
	// coverage or servers call backoutDecision directly.
	const decide = (graphBots: any, stream: string | undefined, userTags: Set<string>) =>
		backoutDecision(graphBots, stream, undefined, [`${stream || '//classic/depot'}/file.txt`], userTags)

	// Backout follows whatever tags are configured, so give it the sourceTags arg default.
	const savedArgs = RoboArgs.args
	RoboArgs.Init({
		vault: '/nonexistent-vault-for-tests',
		sourceTags: JSON.stringify(DEFAULT_SOURCE_TAGS)
	})
	resetSourceTags()

	// ---------------- generateBackoutDescription ----------------

	;(() => {
		testName = 'generateBackoutDescription: marker round-trips through detectBackout'
		const desc = generateBackoutDescription(123456, 'Fix the thing\n#lockdown\n#ROBOMERGE-OWNER: olduser', 'alice', 'bob')
		const detected = detectBackout(desc)
		assert(detected.isBackout && detected.sourceCl === 123456,
			'marker not detected or wrong source CL', [JSON.stringify(detected), desc])
	})()

	;(() => {
		testName = 'generateBackoutDescription: reconsider-style owner/author/fyi tags'
		// args: (cl, desc, author, requester)
		const desc = generateBackoutDescription(555, 'original', 'alice', 'bob')
		assert(desc.includes('#ROBOMERGE-OWNER: bob'), 'owner should be the requester (bob)', [desc])
		assert(desc.includes('#ROBOMERGE-AUTHOR: alice'), 'author tag should be the original author (alice)', [desc])
		assert(desc.includes('#fyi alice'), 'author (alice) should be on the #fyi line', [desc])
	})()

	;(() => {
		testName = 'generateBackoutDescription: strips lockdown/owner/source tags from carried desc'
		const desc = generateBackoutDescription(1, 'work\n#lockdown\n#Synced-CL 5\n#ROBOMERGE-SOURCE: CL 2\nmore', 'alice', 'bob')
		assert(!desc.includes('#lockdown'), 'did not strip #lockdown', [desc])
		assert(!desc.includes('#Synced-CL'), 'did not strip #Synced-CL', [desc])
		// the only ROBOMERGE-SOURCE should be gone (owner line is ROBOMERGE-OWNER)
		assert(!desc.includes('#ROBOMERGE-SOURCE'), 'did not strip carried #ROBOMERGE-SOURCE', [desc])
		assert(desc.includes('work') && desc.includes('more'), 'dropped real description lines', [desc])
	})()

	;(() => {
		testName = 'generateBackoutDescription: strips every configured source tag'
		// Left in, they name the backed-out change's source as the backout's own source.
		const desc = generateBackoutDescription(
			1, 'work\nMerge-CL: 40\n#p4v-cherrypick 41\n#ushell-cherrypick of 42 by bob\nmore', 'alice', 'bob')
		assert(!desc.includes('Merge-CL:'), 'did not strip carried Merge-CL', [desc])
		assert(!desc.includes('#p4v-cherrypick'), 'did not strip carried #p4v-cherrypick', [desc])
		assert(!desc.includes('#ushell-cherrypick'), 'did not strip carried #ushell-cherrypick', [desc])
		assert(desc.includes('work') && desc.includes('more'), 'dropped real description lines', [desc])
	})()

	// ---------------- isVersionFile / isLockedBinary ----------------

	;(() => {
		testName = 'isVersionFile'
		assert(isVersionFile('//depot/Foo/ObjectVersion.h'), 'ObjectVersion.h not matched')
		assert(isVersionFile('//depot/Foo/CustomVersions.inl'), 'CustomVersions.inl not matched')
		assert(!isVersionFile('//depot/Foo/Versionless.cpp'), 'false positive on Versionless.cpp')
	})()

	;(() => {
		testName = 'isLockedBinary'
		assert(isLockedBinary('binary+l'), 'binary+l not matched')
		assert(isLockedBinary('binary+xl'), 'binary+xl not matched')
		assert(!isLockedBinary('binary'), 'plain binary should not match')
		assert(!isLockedBinary('text'), 'text should not match')
	})()

	// ---------------- classifyBackoutSafety ----------------

	;(() => {
		testName = 'classifyBackoutSafety: backout-of-backout blocks'
		const w = classifyBackoutSafety(makeDescribe({ description: '[Backout] - CL999\nstuff' }), new Map())
		const block = w.find(x => x.kind === 'backout-of-backout')
		assert(!!block && block.severity === 'block', 'backout-of-backout not a block', [JSON.stringify(w)])
	})()

	;(() => {
		testName = 'classifyBackoutSafety: non-original warns'
		const w = classifyBackoutSafety(makeDescribe({ description: 'merge\n#ROBOMERGE-SOURCE: CL 12' }), new Map())
		const warn = w.find(x => x.kind === 'not-original')
		assert(!!warn && warn.severity === 'warning', 'not-original not a warning', [JSON.stringify(w)])
	})()

	;(() => {
		testName = 'classifyBackoutSafety: a configured tag also marks a change as not original'
		for (const line of ['Merge-CL: 40', '#p4v-cherrypick 40', '#ushell-cherrypick of 40 by bob']) {
			const w = classifyBackoutSafety(makeDescribe({ description: `work\n${line}` }), new Map())
			const warn = w.find(x => x.kind === 'not-original')
			assert(!!warn && warn.severity === 'warning', `${line} not flagged as not-original`, [JSON.stringify(w)])
		}
	})()

	;(() => {
		testName = 'classifyBackoutSafety: version file warns'
		const w = classifyBackoutSafety(makeDescribe({
			entries: [{ depotFile: '//depot/s/ObjectVersion.h', action: 'edit', rev: 3, type: 'text' }]
		}), new Map())
		const warn = w.find(x => x.kind === 'version-file')
		assert(!!warn && warn.severity === 'warning', 'version-file not a warning', [JSON.stringify(w)])
	})()

	;(() => {
		testName = 'classifyBackoutSafety: locked binary not at head blocks'
		const describe = makeDescribe({
			entries: [{ depotFile: '//depot/s/art.uasset', action: 'edit', rev: 4, type: 'binary+l' }]
		})
		const headMap = new Map([['//depot/s/art.uasset', 7]])
		const w = classifyBackoutSafety(describe, headMap)
		const block = w.find(x => x.kind === 'binary-not-at-head')
		assert(!!block && block.severity === 'block', 'binary-not-at-head not a block', [JSON.stringify(w)])
	})()

	;(() => {
		testName = 'classifyBackoutSafety: locked binary at head does not block'
		const describe = makeDescribe({
			entries: [{ depotFile: '//depot/s/art.uasset', action: 'edit', rev: 7, type: 'binary+l' }]
		})
		const headMap = new Map([['//depot/s/art.uasset', 7]])
		const w = classifyBackoutSafety(describe, headMap)
		assert(!w.some(x => x.kind === 'binary-not-at-head'), 'should not block when at head', [JSON.stringify(w)])
	})()

	;(() => {
		testName = 'classifyBackoutSafety: unknown binary head revision warns (not block)'
		const describe = makeDescribe({
			entries: [{ depotFile: '//depot/s/art.uasset', action: 'edit', rev: 4, type: 'binary+l' }]
		})
		// empty head map => head revision unknown
		const w = classifyBackoutSafety(describe, new Map())
		assert(!w.some(x => x.severity === 'block'), 'unknown head should not hard-block', [JSON.stringify(w)])
		const warn = w.find(x => x.kind === 'binary-head-unknown')
		assert(!!warn && warn.severity === 'warning', 'expected binary-head-unknown warning', [JSON.stringify(w)])
	})()

	;(() => {
		testName = 'classifyBackoutSafety: binaryChecked=false skips per-binary checks'
		const describe = makeDescribe({
			entries: [{ depotFile: '//depot/s/art.uasset', action: 'edit', rev: 4, type: 'binary+l' }]
		})
		const w = classifyBackoutSafety(describe, new Map(), false)
		assert(!w.some(x => x.kind === 'binary-not-at-head' || x.kind === 'binary-head-unknown'),
			'should not emit per-binary warnings when binaryChecked=false', [JSON.stringify(w)])
	})()

	// ---------------- partitionForConvertToEdit ----------------

	;(() => {
		testName = 'partitionForConvertToEdit: action mapping'
		const opened = [
			{ action: 'edit' }, { action: 'integrate' }, { action: 'add' }, { action: 'branch' },
			{ action: 'delete' }, { action: 'move/add' }, { action: 'move/delete' }, { action: 'purge' }
		] as OpenedFileRecord[]
		const p = partitionForConvertToEdit(opened)
		assert(p.edits.length === 2, 'edits should include edit+integrate', [JSON.stringify(p)])
		assert(p.adds.length === 2, 'adds should include add+branch', [JSON.stringify(p)])
		assert(p.deletes.length === 1, 'deletes should include delete', [JSON.stringify(p)])
		assert(p.moveAdds.length === 1, 'moveAdds wrong', [JSON.stringify(p)])
		assert(p.moveDeletes.length === 1, 'moveDeletes wrong', [JSON.stringify(p)])
		assert(p.unknown.length === 1, 'purge should be unknown', [JSON.stringify(p)])
	})()

	// ---------------- backoutDisabledReason (policy) ----------------

	;(() => {
		testName = 'backoutDisabledReason: bot flag wins, then node flag, else allowed'
		const mk = (botEnable: any, nodeEnable: any) => [{
			branchGraph: {
				botname: 'TestBot',
				config: { enableBackout: botEnable },
				branches: [{ stream: '//Test/Main', name: 'Main', config: { enableBackout: nodeEnable } }]
			}
		}] as any
		let r = backoutDisabledReason(mk(false, true), '//Test/Main')
		assert(!!r && r.indexOf('TestBot') >= 0, 'bot-level disable should win', [String(r)])
		r = backoutDisabledReason(mk(true, false), '//test/main') // case-insensitive match
		assert(!!r && r.indexOf('Main') >= 0, 'node-level disable should report the node', [String(r)])
		assert(backoutDisabledReason(mk(true, true), '//Test/Main') === null, 'both enabled -> allowed', [])
		assert(backoutDisabledReason(mk(false, false), '//Other/Main') === null, 'unknown stream -> allowed', [])
		assert(backoutDisabledReason(mk(undefined, undefined), '//Test/Main') === null, 'unset flags default to allowed', [])
	})()

	// ---------------- backoutDecision ----------------

	;(() => {
		// branchgraph copies the bot's visibility onto every branch, so the fixture sets it
		// per branch. rootPath is what calculateStream gives a whole-stream node.
		const bot = (botname: string, branches: any[], enableBackout?: any) => ({
			branchGraph: {botname, config: {enableBackout}, branches}
		})
		const branch = (stream: string, name: string, visibility: any, enableBackout?: any) =>
			({stream, name, visibility, rootPath: stream + '/...', config: {enableBackout}})
		const tags = (...t: string[]) => new Set(t)

		const managed = [bot('TestBot', [branch('//Test/Main', 'Main', ['fte'])])] as any
		const publicBot = [bot('OpenBot', [branch('//Open/Main', 'Main', 'all')])] as any
		const hidden = [bot('SecretBot', [branch('//Secret/Main', 'Main', 'none')])] as any

		testName = 'backoutDecision: a caller who can see the branch is allowed'
		assert(decide(managed, '//Test/Main', tags('fte')).allowed,
			'an fte caller may back out a branch visible to fte', [])
		assert(decide(managed, '//test/MAIN', tags('fte')).allowed,
			'the rootPath coverage compare is case-insensitive', [])
		assert(decide(publicBot, '//Open/Main', tags()).allowed,
			"a visibility:'all' branch needs no tags", [])

		testName = 'backoutDecision: a caller who cannot see the branch is refused'
		let d = decide(managed, '//Test/Main', tags('wex'))
		// kind decides whether Perforce access may widen the refusal, so it is asserted
		// wherever a refusal is.
		assert(!d.allowed && d.kind === 'forbidden', 'unrelated tags are refused, as forbidden', [JSON.stringify(d)])
		d = decide(hidden, '//Secret/Main', tags('fte', 'admin'))
		assert(!d.allowed && d.kind === 'forbidden', "visibility:'none' refuses even an admin", [JSON.stringify(d)])

		testName = 'backoutDecision: an unmanaged stream is refused whatever the tags'
		// A tag says what the caller may see in RoboMerge, which is no reason to let them
		// rewrite a stream RoboMerge does not manage. Their own Perforce access decides
		// that, one tier up in authorizeBackout.
		for (const t of [tags(), tags('fte'), tags('fte', 'admin')]) {
			d = decide(managed, '//Elsewhere/Main', t)
			assert(!d.allowed && d.kind === 'forbidden',
				`an unmanaged stream is refused for ${JSON.stringify([...t])}`, [JSON.stringify(d)])
		}

		testName = 'backoutDecision: a subpath node only authorizes its own subpath'
		// branchdefs calculateStream sets stream to the whole stream even when the node is
		// scoped by streamSubpath, so matching on the stream would let visibility of a small
		// node authorize a backout anywhere in the stream.
		const subpathNode = [{branchGraph: {botname: 'SubBot', config: {}, branches: [
			{stream: '//Test/Main', name: 'Content', visibility: 'all',
				rootPath: '//Test/Main/Content/...', config: {}}
		]}}] as any
		d = backoutDecision(subpathNode, '//Test/Main', undefined, ['//Test/Main/Content/a.uasset'], tags())
		assert(d.allowed, 'a changelist inside the subpath is allowed', [JSON.stringify(d)])
		d = backoutDecision(subpathNode, '//Test/Main', undefined, ['//Test/Main/Source/a.cpp'], tags())
		assert(!d.allowed && d.kind === 'forbidden',
			'one outside it is not, despite sharing the stream', [JSON.stringify(d)])
		// A backout takes the whole changelist, so covering only part of it is not enough.
		d = backoutDecision(subpathNode, '//Test/Main', undefined,
			['//Test/Main/Content/a.uasset', '//Test/Main/Source/b.cpp'], tags())
		assert(!d.allowed, 'and a changelist straddling the boundary is not', [JSON.stringify(d)])
		// The rootPath compare must not be case-sensitive; Perforce here is not.
		d = backoutDecision(subpathNode, '//Test/Main', undefined, ['//test/main/CONTENT/a.uasset'], tags())
		assert(d.allowed, 'the coverage compare is case-insensitive', [JSON.stringify(d)])
		// The compare is on a directory, not a string prefix.
		d = backoutDecision(subpathNode, '//Test/Main', undefined, ['//Test/Main/ContentExtra/a.uasset'], tags())
		assert(!d.allowed, 'a sibling directory sharing the prefix is not covered', [JSON.stringify(d)])
		d = backoutDecision(subpathNode, '//Test/Main', undefined, [], tags())
		assert(!d.allowed, 'and no files at all is not covered either', [JSON.stringify(d)])

		testName = 'backoutDecision: a whole-stream node still authorizes the whole stream'
		const wholeStream = [{branchGraph: {botname: 'MainBot', config: {}, branches: [
			{stream: '//Test/Main', name: 'Main', visibility: 'all',
				rootPath: '//Test/Main/...', config: {}}
		]}}] as any
		d = backoutDecision(wholeStream, '//Test/Main', undefined,
			['//Test/Main/Content/a.uasset', '//Test/Main/Source/b.cpp'], tags())
		assert(d.allowed, 'an ordinary node is unaffected by the coverage filter', [JSON.stringify(d)])

		testName = 'backoutDecision: a rootPath node is matched on its rootPath'
		// calculateStream gives a rootPath node no stream at all, so matching on
		// branch.stream never found one.
		const rootPathNode = [{branchGraph: {botname: 'RootBot', config: {}, branches: [
			{name: 'Rooted', visibility: ['fte'], rootPath: '//Test/Main/Rooted/...', config: {}}
		]}}] as any
		d = backoutDecision(rootPathNode, '//Test/Main', undefined, ['//Test/Main/Rooted/a.txt'], tags('fte'))
		assert(d.allowed, 'a caller who can see the rootPath node is allowed', [JSON.stringify(d)])
		d = backoutDecision(rootPathNode, '//Test/Main', undefined, ['//Test/Main/Rooted/a.txt'], tags('wex'))
		assert(!d.allowed && d.kind === 'forbidden', 'and one who cannot is refused', [JSON.stringify(d)])
		const rootPathDisabled = [{branchGraph: {botname: 'RootBot', config: {}, branches: [
			{name: 'Rooted', visibility: ['fte'], rootPath: '//Test/Main/Rooted/...', config: {enableBackout: false}}
		]}}] as any
		d = backoutDecision(rootPathDisabled, '//Test/Main', undefined, ['//Test/Main/Rooted/a.txt'], tags('fte'))
		assert(!d.allowed && d.kind === 'disabled', 'and its enableBackout:false applies', [JSON.stringify(d)])

		testName = 'backoutDecision: a branch only manages changelists on its own server'
		// Two servers can host the same depot path. Visibility of a node on one must not
		// authorize a backout on the other.
		const onEdge = [{branchGraph: {botname: 'EdgeBot', config: {}, branches: [
			{stream: '//Test/Main', name: 'Main', visibility: 'all', rootPath: '//Test/Main/...',
				config: {streamServer: 'edge'}}
		]}}] as any
		const files = ['//Test/Main/a.txt']
		d = backoutDecision(onEdge, '//Test/Main', undefined, files, tags())
		assert(!d.allowed && d.kind === 'forbidden', 'a node on another server does not authorize', [JSON.stringify(d)])
		d = backoutDecision(onEdge, '//Test/Main', 'edge', files, tags())
		assert(d.allowed, 'the same node does on its own server', [JSON.stringify(d)])
		d = backoutDecision(managed, '//Test/Main', 'default', files, tags('fte'))
		assert(d.allowed, "a node with no streamServer is on 'default'", [JSON.stringify(d)])
		const edgeDisabled = [
			bot('TestBot', [branch('//Test/Main', 'Main', ['fte'])]),
			{branchGraph: {botname: 'EdgeBot', config: {enableBackout: false}, branches: [
				{stream: '//Test/Main', name: 'Main', visibility: 'all', rootPath: '//Test/Main/...',
					config: {streamServer: 'edge'}}
			]}}
		] as any
		d = backoutDecision(edgeDisabled, '//Test/Main', undefined, files, tags('fte'))
		assert(d.allowed, 'and a disable on another server does not apply either', [JSON.stringify(d)])

		testName = 'backoutDecision: a disable on a subpath node covers a straddling changelist'
		// The disable asks whether any managing node disabled backout for any file, so a
		// changelist cannot escape a disable by also touching files outside it.
		const mixed = [{branchGraph: {botname: 'MixBot', config: {}, branches: [
			{stream: '//Test/Main', name: 'Main', visibility: 'all', rootPath: '//Test/Main/...', config: {}},
			{stream: '//Test/Main', name: 'Content', visibility: 'all', rootPath: '//Test/Main/Content/...',
				config: {enableBackout: false}}
		]}}] as any
		d = backoutDecision(mixed, '//Test/Main', undefined,
			['//Test/Main/Content/a.uasset', '//Test/Main/Source/b.cpp'], tags())
		assert(!d.allowed && d.kind === 'disabled', 'the Content disable holds', [JSON.stringify(d)])
		d = backoutDecision(mixed, '//Test/Main', undefined, ['//Test/Main/Source/b.cpp'], tags())
		assert(d.allowed, 'but does not reach a changelist outside Content', [JSON.stringify(d)])

		testName = 'backoutDecision: a non-stream changelist is refused, not skipped'
		// Refused, but not as an authorization failure: it depends only on the depot, so
		// there is no visibility state to withhold, and an operator needs to tell this
		// apart from being denied. It still withholds the changelist detail.
		d = decide(managed, undefined, tags('fte', 'admin'))
		assert(!d.allowed && d.kind === 'unsupported',
			'no stream means backout cannot run, so deny, and not as forbidden', [JSON.stringify(d)])
		assert(d.reason !== decide(managed, '//Test/Main', tags('wex')).reason,
			'and it reads differently from an access refusal', [String(d.reason)])

		testName = 'backoutDecision: every refusal about the caller or the bots reads the same'
		// Distinct wording would tell a caller whether RoboMerge manages a stream they
		// cannot see, or that a bot hidden from them disabled backout there.
		const hiddenDisabler = [
			bot('FirstBot', [branch('//Shared/Main', 'Main', ['fte'])]),
			bot('HiddenBot', [branch('//Shared/Main', 'Main', 'none')], false)
		] as any
		const messages = new Set([
			decide(managed, '//Test/Main', tags('wex')).reason,
			decide(managed, '//Elsewhere/Main', tags()).reason,
			decide(hidden, '//Secret/Main', tags('fte')).reason,
			decide([bot('TestBot', [branch('//Test/Main', 'Main', ['fte'])], false)] as any, '//Test/Main', tags('fte')).reason,
			decide([bot('TestBot', [branch('//Test/Main', 'Main', ['fte'], false)])] as any, '//Test/Main', tags('fte')).reason,
			decide(hiddenDisabler, '//Shared/Main', tags('fte')).reason
		])
		assert(messages.size === 1, 'refusals must be indistinguishable', [JSON.stringify([...messages])])
		// ([...messages][0] || '') rather than !: if an assertion above fails the reason may
		// be undefined, and a throw would abort the whole run instead of reporting one failure.
		const message = [...messages][0] || ''
		for (const detail of ['//', 'TestBot', 'HiddenBot', 'Main']) {
			assert(!message.includes(detail), `and must not name ${detail}`, [message])
		}

		testName = 'backoutDecision: visibility is decided before enableBackout'
		// A refusal on the disable is not widened by Perforce access, so a hidden bot's
		// disable must not pre-empt the visibility refusal that Perforce can widen.
		const hiddenDisabled = [bot('SecretBot', [branch('//Secret/Main', 'Main', 'none')], false)] as any
		d = decide(hiddenDisabled, '//Secret/Main', tags('fte'))
		assert(!d.allowed && d.kind === 'forbidden', 'refused on visibility, not on the disable', [JSON.stringify(d)])

		testName = 'backoutDecision: enableBackout still denies a visible stream'
		d = decide([bot('TestBot', [branch('//Test/Main', 'Main', ['fte'])], false)] as any,
			'//Test/Main', tags('fte'))
		assert(!d.allowed && d.kind === 'disabled', 'a bot-level disable denies, as disabled', [JSON.stringify(d)])
		d = decide([bot('TestBot', [branch('//Test/Main', 'Main', ['fte'], false)])] as any,
			'//Test/Main', tags('fte'))
		assert(!d.allowed && d.kind === 'disabled', 'and so does a node-level one', [JSON.stringify(d)])

		testName = 'backoutDecision: a bot the caller cannot see can still disable backout'
		d = decide(hiddenDisabler, '//Shared/Main', tags('fte'))
		assert(!d.allowed && d.kind === 'disabled', 'a hidden bot can still disable the stream', [JSON.stringify(d)])

		testName = 'backoutDecision: any bot sharing the stream can disable it'
		// Two bots managing one stream must not depend on iteration order.
		const shared = [
			bot('FirstBot', [branch('//Shared/Main', 'Main', ['fte'])]),
			bot('SecondBot', [branch('//Shared/Main', 'Main', ['fte'])], false)
		] as any
		d = decide(shared, '//Shared/Main', tags('fte'))
		assert(!d.allowed, 'a disable on the second bot still denies', [JSON.stringify(d)])

		// ---------------- backoutDisabledForChangelist ----------------

		testName = 'backoutDisabledForChangelist: reports only a config disable'
		assert(!backoutDisabledForChangelist(managed, undefined, ['//Test/Main/a.txt']),
			'an enabled stream is not disabled', [])
		assert(!backoutDisabledForChangelist(managed, undefined, ['//Elsewhere/Main/a.txt']),
			'nor is an unmanaged one', [])
		assert(!backoutDisabledForChangelist(managed, undefined, []),
			'nor no files at all', [])
		// Visibility does not gate this function: a caller authorized by Perforce is still
		// refused by a disable on a bot hidden from them.
		assert(backoutDisabledForChangelist(hiddenDisabler, undefined, ['//Shared/Main/a.txt']),
			'a disable on a hidden bot counts', [])
	})()

	// ---------------- Perforce access (protects) ----------------

	;(() => {
		// The bar is 'any access at all'. Backing out files the caller cannot see is
		// acceptable -- a backout takes the whole changelist or none of it -- so the check
		// only stops a caller reaching into changelists nowhere near their permissions.
		testName = 'protectionAllowsBackout: only none fails'
		for (const allowed of ['list', 'read', 'review', 'open', 'write', 'admin', 'super', 'WRITE', ' read ']) {
			assert(protectionAllowsBackout(allowed), `${allowed} clears the bar`, [])
		}
		for (const refused of ['none', 'NONE', ' none ']) {
			assert(!protectionAllowsBackout(refused), `${refused} does not clear the bar`, [])
		}
		// A failed lookup is not access. It must not read as 'some level, therefore fine'.
		for (const refused of [null, undefined, '']) {
			assert(!protectionAllowsBackout(refused), `${JSON.stringify(refused)} does not clear the bar`, [])
		}
	})()

	{
		// The Perforce check only ever widens access, so every failure has to come back
		// false rather than throw or allow.
		const p4For = (opts: {level?: string | null, byEmail?: string | null, throws?: boolean, exists?: boolean}) => ({
			maxProtectionLevel: async (_user: string, _path: string) => {
				if (opts.throws) {
					throw new Error('protects blew up')
				}
				return opts.level === undefined ? 'write' : opts.level
			},
			getUserByEmail: async () => opts.byEmail,
			getUser: async (name: string) => opts.exists === false ? null : {User: name}
		} as unknown as PerforceContext)

		testName = 'callerHasPerforceAccess: any access authorizes, none does not'
		assert(await callerHasPerforceAccess(p4For({level: 'write'}), 'a.user', '//D/S/...', logger),
			'write access authorizes', [])
		assert(await callerHasPerforceAccess(p4For({level: 'read'}), 'a.user', '//D/S/...', logger),
			'read access authorizes too', [])
		assert(!await callerHasPerforceAccess(p4For({level: 'none'}), 'a.user', '//D/S/...', logger),
			'none does not', [])
		assert(!await callerHasPerforceAccess(p4For({level: null}), 'a.user', '//D/S/...', logger),
			'and an unreadable level does not', [])

		testName = 'callerHasPerforceAccess: the P4 user is whoever we were told'
		let askedFor = ''
		let askedPath = ''
		const recording = {
			maxProtectionLevel: async (user: string, path: string) => { askedFor = user; askedPath = path; return 'write' },
			getUserByEmail: async () => 'mapped.user',
			getUser: async (name: string) => ({User: name})
		} as unknown as PerforceContext
		await callerHasPerforceAccess(recording, 'a.user', '//D/S/...', logger)
		assert(askedFor === 'a.user', 'a bare login is used as the P4 name', [askedFor])
		assert(askedPath === '//D/S/...', 'and the changelist path is what protects is asked about', [askedPath])
		// An identity provider whose preferred_username is an email must not be handed
		// to protects verbatim, or it silently resolves to 'none' for everyone.
		await callerHasPerforceAccess(recording, 'a.user@example.com', '//D/S/...', logger)
		assert(askedFor === 'mapped.user', 'an email is mapped to the P4 name first', [askedFor])

		testName = 'callerHasPerforceAccess: the P4 user has to exist'
		// protects does not check the name, and an unknown one still matches `user *`
		// lines, so it would read as access for an identity Perforce has never heard of.
		let protectsAsked = false
		const noSuchUser = {
			maxProtectionLevel: async () => { protectsAsked = true; return 'write' },
			getUserByEmail: async () => null,
			getUser: async () => null
		} as unknown as PerforceContext
		assert(!await callerHasPerforceAccess(noSuchUser, 'nobody', '//D/S/...', logger),
			'an unknown user is refused', [])
		assert(!protectsAsked, 'without asking protects at all', [])
		// p4 users expands a wildcard, so the record that comes back is someone else.
		const expands = {
			maxProtectionLevel: async () => { protectsAsked = true; return 'write' },
			getUserByEmail: async () => null,
			getUser: async () => ({User: 'alice'})
		} as unknown as PerforceContext
		assert(!await callerHasPerforceAccess(expands, 'a*', '//D/S/...', logger),
			'a name that comes back as a different user is refused', [])
		assert(!protectsAsked, 'also without asking protects', [])
		// The server's spelling is what protects is asked about.
		const canonical = {
			maxProtectionLevel: async (user: string) => { askedFor = user; return 'write' },
			getUserByEmail: async () => null,
			getUser: async () => ({User: 'A.User'})
		} as unknown as PerforceContext
		await callerHasPerforceAccess(canonical, 'a.user', '//D/S/...', logger)
		assert(askedFor === 'A.User', 'the existing user name is passed on', [askedFor])

		testName = 'callerHasPerforceAccess: every failure falls back rather than allowing'
		assert(!await callerHasPerforceAccess(p4For({byEmail: null}), 'nobody@example.com', '//D/S/...', logger),
			'an email matching no P4 user is refused', [])
		assert(!await callerHasPerforceAccess(p4For({exists: false}), 'a.user', '//D/S/...', logger),
			'as is a login naming no P4 user', [])
		assert(!await callerHasPerforceAccess(p4For({throws: true}), 'a.user', '//D/S/...', logger),
			'a thrown error is refused, not propagated', [])
		assert(!await callerHasPerforceAccess(p4For({}), '', '//D/S/...', logger),
			'no caller identity is refused', [])
		assert(!await callerHasPerforceAccess(p4For({}), 'a.user', '', logger),
			'no path is refused', [])
	}

	// ---------------- authorizeBackout: the two rules composed ----------------

	{
		const bot = (botname: string, branches: any[], enableBackout?: any) => ({
			branchGraph: {botname, config: {enableBackout}, branches}
		})
		const branch = (stream: string, name: string, visibility: any, enableBackout?: any) =>
			({stream, name, visibility, rootPath: stream + '/...', config: {enableBackout}})

		// Counts the protects calls as well as answering them, so a test can prove the
		// Perforce round-trip is NOT paid when the graph rule already decided.
		let protectsCalls = 0
		const p4Saying = (level: string | null) => {
			return {
				maxProtectionLevel: async () => { protectsCalls++; return level },
				getUserByEmail: async () => null,
				getUser: async (name: string) => ({User: name})
			} as unknown as PerforceContext
		}
		// The file list is one file under the path, so the coverage filter sees what
		// production would.
		const authorize = (graphBots: any, stream: string | undefined, tags: string[], p4: PerforceContext,
				path: string = '//Secret/Main/...', serverID?: string) =>
			authorizeBackout({graphBots, stream, serverID, path,
				depotFiles: [path.replace(/\.\.\.$/, 'file.txt')], userTags: new Set(tags),
				who: 'a.user', p4, logger})

		const hidden = [bot('SecretBot', [branch('//Secret/Main', 'Main', 'none')])] as any
		const visible = [bot('OpenBot', [branch('//Open/Main', 'Main', 'all')])] as any

		testName = 'authorizeBackout: Perforce access widens a visibility refusal'
		// The point of the whole feature: someone Perforce grants any access to the path is
		// authorized even though RoboMerge shows them nothing on that stream.
		let d = await authorize(hidden, '//Secret/Main', ['fte'], p4Saying('write'))
		assert(d.allowed, 'a caller with P4 access may back out a stream they cannot see in RoboMerge', [JSON.stringify(d)])

		testName = 'authorizeBackout: without any Perforce access the refusal stands unchanged'
		d = await authorize(hidden, '//Secret/Main', ['fte'], p4Saying('none'))
		assert(!d.allowed && d.kind === 'forbidden', 'a caller with no access is still refused', [JSON.stringify(d)])
		assert(d.reason === decide(hidden, '//Secret/Main', new Set(['fte'])).reason,
			'and reads identically to a plain visibility refusal', [String(d.reason)])

		testName = 'authorizeBackout: a non-stream changelist is refused whatever the access'
		// performBackout has no stream to build a workspace from, so there is nothing to
		// authorize. Letting Perforce access through here would only make verify a way to
		// read changelists that can never be backed out.
		protectsCalls = 0
		d = await authorize(hidden, undefined, ['fte', 'admin'], p4Saying('super'), '//classicdepot/thing/...')
		assert(!d.allowed && d.reason === decide(hidden, undefined, new Set()).reason,
			'refused with the non-stream message', [JSON.stringify(d)])
		assert(d.kind === 'unsupported' && protectsCalls === 0, 'without a protects call', [JSON.stringify({d, protectsCalls})])

		testName = 'authorizeBackout: a node on another server is no authority here'
		// Visible on 'edge', and the changelist is on the default server at the same path:
		// only Perforce access on the default server may authorize it.
		const onEdge = [{branchGraph: {botname: 'EdgeBot', config: {}, branches: [
			{stream: '//Open/Main', name: 'Main', visibility: 'all', rootPath: '//Open/Main/...',
				config: {streamServer: 'edge'}}
		]}}] as any
		d = await authorize(onEdge, '//Open/Main', ['fte'], p4Saying('none'), '//Open/Main/...')
		assert(!d.allowed && d.kind === 'forbidden', 'refused without Perforce access', [JSON.stringify(d)])
		d = await authorize(onEdge, '//Open/Main', ['fte'], p4Saying('none'), '//Open/Main/...', 'edge')
		assert(d.allowed, 'and allowed on the server the node is on', [JSON.stringify(d)])

		testName = 'authorizeBackout: an unmanaged stream is decided by Perforce alone'
		// RoboMerge tags say nothing about a stream RoboMerge does not manage, so the only
		// question left is whether the caller's own Perforce account reaches it.
		d = await authorize(visible, '//Unmanaged/Main', ['fte', 'admin'], p4Saying('none'), '//Unmanaged/Main/...')
		assert(!d.allowed && d.kind === 'forbidden',
			'fte with no Perforce access is refused', [JSON.stringify(d)])
		d = await authorize(visible, '//Unmanaged/Main', [], p4Saying('read'), '//Unmanaged/Main/...')
		assert(d.allowed, 'and a tagless caller with Perforce access is allowed', [JSON.stringify(d)])

		testName = 'authorizeBackout: Perforce access never overrides enableBackout'
		// enableBackout:false is an operator saying RoboMerge must not back out on this
		// stream at all. P4 access answers 'who', not 'whether'.
		const disabledVisible = [bot('OpenBot', [branch('//Open/Main', 'Main', 'all')], false)] as any
		d = await authorize(disabledVisible, '//Open/Main', ['fte'], p4Saying('super'), '//Open/Main/...')
		assert(!d.allowed && d.kind === 'disabled',
			'a disabled stream stays disabled for a P4 super user', [JSON.stringify(d)])

		testName = 'authorizeBackout: a disable on a bot the caller cannot see still holds'
		// The visibility refusal comes first, so without the re-check a caller with P4
		// access would slip past the disable entirely.
		const disabledHidden = [bot('SecretBot', [branch('//Secret/Main', 'Main', 'none')], false)] as any
		d = await authorize(disabledHidden, '//Secret/Main', ['fte'], p4Saying('write'))
		assert(!d.allowed && d.kind === 'disabled',
			'P4 access does not bypass a disable it could not see', [JSON.stringify(d)])

		// Production passes robo.graphBots.values(), a one-shot MapIterator, and these
		// functions read the graph more than once. An array fixture is re-iterable and so
		// cannot catch a second read seeing an empty graph -- which silently turns a
		// disabled node into an allowed backout.
		testName = 'authorizeBackout: a one-shot iterator is read as many times as needed'
		const oneShot = () => new Map([
			['SecretBot', bot('SecretBot', [branch('//Secret/Main', 'Main', 'none')], false)]
		]).values() as any
		d = await authorizeBackout({
			graphBots: oneShot(), stream: '//Secret/Main', serverID: undefined,
			path: '//Secret/Main/...', depotFiles: ['//Secret/Main/file.txt'],
			userTags: new Set(['fte']), who: 'a.user', p4: p4Saying('write'), logger
		})
		assert(!d.allowed && d.kind === 'disabled',
			'a disable survives an iterator that has already been walked', [JSON.stringify(d)])
		// Same hazard in backoutDecision on its own. Needs a branch the caller CAN see, so
		// the visibility refusal does not pre-empt the disable check.
		const oneShotVisible = new Map([
			['OpenBot', bot('OpenBot', [branch('//Open/Main', 'Main', 'all')], false)]
		]).values() as any
		const iteratorDecision = decide(oneShotVisible, '//Open/Main', new Set(['fte']))
		assert(!iteratorDecision.allowed && iteratorDecision.kind === 'disabled',
			'and backoutDecision alone reports it too', [JSON.stringify(iteratorDecision)])

		testName = 'authorizeBackout: Perforce is not consulted when the graph rule decides'
		protectsCalls = 0
		d = await authorize(visible, '//Open/Main', [], p4Saying('write'), '//Open/Main/...')
		assert(d.allowed && protectsCalls === 0,
			'an allowed caller costs no protects round-trip', [JSON.stringify({d, protectsCalls})])
		protectsCalls = 0
		d = await authorize(disabledVisible, '//Open/Main', ['fte'], p4Saying('write'), '//Open/Main/...')
		assert(!d.allowed && protectsCalls === 0,
			'and neither does a disabled stream', [JSON.stringify({d, protectsCalls})])
	}

	// ---------------- unacknowledgedWarnings ----------------

	;(() => {
		const w = (kind: string, severity: string) => ({kind, severity, message: kind} as any)
		const warnings = [
			w('not-original', 'warning'),
			w('version-file', 'warning'),
			w('binary-not-at-head', 'block')
		]

		testName = 'unacknowledgedWarnings: nothing acknowledged means everything outstanding'
		let out = unacknowledgedWarnings(warnings, undefined)
		assert(out.length === 2 && out.every(x => x.severity === 'warning'),
			'both non-blocking warnings are outstanding', [JSON.stringify(out)])

		testName = 'unacknowledgedWarnings: a block is never acknowledgeable'
		// Blocks are refusals, not advice. Naming one must not make it go away, and it must
		// not count as clearing the list either.
		out = unacknowledgedWarnings(warnings, 'binary-not-at-head')
		assert(out.length === 2, 'acknowledging a block clears nothing', [JSON.stringify(out)])
		assert(!out.some(x => x.severity === 'block'),
			'and a block is not reported as outstanding either', [JSON.stringify(out)])

		testName = 'unacknowledgedWarnings: each kind must be named'
		out = unacknowledgedWarnings(warnings, 'not-original')
		assert(out.length === 1 && out[0].kind === 'version-file',
			'acknowledging one leaves the other', [JSON.stringify(out)])
		assert(unacknowledgedWarnings(warnings, 'not-original,version-file').length === 0,
			'acknowledging both clears the list', [])
		assert(unacknowledgedWarnings(warnings, ' NOT-ORIGINAL , Version-File ').length === 0,
			'and the match tolerates case and spacing', [])

		testName = 'unacknowledgedWarnings: an unrelated acknowledgement clears nothing'
		// Otherwise a caller could pass a constant string and never read anything.
		assert(unacknowledgedWarnings(warnings, 'something-else').length === 2,
			'naming a kind that was not raised does not help', [])
		assert(unacknowledgedWarnings(warnings, '').length === 2, 'nor does an empty list', [])

		testName = 'unacknowledgedWarnings: repeated kinds are reported once'
		out = unacknowledgedWarnings([w('version-file', 'warning'), w('version-file', 'warning')], undefined)
		assert(out.length === 1, 'per-file duplicates collapse to one kind', [JSON.stringify(out)])
	})()

	// ---------------- toClientWarnings ----------------

	;(() => {
		testName = 'toClientWarnings: aggregates per-file kinds and strips depot paths'
		const raw = [
			{ kind: 'binary-not-at-head', severity: 'block', message: 'x', depotFile: '//d/a.uasset' },
			{ kind: 'binary-not-at-head', severity: 'block', message: 'y', depotFile: '//d/b.uasset' },
			{ kind: 'version-file', severity: 'warning', message: 'z', depotFile: '//d/ObjectVersion.h' },
			{ kind: 'not-original', severity: 'warning', message: 'origin warning' }
		] as any
		const client = toClientWarnings(raw)
		// no depot paths leak
		assert(client.every(w => !('depotFile' in w) || w.depotFile === undefined),
			'client warnings must not carry depot paths', [JSON.stringify(client)])
		// the two binary warnings collapse into one
		const bin = client.filter(w => w.kind === 'binary-not-at-head')
		assert(bin.length === 1 && bin[0].message.indexOf('2') >= 0,
			'binary warnings should collapse to one with a count of 2', [JSON.stringify(client)])
		// not-original passes through unchanged
		assert(client.some(w => w.kind === 'not-original'), 'not-original should pass through', [JSON.stringify(client)])
	})()

	// ---------------- resolveOriginalSubmit ----------------

	const stubP4 = (descByCl: { [cl: number]: string }): PerforceContext => ({
		describe: async (cl: number) => makeDescribe({ description: descByCl[cl] || '' })
	} as unknown as PerforceContext)

	{
		testName = 'resolveOriginalSubmit: walks ROBOMERGE-SOURCE chain'
		const p4 = stubP4({
			300: 'integrate\n#ROBOMERGE-SOURCE: CL 200 via foo',
			200: 'integrate\n#ROBOMERGE-SOURCE: CL 100 via bar',
			100: 'original change, no source tag'
		})
		const r = await resolveOriginalSubmit(p4, 300, logger)
		assert(r.originalCl === 100 && !r.isOriginal, 'did not resolve to 100', [JSON.stringify(r)])
		assert(r.chain.length === 3 && r.chain[0] === 300 && r.chain[2] === 100, 'chain wrong', [JSON.stringify(r)])
	}

	{
		testName = 'resolveOriginalSubmit: original CL reports isOriginal'
		const p4 = stubP4({ 100: 'original change, no source tag' })
		const r = await resolveOriginalSubmit(p4, 100, logger)
		assert(r.originalCl === 100 && r.isOriginal, 'should be original', [JSON.stringify(r)])
	}

	{
		testName = 'resolveOriginalSubmit: Merge-CL form'
		const p4 = stubP4({ 50: 'manual\nMerge-CL: 40\n', 40: 'origin' })
		const r = await resolveOriginalSubmit(p4, 50, logger)
		assert(r.originalCl === 40 && !r.isOriginal, 'did not follow Merge-CL', [JSON.stringify(r)])
	}

	{
		testName = 'resolveOriginalSubmit: a tag has to start its own line'
		const p4 = stubP4({ 50: 'fixed the thing (see Merge-CL: 40)', 40: 'origin' })
		const r = await resolveOriginalSubmit(p4, 50, logger)
		assert(r.originalCl === 50 && r.isOriginal, 'followed a mid-line mention', [JSON.stringify(r)])
	}

	{
		testName = 'resolveOriginalSubmit: an indented tag line still counts'
		const p4 = stubP4({ 50: 'manual\n\tMerge-CL:40\n', 40: 'origin' })
		const r = await resolveOriginalSubmit(p4, 50, logger)
		assert(r.originalCl === 40 && !r.isOriginal, 'did not follow an indented tag', [JSON.stringify(r)])
	}

	{
		testName = 'resolveOriginalSubmit: a bare number is not a source'
		// A backout names the CL it reverses; that is not where the backout came from.
		const p4 = stubP4({ 50: 'Back out 40\n#jira none', 40: 'origin' })
		const r = await resolveOriginalSubmit(p4, 50, logger)
		assert(r.originalCl === 50 && r.isOriginal, 'treated a backed-out CL as the source', [JSON.stringify(r)])
	}

	{
		testName = 'resolveOriginalSubmit: does not redirect a cherry-pick to its origin'
		// The page turns a non-original result into "back out the original instead", which only
		// holds when the merge propagates. Nothing propagates a cherry-pick, so backing out its
		// origin would leave the change on this stream.
		for (const line of ['#p4v-cherrypick 40', '#ushell-cherrypick of 40 by user123']) {
			const p4 = stubP4({ 50: `work\n${line}`, 40: 'origin' })
			const r = await resolveOriginalSubmit(p4, 50, logger)
			assert(r.originalCl === 50 && r.isOriginal, `redirected a cherry-pick (${line})`, [JSON.stringify(r)])
		}
	}

	{
		testName = 'resolveOriginalSubmit: a carried cherry-pick does not divert the walk'
		// A cherry-picked change that robomerge merged onward carries both tags.
		const p4 = stubP4({
			50: 'work\n#p4v-cherrypick 99\n#ROBOMERGE-SOURCE: CL 40 in //D/A/...',
			40: 'origin'
		})
		const r = await resolveOriginalSubmit(p4, 50, logger)
		assert(r.originalCl === 40 && !r.isOriginal, 'followed the carried cherry-pick', [JSON.stringify(r)])
	}

	// ---------------- opened(): cross-server (-x) for edge checkouts ----------------

	{
		testName = 'opened: exclusive batch check on a multi-server env uses a single -x query'
		// -x lists exclusive (+l) opens across all servers (commit + every edge), and
		// every record it returns is exclusive by definition -- no type field, no filter.
		const captured: string[][] = []
		const fakeThis: any = {
			multiServerEnvironment: true,
			execAndParse: async (_ws: any, args: string[]) => {
				captured.push(args)
				return [{ depotFile: '//depot/s/edge.uasset', user: 'u1', client: 'edge_ws' }]
			}
		}
		const res = await PerforceContext.prototype.opened.call(fakeThis, null, ['//depot/s/edge.uasset'], true) as any[]
		assert(captured.length === 1 && captured[0].includes('-x') && !captured[0].includes('-a'),
			'multi-server exclusive check should be a single -x query', [JSON.stringify(captured)])
		assert(res.length === 1, 'multi-server -x results are returned as-is', [JSON.stringify(res)])
	}

	{
		testName = 'opened: exclusive batch check on a single-server env filters -a results to +l'
		// -x reports nothing on a single server, so list all opens (-a, which carries the
		// filetype) and keep only the exclusive-open (+l) ones.
		const captured: string[][] = []
		const fakeThis: any = {
			multiServerEnvironment: false,
			execAndParse: async (_ws: any, args: string[]) => {
				captured.push(args)
				return [
					{ depotFile: '//depot/s/locked.uasset', user: 'u1', client: 'ws', type: 'binary+l' },
					{ depotFile: '//depot/s/text-lock.txt', user: 'u2', client: 'ws', type: 'text+kl' },
					{ depotFile: '//depot/s/plain.txt', user: 'u3', client: 'ws', type: 'text' },
					{ depotFile: '//depot/s/link', user: 'u4', client: 'ws', type: 'symlink' }
				]
			}
		}
		const res = await PerforceContext.prototype.opened.call(fakeThis, null,
			['//depot/s/locked.uasset', '//depot/s/text-lock.txt', '//depot/s/plain.txt', '//depot/s/link'], true) as any[]
		assert(captured.length === 1 && captured[0].includes('-a') && !captured[0].includes('-x'),
			'single-server exclusive check should be a single -a query', [JSON.stringify(captured)])
		const depotFiles = res.map(r => r.depotFile).sort()
		assert(res.length === 2, 'only the two +l files should remain', [JSON.stringify(res)])
		assert(depotFiles.includes('//depot/s/locked.uasset') && depotFiles.includes('//depot/s/text-lock.txt'),
			'both binary+l and text+kl are exclusive opens', [JSON.stringify(depotFiles)])
		assert(!depotFiles.includes('//depot/s/link'),
			'symlink base type contains an l but is not exclusive; must not be kept', [JSON.stringify(depotFiles)])
	}

	// ---------------- verifyBackout: surfaces edge-server checkouts ----------------

	{
		testName = 'verifyBackout: reports a file exclusively opened on an edge server'
		// Model a commit-edge server: the file is checked out on an edge server, so
		// it is only visible to the cross-server (-x) opened check. A plain -a check
		// (exclusive not requested) returns nothing, so verify would wrongly call it
		// safe and execute would later hit the "can't open exclusive file" exception.
		const openedByEdge = { depotFile: '//depot/s/a.txt', user: 'someone', client: 'someone_edge_ws' }
		const p4: PerforceContext = {
			describe: async () => makeDescribe({
				entries: [{ depotFile: '//depot/s/a.txt', action: 'edit', rev: 2, type: 'text' }]
			}),
			getStreamName: async () => '//depot/s',
			fstat: async () => [],
			swarmURL: undefined,
			multiServerEnvironment: true,
			opened: async (_ws: any, arg: any, exclusive?: boolean) => {
				if (Array.isArray(arg) && exclusive) {
					return [openedByEdge]
				}
				return []
			}
		} as unknown as PerforceContext

		const result = await verifyBackout(p4, 4242, logger, allowAnyStream)
		assert(result.openedElsewhere.length === 1,
			'edge-server checkout should be surfaced in openedElsewhere', [JSON.stringify(result.openedElsewhere)])
		assert(result.warnings.some(w => w.kind === 'opened-elsewhere'),
			'expected an opened-elsewhere warning', [JSON.stringify(result.warnings)])
	}

	// A refused verify must not describe the changelist. Otherwise verify_backout is
	// a read primitive for changelists the caller may not see: a CL number in, the
	// author and the file list out.
	{
		testName = 'verifyBackout: a refused caller learns nothing about the change'
		const p4: PerforceContext = {
			describe: async () => makeDescribe({
				user: 'secret.author',
				description: 'Fixing the unannounced thing',
				entries: [{ depotFile: '//Secret/Main/plan.txt', action: 'edit', rev: 2, type: 'text' }]
			}),
			getStreamName: async () => '//Secret/Main',
			fstat: async () => [],
			swarmURL: 'https://swarm.example.com',
			opened: async () => []
		} as unknown as PerforceContext

		const refused = await verifyBackout(p4, 99, logger,
			async () => ({allowed: false, reason: 'nope'}))
		assert(refused.warnings.some(w => w.kind === 'refused' && w.severity === 'block' && w.message === 'nope'),
			'a refusal is a blocking refused warning carrying the policy message', [JSON.stringify(refused.warnings)])
		const leaked = JSON.stringify(refused)
		for (const secret of ['secret.author', 'unannounced', '//Secret/Main', 'plan.txt', 'swarm.example.com']) {
			assert(!leaked.includes(secret), `a refusal must not carry ${secret}`, [leaked])
		}
		assert(refused.files.length === 0 && refused.totalFileCount === 0,
			'and must not carry a file count', [leaked])

		// The gate has to be consulted even when the stream could not be resolved.
		// Skipping it there was the original fail-open: no stream, no check, backout
		// proceeds on a changelist nobody authorized.
		testName = 'verifyBackout: an unresolvable stream still reaches the gate'
		const noStream: PerforceContext = {
			describe: async () => makeDescribe({
				entries: [{ depotFile: '//depot/x/a.txt', action: 'edit', rev: 1, type: 'text' }]
			}),
			getStreamName: async () => undefined,
			fstat: async () => [],
			opened: async () => []
		} as unknown as PerforceContext

		const gateCalls: {stream: string | undefined, path: string | undefined, depotFiles: string[]}[] = []
		const unresolved = await verifyBackout(noStream, 7, logger, async (stream, path, depotFiles) => {
			gateCalls.push({stream, path, depotFiles})
			return {allowed: false, reason: 'nope'}
		})
		assert(gateCalls.length === 1, 'the gate is called exactly once', [JSON.stringify(gateCalls)])
		assert(gateCalls[0].stream === undefined,
			'the gate is called with an undefined stream', [JSON.stringify(gateCalls)])
		assert(unresolved.warnings.some(w => w.kind === 'refused'),
			'and its refusal is honoured', [JSON.stringify(unresolved.warnings)])
		// The path is only passed through; what to do about a non-stream changelist is
		// the policy's call, not verify's.
		assert(gateCalls[0].path === '//depot/stream/...',
			'the gate still gets the depot path', [JSON.stringify(gateCalls)])
		// The disable and coverage checks need every file, not just the common path.
		assert(JSON.stringify(gateCalls[0].depotFiles) === '["//depot/x/a.txt"]',
			'the gate gets the changelist files', [JSON.stringify(gateCalls)])

		// These checks run before the gate, so their wording must not tell a caller the gate
		// would refuse anything about the changelist's state.
		testName = 'verifyBackout: an ineligible changelist reads the same whatever the reason'
		const ineligible = async (describe: () => Promise<DescribeResult>) =>
			verifyBackout({describe} as unknown as PerforceContext, 5, logger, allowAnyStream)
		const results = [
			await ineligible(async () => { throw new Error('5 - no such changelist.') }),
			await ineligible(async () => makeDescribe({status: 'pending',
				entries: [{ depotFile: '//Secret/Main/a.txt', action: 'edit', rev: 1, type: 'text' }]})),
			await ineligible(async () => makeDescribe({status: 'shelved' as any})),
			await ineligible(async () => makeDescribe({entries: []}))
		]
		assert(results.every(r => !r.success), 'none of them is eligible', [JSON.stringify(results)])
		const ineligibleMessages = new Set(results.map(r => r.message))
		assert(ineligibleMessages.size === 1, 'and they share one message', [JSON.stringify([...ineligibleMessages])])
		for (const hint of ['pending', 'shelved', 'no such']) {
			assert(!(results[0].message || '').includes(hint), `which does not say ${hint}`, [String(results[0].message)])
		}
	}

	if (savedArgs) {
		RoboArgs.Init(savedArgs)
	}
	resetSourceTags()

	if (fails === 0) {
		logger.info(`Backout unit tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`Backout unit tests: ${fails} failure(s) out of ${assertions} assertions`)
	}
	return fails
}
