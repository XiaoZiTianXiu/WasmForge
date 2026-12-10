// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Unit tests for the branch-View mapper used by cross-server transfer:
// inclusion/exclusion (last-match-wins), wildcard remaps (.../*/%%n), the
// source-side depot being treated as a wildcard, quoted paths, and hard
// failures on unsupported markup.

import { ContextualLogger } from './logger'
import { buildViewMapper } from './p4-view-mapper'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

export async function runTests(parentLogger: ContextualLogger) {
	const logger = parentLogger.createChild('P4ViewMapper')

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
	const assertThrows = (fn: () => void, msg: string) => {
		let threw = false
		try { fn() } catch { threw = true }
		assert(threw, msg)
	}

	// ---- plain trailing ... mapping ----
	testName = 'plain ... mapping'
	{
		const m = buildViewMapper(['//SrcStub/Main/... //TgtDepot/Main/...'])
		const r = m.map('//SrcStub/Main/foo/bar.txt')
		assert(r.included, 'file under the view should be included')
		assert(r.targetPath === '//TgtDepot/Main/foo/bar.txt', `wrong target: ${r.targetPath}`)
		assert(!m.map('//SrcStub/Other/x.txt').included, 'file outside the view path should be excluded')
	}

	// ---- source-side depot is wildcarded ----
	// The left depot (SrcStub) is a placeholder; a real source file under a
	// different depot name must still match and map.
	testName = 'source depot wildcarded'
	{
		const m = buildViewMapper(['//SrcStub/Main/... //TgtDepot/Main/...'])
		const r = m.map('//RealSourceDepot/Main/foo/bar.txt')
		assert(r.included, 'differing source depot should still match (depot is wildcarded)')
		assert(r.targetPath === '//TgtDepot/Main/foo/bar.txt', `wrong target: ${r.targetPath}`)
	}

	// ---- remap to a different sub-path ----
	testName = 'remap to a different path'
	{
		const m = buildViewMapper(['//SrcStub/Main/Content/... //TgtDepot/Main/Assets/...'])
		const r = m.map('//Src/Main/Content/maps/a.umap')
		assert(r.targetPath === '//TgtDepot/Main/Assets/maps/a.umap', `wrong remap: ${r.targetPath}`)
	}

	// ---- mid-path * wildcard ----
	testName = 'star wildcard within a segment'
	{
		const m = buildViewMapper(['//SrcStub/Main/*/gen.h //TgtDepot/Main/*/gen.h'])
		const r = m.map('//Src/Main/moduleA/gen.h')
		assert(r.included && r.targetPath === '//TgtDepot/Main/moduleA/gen.h', `wrong star map: ${r.targetPath}`)
		assert(!m.map('//Src/Main/moduleA/sub/gen.h').included, 'star must not cross a slash')
	}

	// ---- %%n positional reorder ----
	testName = 'positional %%n reorder'
	{
		const m = buildViewMapper(['//SrcStub/Main/*/*.c //TgtDepot/Main/%%2/%%1.c'])
		const r = m.map('//Src/Main/dir/file.c')
		assert(r.included && r.targetPath === '//TgtDepot/Main/file/dir.c', `wrong reorder: ${r.targetPath}`)
	}

	// ---- exclusion, last-match-wins ----
	testName = 'exclusion with last-match-wins'
	{
		const m = buildViewMapper([
			'//SrcStub/Main/... //TgtDepot/Main/...',
			'-//SrcStub/Main/excluded/... //TgtDepot/Main/excluded/...',
			'//SrcStub/Main/excluded/keep/... //TgtDepot/Main/excluded/keep/...'
		])
		assert(m.map('//Src/Main/a.txt').included, 'broad include should match')
		assert(!m.map('//Src/Main/excluded/b.txt').included, 'excluded subpath should be dropped')
		assert(m.map('//Src/Main/excluded/keep/c.txt').included, 'later re-include should win')
		assert(m.map('//Src/Main/excluded/keep/c.txt').targetPath === '//TgtDepot/Main/excluded/keep/c.txt',
			're-included file should still map')
	}

	// ---- quoted paths with spaces ----
	testName = 'quoted paths with spaces'
	{
		const m = buildViewMapper(['"//SrcStub/Main/with space/..." "//TgtDepot/Main/with space/..."'])
		const r = m.map('//Src/Main/with space/file.txt')
		assert(r.included && r.targetPath === '//TgtDepot/Main/with space/file.txt', `wrong quoted map: ${r.targetPath}`)
	}

	// ---- unsupported markup throws ----
	testName = 'overlay/ditto markup rejected'
	assertThrows(() => buildViewMapper(['+//SrcStub/Main/... //TgtDepot/Main/...']), 'overlay (+) should throw')
	assertThrows(() => buildViewMapper(['&//SrcStub/Main/... //TgtDepot/Main/...']), 'ditto (&) should throw')

	// ---- malformed mapping throws ----
	testName = 'malformed mapping rejected'
	assertThrows(() => buildViewMapper(['//SrcStub/Main/... //TgtDepot/Main/%%2/...']),
		'%%2 with only one source wildcard should throw')
	assertThrows(() => buildViewMapper(['//SrcStub/Main/foo //TgtDepot/Main/*']),
		'target wildcard with no source wildcard should throw')
	assertThrows(() => buildViewMapper(['//SrcStub/Main/...']), 'single-path line should throw')

	if (fails === 0) {
		logger.info(`P4ViewMapper tests passed (${assertions} assertions)`)
	}
	else {
		logger.error(`P4ViewMapper tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
