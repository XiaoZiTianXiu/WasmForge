// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Unit tests for the source-attribution table. Every consumer is driven from it -- trackchange's
// destination search and source chain, backout's origin walk and carried-description strip --
// so these cover the parsing for all of them.

import { ContextualLogger } from '../common/logger'
import { RoboArgs } from './roboargs'
import {
	DEFAULT_SOURCE_TAGS, findSourceTag, isMergeOf, isSourceTagLine, originCL, resetSourceTags,
	sourceChainCLs
} from './source-tags'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

export async function runTests(parentLogger: ContextualLogger): Promise<number> {
	const logger = parentLogger.createChild('SourceTags')
	let fails = 0
	let assertions = 0
	let testName = ''
	const assert = (cond: boolean, msg: string) => {
		++assertions
		if (!cond) {
			logger.error(`"${testName}" failed: ${colors.error(msg)}`)
			++fails
		}
	}
	const assertEq = (got: unknown, want: unknown, msg: string) =>
		assert(JSON.stringify(got) === JSON.stringify(want),
			`${msg}: got ${JSON.stringify(got)}, wanted ${JSON.stringify(want)}`)

	const savedArgs = RoboArgs.args
	const withTags = (tags: unknown, body: () => void) => {
		RoboArgs.Init({ vault: '/nonexistent-vault-for-tests', sourceTags: JSON.stringify(tags) })
		resetSourceTags()
		try {
			body()
		}
		finally {
			resetSourceTags()
		}
	}

	// Robomerge's own tag, as edgebot writes it.
	const chain = '#ROBOMERGE-SOURCE: CL 100 in //Depot/Main/... via CL 200 via CL 300'

	// ---------------- the built-in tag, in isolation ----------------

	withTags([], () => {
		testName = 'sourceChainCLs: order is as the tag writes it, original first'
		// Consumers depend on both ends: backout reaches the original in one hop, trackchange
		// reverses to walk back through each merge.
		assertEq(sourceChainCLs(chain), [100, 200, 300], 'a via chain')
		assertEq(sourceChainCLs('work\n#ROBOMERGE-SOURCE: CL 100 in //Depot/Main/...'), [100], 'a single hop')
		assertEq(originCL(chain), 100, 'the original')

		testName = 'sourceChainCLs: a bare CL number is not attribution'
		// This is what made a backout read as a merge destination of the change it reversed.
		assertEq(sourceChainCLs('Back out 12345\n#jira none'), [], 'a bare number')
		assertEq(sourceChainCLs('Back out CL 12345\n#jira none'), [], 'a bare number with a CL prefix')
		assertEq(sourceChainCLs('reverts the regression from CL 12345'), [], 'prose')
		assertEq(sourceChainCLs(''), [], 'an empty description')
		assert(!isMergeOf('Back out 12345', 12345), 'isMergeOf on a bare number')

		testName = 'sourceChainCLs: only numbers the tag introduces count'
		assertEq(sourceChainCLs('#ROBOMERGE-SOURCE: CL 100 in //Depot/Release-42.30/...'), [100],
			'a version number in the path is not a CL')
		// Pins the \b in the built-in pattern: without it, a path element ending in CL matches.
		assertEq(sourceChainCLs('#ROBOMERGE-SOURCE: CL 100 in //Depot/MYCL 42/...'), [100],
			'CL has to be its own word')
		assertEq(sourceChainCLs('#ROBOMERGE-SOURCE: CL 100 in //Depot/Main/...\nalso touched CL 999'), [100],
			'a CL on a later line is not part of the tag')
		assertEq(sourceChainCLs('fix (see #ROBOMERGE-SOURCE: CL 100)'), [], 'a tag has to start its own line')

		testName = 'the trailing colon is optional, as in robomerge own parser'
		// targets.ts accepts the tag without a colon, so a description carrying that form has to
		// be recognised here too -- otherwise a backout carries it in and robomerge reads it.
		assertEq(sourceChainCLs('#ROBOMERGE-SOURCE CL 100 in //Depot/Main/...'), [100], 'no colon')
		assert(isSourceTagLine('#ROBOMERGE-SOURCE CL 100 in //Depot/Main/...'), 'no colon is still stripped')

		testName = 'the same CL under two hops is recorded once'
		assertEq(sourceChainCLs('#ROBOMERGE-SOURCE: CL 100 in //D/... via CL 100 via CL 200'), [100, 200],
			'deduped')

		testName = 'isMergeOf: any hop of a via chain counts'
		assert(isMergeOf(chain, 100), 'the original')
		assert(isMergeOf(chain, 200), 'an intermediate hop')
		assert(isMergeOf(chain, 300), 'the immediate parent')
		assert(isMergeOf('#robomerge-source: cl 100 in //Depot/Main/...', 100), 'case insensitive')
		assert(!isMergeOf('#ROBOMERGE-SOURCE: CL 1000 in //Depot/Main/...', 100), 'a longer CL number')

		testName = 'findSourceTag names the tag a description carries'
		assertEq(findSourceTag(chain), '#ROBOMERGE-SOURCE:', 'the robomerge tag')
		assertEq(findSourceTag('original work\n#jira none'), null, 'no tag')
	})

	// ---------------- the shipped defaults ----------------

	withTags(DEFAULT_SOURCE_TAGS, () => {
		testName = 'the shipped defaults parse the forms those tools write'
		assertEq(sourceChainCLs('manual merge\nMerge-CL: 40\n'), [40], 'Merge-CL')
		assertEq(sourceChainCLs('\tMerge-CL:40'), [40], 'indented, no space')
		assertEq(sourceChainCLs('work\n#p4v-cherrypick 40'), [40], 'p4v')
		// Two cherry-picked CLs are peers, not a chain, so only the first enters the lineage
		// trackchange walks -- but both are still evidence for the destination search.
		assertEq(sourceChainCLs('work\n#p4v-cherrypick 40, 41'), [40], 'p4v peers are not lineage')
		assert(isMergeOf('work\n#p4v-cherrypick 40, 41', 41), 'the second peer is still evidence')
		assertEq(sourceChainCLs('work\n#ushell-cherrypick of 40 by user123'), [40],
			'ushell, and a digit in the user name is not a CL')
		assertEq(sourceChainCLs('work\n#ushell-cherrypick of 40 by'), [40], 'ushell with no user name')
		assertEq(sourceChainCLs('fixed the thing (see Merge-CL: 40)'), [], 'a tag has to start its own line')

		testName = 'a decorated tag line does not turn a date or a path into a CL'
		// The looser patterns these replaced read every digit run on the line.
		assertEq(sourceChainCLs('Merge-CL: 40 (from //Depot/Release-42.30/Foo)'), [40], 'Merge-CL with a path')
		assertEq(sourceChainCLs('Merge-CL: 40 by user123'), [40], 'Merge-CL with a user name')
		assertEq(sourceChainCLs('#p4v-cherrypick 40 from //Depot/Release-5.4/...'), [40], 'p4v with a path')
		assertEq(sourceChainCLs('#p4v-cherrypick 40 (rebased 2026-09-11)'), [40], 'p4v with a date')

		testName = 'sourceChainCLs takes one tag, never a union of two'
		// A cherry-picked change that robomerge then merged onward carries both tags. Mixing
		// them invents hops between two unrelated chains, and trackchange reverses the result,
		// so the carried tag would become the immediate parent.
		const both = 'work\n#p4v-cherrypick 55\n#ROBOMERGE-SOURCE: CL 100 in //D/A/... via CL 200'
		assertEq(sourceChainCLs(both), [100, 200], 'robomerge chain only')
		assertEq([...sourceChainCLs(both)].reverse()[0], 200, 'the parent trackchange would walk to')
		assertEq(sourceChainCLs('hand merge\nMerge-CL: 40\n#ROBOMERGE-SOURCE: CL 100 in //D/A/...'), [100],
			'robomerge wins over a carried Merge-CL')
		// Evidence for the destination search is still drawn from every tag.
		assert(isMergeOf(both, 55), 'isMergeOf still sees the carried cherry-pick')

		testName = 'originCL follows only a merge that propagates onward'
		// Backing out a cherry-pick source does not remove the change from here, so it is not
		// an answer to "where should I back this out instead".
		assertEq(originCL('work\n#p4v-cherrypick 40'), undefined, 'p4v does not propagate')
		assertEq(originCL('work\n#ushell-cherrypick of 40 by bob'), undefined, 'ushell does not propagate')
		assertEq(originCL('work\nMerge-CL: 40'), 40, 'a merge propagates')
		assertEq(originCL(chain), 100, 'the robomerge tag propagates')
		// A cherry-pick is still reported as a reason the change is not original.
		assertEq(findSourceTag('work\n#p4v-cherrypick 40'), '#p4v-cherrypick', 'still named')
		assert(isSourceTagLine('#p4v-cherrypick 40'), 'still stripped from a carried description')
	})

	// ---------------- configured tags ----------------

	withTags([{name: 'Integrated-From:', cls: '^[ \\t]*(\\d+)'}], () => {
		testName = 'a configured tag parses and reaches the strip'
		assertEq(sourceChainCLs('some work\nIntegrated-From: 77'), [77], 'the configured tag parses')
		assert(isSourceTagLine('Integrated-From: 77'), 'configured tag not stripped')
		assertEq(originCL('some work\nIntegrated-From: 77'), undefined, 'propagates defaults to false')
	})

	withTags([{name: 'Sources:', cls: '#(\\d+)', chain: true}], () => {
		testName = 'a configured tag may name a chain of its own'
		assertEq(sourceChainCLs('Sources: #10 #20 #30'), [10, 20, 30], 'every CL on the tag line')
	})

	withTags([{name: 'Picks:', cls: '#(\\d+)'}], () => {
		testName = 'without chain, several CLs on a line are peers'
		assertEq(sourceChainCLs('Picks: #10 #20'), [10], 'only the first enters the lineage')
		assert(isMergeOf('Picks: #10 #20', 20), 'the rest are still evidence')
	})

	withTags([{name: 'Alt:', cls: 'from[ ]+(\\d+)|of[ ]+(\\d+)'}], () => {
		testName = 'an alternation reads whichever group matched'
		// Reading group 1 only made the second branch yield nothing, silently.
		assertEq(sourceChainCLs('Alt: from 10'), [10], 'first branch')
		assertEq(sourceChainCLs('Alt: of 20'), [20], 'second branch')
	})

	;(() => {
		testName = 'a tag never claims a longer word'
		// Someone writing about the tag in prose is ordinary, and the line used to be deleted
		// from the backout description and the change flagged as not original.
		withTags(DEFAULT_SOURCE_TAGS, () => {
			for (const line of ['Merge-CLs 111 and 222 are both needed', 'Merge-CLEANUP done']) {
				assert(!isSourceTagLine(line), `'${line}' was taken for a tag`)
				assertEq(sourceChainCLs(line), [], `'${line}' named a CL`)
			}
			assertEq(findSourceTag('Merge-CLs 111 and 222 are both needed'), null, 'and is not reported')
		})
		withTags([{name: 'Fix', cls: '(\\d+)'}], () => {
			assert(!isSourceTagLine('Fixed the crash in the loader'), 'a bare name matched a longer word')
			assert(isSourceTagLine('Fix: 5'), 'a bare name still matches its own tag')
		})
	})();

	(() => {
		testName = 'an alternation reads whichever group held the number'
		withTags([{name: 'Src:', cls: '(CL|change)[ \\t]+(\\d+)'}], () => {
			assertEq(sourceChainCLs('Src: CL 4242'), [4242], 'a non-numeric group ahead of the number')
		})
		withTags([{name: 'Opt:', cls: '(CL )?(\\d+)'}], () => {
			assertEq(sourceChainCLs('Opt: CL 100'), [100], 'an optional prefix group')
		})
	})();

	(() => {
		testName = 'a broken configuration is dropped, not fatal'
		const broken: unknown[] = [
			'not json at all',
			{name: 'X:', cls: '(\\d+)'},		// an object, not an array
			[{name: 'X:'}],						// no pattern
			[{cls: '(\\d+)'}],					// no name
			[{name: 'X:', cls: '(unclosed'}],	// not a regex
			[{name: 'X:', cls: '\\d+'}],		// no capture group
			[{name: 'X:', cls: '(\\d+)\\'}],	// trailing backslash
			[{name: 5, cls: 7}]					// not even strings
		]
		for (const tags of broken) {
			const json = typeof tags === 'string' ? tags : JSON.stringify(tags)
			RoboArgs.Init({ vault: '/nonexistent-vault-for-tests', sourceTags: json })
			resetSourceTags()
			assertEq(sourceChainCLs(chain), [100, 200, 300], `the built-in tag survives ${json}`)
			assertEq(sourceChainCLs('x\nX: 5'), [], `bad definition dropped: ${json}`)
			assert(!isSourceTagLine('X: 5'), `bad definition not stripping: ${json}`)
			resetSourceTags()
		}
	})();

	(() => {
		testName = 'a zero-width match invents no CLs'
		withTags([{name: 'Loose:', cls: '(\\d*)'}], () => {
			assertEq(sourceChainCLs('Loose: 42'), [42], 'a zero-width match is skipped, not looped on')
		})
		withTags([{name: 'Look:', cls: '(?=(\\d+))'}], () => {
			// A lookahead consumes nothing, so every position of 123 used to yield a CL.
			assertEq(sourceChainCLs('Look: 123'), [], 'a lookahead yields no phantom CLs')
		})
	})()

	if (savedArgs) {
		RoboArgs.Init(savedArgs)
	}
	resetSourceTags()

	if (fails === 0) {
		logger.info(colors.info(`SourceTags tests passed (${assertions} assertions)`))
	}
	else {
		logger.error(`SourceTags tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
