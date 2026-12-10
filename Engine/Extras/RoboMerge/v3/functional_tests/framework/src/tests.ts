// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { BranchSpecDefinition, DEFAULT_BOT_SETTINGS, EdgeProperties, FunctionalTest, getRootDataClient, P4Client,
				P4Util, RobomergeBranchSpec, ROBOMERGE_DOMAIN, retryWithBackoff } from './framework'
import bent = require('bent')
import { Perforce } from './test-perforce'
import { GenericTargetTest } from './GenericTargetTest'
import { Approval, ApprovalNonBlocking } from './tests/approval'
import { ApproveAndSubmit } from './tests/approve-and-submit'
import { ApproveWithUserList } from './tests/approve-with-userlist'
import { ApproveDenied } from './tests/approve-denied'
import { ApproveNoFilterDenied } from './tests/approve-no-filter-denied'
import { ChangelistFilterUserList } from './tests/changelist-filter-userlist'
import { SubmitShelf, SubmitShelfDisallowedOnNode, SubmitShelfNotFullyIntegrated, SubmitShelfEditsCleanMerge, SubmitShelfDisallowed, SubmitShelfReshaped, SubmitShelfTargetMoved, SubmitShelfWrongCl,
	SubmitShelfFromEdge, SubmitShelfReshapedFromEdge, SubmitShelfTargetMovedFromEdge, SubmitShelfAs, SubmitShelfAsRefused, SubmitShelfAsFromEdge,
	SubmitShelfIntegrationError } from './tests/submit-shelf'
import { AllOrNothingComplete, AllOrNothingPartial, AllOrNothingBlockMode, AllOrNothingSkip, AllOrNothingCrossServer, AllOrNothingConflictAnnotation } from './tests/all-or-nothing'
import { BackoutSimple, BackoutRedirectToOriginal, BackoutDisabledNode, BackoutMultiFile, BackoutEdgeServerCheckout, BackoutRequiresAcknowledgement } from './tests/backout'
import { BlockAssets } from './tests/block-assets'
import { BlockAssetsPausedEdge } from './tests/block-assets-paused-edge'
import { BlockAssetsFilteredByView } from './tests/block-assets-filtered-by-view'
import { BlockAssetsMixed } from './tests/block-assets-mixed'
import { BlockAssetsCrossServer } from './tests/block-assets-cross-server'
import { BlockAssetsCrossServerFiltered } from './tests/block-assets-cross-server-filtered'
import { BlockIgnore } from './tests/block-ignore'
import { BranchspecTest } from './tests/branchspec'
import { ChangelistFilterAllowlist } from './tests/changelist-filter-allowlist'
import { ChangelistFilterPerforceGroup } from './tests/changelist-filter-perforcegroup'
import { ConfirmBinaryStomp } from './tests/confirm-binary-stomp'
import { ConfirmTextResolve } from './tests/confirm-text-resolve'
import { ConfirmTextResolveBinaryStomp } from './tests/confirm-text-resolve-binary-stomp'
import { CrossBotTest, CrossBotTest2, ComplexCrossBot, ComplexCrossBot2, ComplexCrossBot3 } from './tests/cross-bot'
import { CrossDepotStreamIntegration } from './tests/cross-depot-stream-integration'
import { CrossServerBackoutRestoreForeignCl } from './tests/cross-server-backout-restore-foreign-cl'
import { CrossServerTransfer } from './tests/cross-server-transfer'
import { CrossServerTransferBranchspec } from './tests/cross-server-transfer-branchspec'
import { CrossServerTransferEmpty } from './tests/cross-server-transfer-empty'
import { CrossServerTransferMove } from './tests/cross-server-transfer-move'
import { CrossServerTransferViewExclusion } from './tests/cross-server-transfer-view-exclusion'
import { EdgeIndependence } from './tests/edge-independence'
import { EdgeInitialCl } from './tests/edge-initial-cl'
import { ExclusiveCheckout } from './tests/exclusive-checkout'
import { ExclusiveCheckoutUnlock } from './tests/exclusive-checkout-unlock'
import { ExclusiveCheckoutUnlockMultiple } from './tests/exclusive-checkout-unlock-multiple'
import { ExcludeAuthors } from './tests/exclude-authors'
import { ExcludeAuthorsPerEdge } from './tests/exclude-authors-per-edge'
import { ExcludeDescriptions } from './tests/exclude-descriptions'
import { ExcludeDescriptionsPerEdge } from './tests/exclude-descriptions-per-edge'
import { ForwardCommands, ForwardCommands2 } from './tests/forward-commands'
import { Ignore } from './tests/ignore'
import { ImplicitCommands } from './tests/implicit-commands'
import { IgnoreBranchspecs } from './tests/ignore-branchspecs'
import { IgnoreUnknownTargetsNode } from './tests/ignore-unknown-targets'
import { BranchNamesToIgnoreNode } from './tests/branch-names-to-ignore-node'
import { IncognitoEdge } from './tests/incognito-edge'
import { IncognitoTest } from './tests/incognito-test'
import { IndirectTarget } from './tests/indirect-target'
import { ManualEdgeMerges } from './tests/manual-edge-merges'
import { ManyFilesBinaryStomp } from './tests/many-files-binary-stomp'
import { MergeMainRevToMultipleRelease } from './tests/merge-main-rev-to-multiple-release'
import { MergeMainRevToRelease } from './tests/merge-main-rev-to-release'
import { MultipleConflicts } from './tests/multiple-conflicts'
import { MultipleRoutesToSkip } from './tests/multiple-routes-to-skip'
import { NagWhenPaused } from './tests/nag-when-paused'
import { OverriddenCommand } from './tests/overridden-command'
import { PostToAdditionalChannel } from './tests/post-to-additional-channel'
import { PostToAdditionalChannelNode } from './tests/post-to-additional-channel-node'
import { ReconsiderConflictMixedPinning } from './tests/reconsider-conflict-mixed-pinning'
import { RejectTextConflictStomp } from './tests/reject-text-conflict-stomp'
import { RequestShelf } from './tests/request-shelf'
import { RequestShelfIndirectTarget } from './tests/request-shelf-indirect-target'
import { ShelveAndSkip } from './tests/shelve-and-skip'
import { SlowMergeNoRetry, SlowMergeNoRetryBotLevel } from './tests/slow-merge-no-retry'
import { ShelveAndSkipDisallowed } from './tests/shelve-and-skip-disallowed'
import { ResolveAfterSkip } from './tests/resolve-after-skip'
import { RespectStreamPath } from './tests/respect-stream-path'
import { SkipIfUnchanged } from './tests/skip-if-unchanged'
import { StompBackoutRestoreAddAdd, StompBackoutRestoreBinary, StompBackoutRestoreBlocked, StompBackoutRestoreFollowupMerge, StompBackoutRestoreManual, StompBackoutRestoreMove, StompBackoutRestoreOriginalMissing, StompBackoutRestoreOversized, StompBackoutRestoreReconsiderRevisit, StompBackoutRestoreSkipBackout, StompBackoutRestoreSourceDelete, StompBackoutRestoreTargetDelete, StompBackoutRestoreTrackChange } from './tests/stomp-backout-restore'
import { StompForwardingCommands } from './tests/stomp-forwarding-commands'
import { StompWithAdd } from './tests/stomp-with-add'
import { StompWithBranch } from './tests/stomp-with-branch'
import { StompWithDelete } from './tests/stomp-with-delete'
import { SyntaxErrDeferDefaultBot, SyntaxErrDeferNonDefaultBot } from './tests/syntax-error-deferred-multibot'
import { SyntaxErrorOnUnknownBranch } from './tests/syntax-error-on-unknown-branch'
import { SyntaxErrorPrefixTypo } from './tests/syntax-error-prefix-typo'
import { TestChain } from './tests/test-chain'
import { TestDisabled } from './tests/test-disabled'
import { TestEdgeBlockAssetsReconsider } from './tests/test-edge-block-assets-reconsider'
import { TestEdgeGate } from './tests/test-edge-gate'
import { TestEdgeReconsider } from './tests/test-edge-reconsider'
import { TestFlags } from './tests/test-flags'
import { TestForcePause } from './tests/test-force-pause'
import { TestGate } from './tests/test-gate'
import { TestReconsider } from './tests/test-reconsider'
import { TestRootPath } from './tests/test-root-path'
import { TestTemporaryGate } from './tests/test-temporary-gate'
import { TestTemporaryGatePrecedence } from './tests/test-temporary-gate-precedence'
import { TestTerminal } from './tests/test-terminal'
import { UnreachableSkip } from './tests/unreachable-skip'


const P4_USERS: [string, string][] = [
	['testuser1', 'RoboMerge TestUser1'],
	['testuser2', 'RoboMerge TestUser2'],
	['robomerge', 'RoboMerge'],
	['buildmachine', 'Example automated account']
]

type BranchMapSettings = {
	branches: RobomergeBranchSpec[]
	edges: EdgeProperties[]
	branchspecs: BranchSpecDefinition[]
	macros: {[name:string]: string[]}
	extra?: {[key: string]: any}   // bot-level keys from test.getBotSettings() (e.g. jiraOnSkip + jira)
}

function addTest(settings: BranchMapSettings, test: FunctionalTest) {
	settings.branches = [...settings.branches, ...test.getBranches()]
	settings.edges = [...settings.edges, ...test.getEdges()]
	settings.branchspecs = [...settings.branchspecs, ...test.getBranchspecs()]
	settings.macros = {...settings.macros, ...test.getMacros()}
}

// Every functional test gets its own dedicated bot, so one test's runtime branchmap write
// (which reloads that bot) can't clobber a sibling test's runtime state on a shared bot.
// POOL_SIZE must be >= the total test count. run-tests.sh, docker-build.sh and
// docker-build-horde.sh derive BOTNAME (ft1..ftN) by grepping this constant, so this line is
// the single source of truth for the bot count -- bump it here and the launch scripts follow.
const POOL_SIZE = 160

async function 	addToRoboMerge(p4: Perforce, tests: FunctionalTest[], targetTests: FunctionalTest[]) {
	const rootClient = await getRootDataClient(p4, 'RoboMergeData_BranchMaps')

	const allTests = [...tests, ...targetTests]
	if (allTests.length > POOL_SIZE) {
		throw new Error(`Too many tests (${allTests.length}) for the bot pool (${POOL_SIZE}). ` +
			`Bump POOL_SIZE in tests.ts and BOTNAME in run-tests.sh, docker-build.sh and docker-build-horde.sh.`)
	}

	const botNames = Array.from({length: POOL_SIZE}, (_, i) => 'ft' + (i + 1))
	const settings: [string, BranchMapSettings][] = botNames.map(n => [n, {branches: [], edges: [], branchspecs: [], macros: {}}])

	// One bot per test. Assign every botName before adding any test: cross-bot tests read a
	// sibling's botName, so all names must be set first.
	allTests.forEach((test, i) => { test.botName = botNames[i].toUpperCase() })

	allTests.forEach((test, i) => {
		addTest(settings[i][1], test)
		settings[i][1].extra = test.getBotSettings()
		test.storeNodesAndEdges()
	})

	// Every pool bot gets a branchmap file (empty for the unused tail) because the server does a
	// synchronous read per BOTNAME bot and throws if a file is missing.
	await Promise.all(settings.map(([botName, s]) => {
		const { extra, ...rest } = s
		return P4Util.addFile(rootClient, botName + '.branchmap.json', JSON.stringify({...DEFAULT_BOT_SETTINGS, ...rest, ...(extra || {}), slackChannel: botName,
			aliases: [botName + '-alias', botName + '-alias2']}))
	}))

	await rootClient.submit('Adding branchspecs')

	const post = bent(ROBOMERGE_DOMAIN, 'POST')
	await post('/api/control/start')

	await retryWithBackoff('Waiting for all branchmaps to load', async () => {

		for (const test of allTests) {
			for (const node of test.nodes) {
				try {
					await FunctionalTest.getBranchState(test.botName, node)
				}
				catch (exc) {
					return false
				}
			}
		}
		return true
	})
}

async function checkForSyntaxErrors(test: FunctionalTest) {
	if (!test.allowSyntaxErrors()) {
		for (const branch of test.getBranches()) {
			if (branch.disabled) continue
			const branchState = await FunctionalTest.getBranchState(test.botName, branch.name)
			if (branchState.is_blocked) {
				test.error(branchState.blockage.message)
				throw new Error('Unexpected syntax error')
			}
		}
	}
}

async function verifyWrapper(test: FunctionalTest): Promise<Error | null> {
	try {
		// console.log(test.testName, await test.isRobomergeIdle())
		await test.verify()
		// console.log(test.testName, await test.isRobomergeIdle())
	}
	catch (e) {
		const err = e instanceof Error ? e : new Error(String(e))
		test.error('Failed to verify: ' + err.toString().split('\n')[0])
		return err
	}
	return null
}

async function go() {
	const p4 = new Perforce()
	await p4.init()

	// Server B (used only by cross-server transfer tests). Registered in vault.json so
	// robomerge sees both servers and routes transfer-flagged edges through transfer().
	const p4b = new Perforce('p4docker_b:1666')
	await p4b.init()

	// Edge server federated to p4docker. Used by tests that want to pin a user
	// workspace to the edge (via getEdgePinnedStreams() on the test) to exercise
	// robomerge's commit/edge code paths: _EdgeServerId workspace suffix,
	// _mergeClViaEdges pre-lookup, shelve placement against an edge-pinned workspace.
	const p4edge = new Perforce('p4docker_edge:1666')
	await p4edge.init()
	FunctionalTest.p4edge = p4edge

	const availableTests: FunctionalTest[] = [
		new BlockAssets(p4),

		new ConfirmBinaryStomp(p4),
		new ConfirmTextResolve(p4),
		new ConfirmTextResolveBinaryStomp(p4),
		new CrossDepotStreamIntegration(p4),
		new EdgeIndependence(p4), // 5

		new ExclusiveCheckout(p4),
		new IncognitoTest(p4),
		new IndirectTarget(p4),
		new ImplicitCommands(p4),
		new MergeMainRevToMultipleRelease(p4), // 10

		new MergeMainRevToRelease(p4),
		new MultipleConflicts(p4),
		new StompWithBranch(p4),
		new StompWithDelete(p4),
		new RejectTextConflictStomp(p4), // 15

		new RequestShelf(p4),
		new RequestShelfIndirectTarget(p4),
		new ShelveAndSkip(p4),
		new ShelveAndSkipDisallowed(p4),
		new ResolveAfterSkip(p4),
		new RespectStreamPath(p4),
		new SyntaxErrorOnUnknownBranch(p4),	// 20

		new OverriddenCommand(p4),
		new TestChain(p4),
		new TestEdgeGate(p4),
		new TestFlags(p4),
		new EdgeInitialCl(p4), // 25

		new IncognitoEdge(p4),
		new ExcludeAuthors(p4),
		new ExcludeAuthorsPerEdge(p4),
		new TestReconsider(p4),
		new TestEdgeReconsider(p4), // 30
		new ReconsiderConflictMixedPinning(p4),

		new TestGate(p4),
		new ForwardCommands(p4),
		new ForwardCommands2(p4),
		new CrossBotTest(p4),
		new CrossBotTest2(p4), 	// 35

		new ComplexCrossBot(p4),
		new ComplexCrossBot2(p4),
		new ComplexCrossBot3(p4),
		new TestTerminal(p4),
		new BlockIgnore(p4), // 40

		new StompWithAdd(p4),
		new Ignore(p4),
		new StompForwardingCommands(p4),
		new MultipleRoutesToSkip(p4),
		new UnreachableSkip(p4), // 45

		new PostToAdditionalChannel(p4),
		new BranchspecTest(p4),
		new ExclusiveCheckoutUnlock(p4),
		new ExclusiveCheckoutUnlockMultiple(p4),
		new ExcludeDescriptions(p4), // 50

		new ExcludeDescriptionsPerEdge(p4),
		new SkipIfUnchanged(p4),
		new TestEdgeBlockAssetsReconsider(p4),
		new Approval(p4),
		new ApprovalNonBlocking(p4),  //55

		new SyntaxErrDeferDefaultBot(p4),
		new SyntaxErrDeferNonDefaultBot(p4),
		new SyntaxErrorPrefixTypo(p4),
		new ChangelistFilterAllowlist(p4),
		new ChangelistFilterPerforceGroup(p4), // 60

		new TestDisabled(p4),
		new TestForcePause(p4),
		new TestRootPath(p4),
		new IgnoreBranchspecs(p4),
		new PostToAdditionalChannelNode(p4), // 65

		new CrossServerTransfer(p4, p4b),
		new CrossServerTransferMove(p4, p4b),
		new CrossServerTransferViewExclusion(p4, p4b),
		new CrossServerTransferBranchspec(p4, p4b),
		new CrossServerTransferEmpty(p4, p4b), //70

		new StompBackoutRestoreBinary(p4),
		new StompBackoutRestoreManual(p4),
		new StompBackoutRestoreBlocked(p4),
		new StompBackoutRestoreSourceDelete(p4),
		new StompBackoutRestoreTargetDelete(p4), // 75

		new StompBackoutRestoreAddAdd(p4),
		new StompBackoutRestoreMove(p4),
		new StompBackoutRestoreSkipBackout(p4),
		new StompBackoutRestoreFollowupMerge(p4),
		new StompBackoutRestoreOriginalMissing(p4), // 80

		new StompBackoutRestoreReconsiderRevisit(p4),
		new StompBackoutRestoreOversized(p4),
		new TestTemporaryGate(p4),
		new TestTemporaryGatePrecedence(p4),
		new ManualEdgeMerges(p4), // 85

		new BackoutSimple(p4),
		new BackoutRedirectToOriginal(p4),
		new BackoutDisabledNode(p4),
		new BackoutMultiFile(p4),
		new BackoutEdgeServerCheckout(p4), // 90

		new BlockAssetsPausedEdge(p4),
		new BlockAssetsFilteredByView(p4),
		new BlockAssetsMixed(p4),
		new BlockAssetsCrossServer(p4, p4b),
		new BlockAssetsCrossServerFiltered(p4, p4b), // 95

		new ApproveAndSubmit(p4),
		new ApproveWithUserList(p4),
		new ApproveDenied(p4),
		new ApproveNoFilterDenied(p4),
		new ChangelistFilterUserList(p4), // 100

		new AllOrNothingComplete(p4),
		new AllOrNothingPartial(p4),
		new AllOrNothingBlockMode(p4), 
		new AllOrNothingSkip(p4),
		new AllOrNothingCrossServer(p4, p4b), // 105

		new AllOrNothingConflictAnnotation(p4),
		new ManyFilesBinaryStomp(p4),
		new CrossServerBackoutRestoreForeignCl(p4, p4b),
		new BranchNamesToIgnoreNode(p4),
		new IgnoreUnknownTargetsNode(p4), // 110

		new SlowMergeNoRetry(p4),
		new SlowMergeNoRetryBotLevel(p4),
		new NagWhenPaused(p4),
		new BackoutRequiresAcknowledgement(p4),
		new StompBackoutRestoreTrackChange(p4), // 115

		new SubmitShelf(p4),
		new SubmitShelfReshaped(p4),
		new SubmitShelfWrongCl(p4),
		new SubmitShelfDisallowedOnNode(p4),
		new SubmitShelfDisallowed(p4), // 120

		new SubmitShelfTargetMoved(p4),
		new SubmitShelfEditsCleanMerge(p4),
		new SubmitShelfNotFullyIntegrated(p4),
		new SubmitShelfFromEdge(p4),
		new SubmitShelfReshapedFromEdge(p4), // 125

		new SubmitShelfTargetMovedFromEdge(p4),
		new SubmitShelfAs(p4),
		new SubmitShelfAsRefused(p4),
		new SubmitShelfAsFromEdge(p4),
		new SubmitShelfIntegrationError(p4) // 130
	]

	const TARGET_TEST_DEFS: [string[], string | null][] = [
		[[':c', 'a',		'b', 'c', ''],										''],
		[['c:b', 'a', 		'b', 'c', ''],										null],
		[['c:b', 'a', 		'B', 'c', ''],										null],
		[[':c', 'a', 		'b', 'c', ''],										''],

		[['c', 'a',			'bDE', 'Ac', 'B', 'a', 'a'],						'bcde'],
		[[':c', 'a',		'bDE', 'Ac', 'B', 'a', 'a'],						'de'], // 5

		[['c:d', 'a', 		'bd', 'c', '', 'c'],								'bc'],
		[['c:b', 'a', 		'bD', 'c', '', 'c'],								'dc'],
		[[':c', 'a',		'Bd', 'C', '', ''],									'b'],
		[[':c:b', 'a',		'B', 'C', ''],										'B'], 
		[['b', 'a', 		'b', 'C', ''],										'bc'], // 10

// usual dev/release set-up (d-g are releases going back in time)
		[['f', 'b',			'bcd', 'a', 'a', 'Ae', 'Df', 'Eg', 'F'],			'adef'], 
		[['b', 'f',			'bcd', 'a', 'a', 'Ae', 'Df', 'Eg', 'F'],			'edab'],
		[['a', 'g',			'bcd', 'a', 'a', 'Ae', 'Df', 'Eg', 'F'],			'feda'],
		[[':a', 'g',		'bcd', 'a', 'a', 'Ae', 'Df', 'Eg', 'F'],			'def'],

		[['de', 'a',		'b', 'c', 'de', '', ''],							'bced'], // 15
		[['de', 'h',		'hc', 'hd', 'deFg', 'hbc', 'c', 'c', 'c', 'abd'],	'dcef'],
		[['de', 'h',		'bd', 'hc', 'hd', 'eFg', 'hbc', 'c', 'c', 'c'],		'cdef'],
		[['db', 'h',		'abd', 'hc', 'hd', 'deFg', 'hbc', 'c', 'c', 'c'],	'cdebf'],
		[['cg', 'a',		'be', 'acd', 'b', 'b', 'aFg', 'e', 'e'],			'bcegf'],
		[['cf', 'a', 		'bE', 'acd', 'b', 'b', 'aFg', 'e', 'e'],			'bcef'], // 20
		[['c:e', 'a', 		'bE', 'acd', 'b', 'b', 'aFg', 'e', 'e'],			'bc'],
		[['cf:b', 'a', 		'bE', 'acd', 'b', 'b', 'aFg', 'e', 'e'],			null], 
		[['fg', 'h',		'abd', 'hC', 'hd', 'defg', 'hbc', 'c', 'c', 'c'],	'cdgf'],
		[['dge', 'h',		'abd', 'hC', 'hd', 'defg', 'hbc', 'c', 'c', 'c'],	'cdge'],
		[['e', 'i',			'abcd', 'Ie', 'if', 'iG', 'ih', 'a', 'b', 'c', 'D'],'dgbe']
	]

	let targetTestIndex = 0
	const availableTargetTests = []
	for (const [strs, expected] of TARGET_TEST_DEFS) {
		availableTargetTests.push(new GenericTargetTest(p4, targetTestIndex++, strs, expected))
	}


	// const testToDebug = availableTests[30]
	// testToDebug.botName = 'FT1'
	// await testToDebug.run()

	// set up users and data depot
	await Promise.all(P4_USERS.map(([id, name]) =>
		p4.user(P4Util.specFormat(['User', id], ['FullName', name], ['Email', id + '@robomerge']))
	))

	// Same users on server B. No RoboMergeData on B — branchspecs only live on A.
	await Promise.all(P4_USERS.map(([id, name]) =>
		p4b.user(P4Util.specFormat(['User', id], ['FullName', name], ['Email', id + '@robomerge']))
	))

	// No explicit user creation against the edge: it's a true Helix edge of p4docker,
	// so db.replication=readonly is set there and users replicate from the commit
	// automatically. Writing to db.user on the edge would error.

	// hack - depotSpec is effectively static if you provide a name
	await Promise.all(
		['RoboMergeData', 'RoboMergeDataGates'].map(depotName => 
			p4.depot('stream', availableTests[0].depotSpec(depotName))
			.then(_ => { 
				return p4.stream(availableTests[0].streamSpec({
					name: 'Main',
					streamType: 'mainline',
					depotName
				}))
			})
		)
	)
	const rootClient = new P4Client(p4, 'root', 'root_RoboMergeData_Main',
		'/p4testworkspaces/root_RoboMergeData_Main', '//RoboMergeData/Main', 'Main')
	await rootClient.create(P4Util.specForClient(rootClient))

	///////////////////////
	// TESTS TO RUN 

	const specificTests = availableTests
	// const specificTests = [availableTests[12]]
	// const specificTests = availableTests.slice(0, 0)

	const targetTests = availableTargetTests
	// const targetTests: FunctionalTest[] = []
	// const targetTests = [availableTargetTests[7]]
	// const targetTests = availableTargetTests.slice(0, 0)

	//
	///////////////////////

	console.log(`${specificTests[0].testName} to ${specificTests[specificTests.length - 1].testName}`)
	if (targetTests.length > 0) {
		console.log(`${targetTests[0].testName} to ${targetTests[targetTests.length - 1].testName}`)
	}

	const tests = [...specificTests, ...targetTests]

	console.log(`Running set-up for ${tests.length} tests`)
	await Promise.all(tests.map(test => test.setup()))

	console.log('Updating RoboMerge branchmaps')
	await addToRoboMerge(p4, specificTests, targetTests)

	console.log('Running tests')
	await Promise.all(tests.map(test => test.run()))

	// wait for all tests after running, in case tests caused activity in other test streams (cross-bot, I'm looking at you)
	await Promise.all(tests.map(test => test.waitForRobomergeIdle()))

	console.log('Verifying tests')
	let error: Error | null = null
	await Promise.all(tests.map(async (test) => { error = await verifyWrapper(test) || error }))
	await Promise.all(tests.map(test => checkForSyntaxErrors(test)))

	if (error) {
		throw error
	}
}

go()





// test ideas

// code in framework to check number of conflicts and pause state after each test
//	overridable function returning expected number of conflicts, defaulting to 0

// skip and null merge of distant branch (do chain first)
