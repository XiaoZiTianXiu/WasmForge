// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import { ContextualLogger } from '../common/logger'
import { Node } from './graph'
import { isSameRootIntegration, isUnderPrefix, mapPathToRoot, nodeMergeRoot } from './trackchange'

const colors = require('colors')
colors.enable()
colors.setTheme(require('colors/themes/generic-logging.js'))

// Unit tests for the path arithmetic trackChange uses to decide where a change went.
// trackChange used to treat the first two components of a depot path as "the stream", which
// is wrong for nodes with a streamSubpath and for nodes defined by an explicit rootPath.
// These pin the node-based replacement, which maps by the same root a real merge does.
export async function runTests(parentLogger: ContextualLogger): Promise<number> {
	const logger = parentLogger.createChild('TrackChange')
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
		assert(got === want, `${msg}: got ${JSON.stringify(got)}, wanted ${JSON.stringify(want)}`)

	// A node's `stream` is its rootPath minus '/...'; `streamRoot` is the branch's stream.
	// These mirror what findOrCreateStreamNode builds for each config shape.
	const node = (stream: string, streamRoot?: string) => new Node(stream as any, undefined, streamRoot)
	const subpath = node('//Depot/Main/Sub', '//Depot/Main')		// streamSubpath '/Sub/...'
	const targetSubpath = node('//Depot/Other/Sub', '//Depot/Other')	// same subpath, other stream
	const plainTarget = node('//Depot/Other', '//Depot/Other')		// no subpath
	const rootPathOnly = node('//Depot/Proj/Branches/One')			// explicit rootPath, no stream
	const siblingRootPath = node('//Depot/Proj/Branches/Two')
	// uniqueBranch: makeBranchId uses the branch name, but branch.stream is still set.
	const unique = node('SomeName', '//Depot/SomeName');

	(() => {
		testName = 'merge root comes from the stream, not the subpath root'
		assertEq(nodeMergeRoot(subpath), '//Depot/Main', 'streamSubpath node')
		assertEq(nodeMergeRoot(rootPathOnly), '//Depot/Proj/Branches/One', 'rootPath-only node')
		assertEq(nodeMergeRoot(undefined), null, 'no node')
		// A uniqueBranch node's own id is not a path, but its stream is, so it stays usable
		// as a merge target -- it used to be skipped outright.
		assertEq(nodeMergeRoot(unique), '//Depot/SomeName', 'uniqueBranch node')
	})();

	(() => {
		testName = 'prefix test respects path boundaries and server case insensitivity'
		assert(isUnderPrefix('//Depot/Main/a/b.txt', '//Depot/Main'), 'path under its root')
		assert(!isUnderPrefix('//Depot/MainRelease/a.txt', '//Depot/Main'),
			'sibling sharing a character prefix is not under it')
		assert(!isUnderPrefix('//Depot/Main', '//Depot/Main'),
			'the root itself is not under the root')
		assert(isUnderPrefix('//depot/MAIN/a.txt', '//Depot/Main'), 'case insensitive')
	})();

	(() => {
		testName = 'a subpath survives the map, on either end of the edge'
		// The subpath is a filter on which files flow, not a path shift, so it has to come
		// out the far side intact.
		assertEq(mapPathToRoot('//Depot/Main/Sub/a.txt', nodeMergeRoot(subpath)!, nodeMergeRoot(plainTarget)!),
			'//Depot/Other/Sub/a.txt', 'subpath source to plain target')
		// The target carrying its own subpath must not double it.
		assertEq(mapPathToRoot('//Depot/Main/Sub/a.txt', nodeMergeRoot(subpath)!, nodeMergeRoot(targetSubpath)!),
			'//Depot/Other/Sub/a.txt', 'subpath source to subpath target')
		// Two nodes on one stream share a merge root, and mapping between them would hand
		// back the source path and search the change's own files. The call sites skip that
		// pair rather than relying on node identity, which does not catch it.
		assertEq(nodeMergeRoot(plainTarget), nodeMergeRoot(targetSubpath),
			'a plain node and a subpath node on one stream share a merge root')
		assertEq(mapPathToRoot('//Depot/Other/a.txt', nodeMergeRoot(plainTarget)!, nodeMergeRoot(targetSubpath)!),
			'//Depot/Other/a.txt', 'equal roots map a path to itself')
		assertEq(mapPathToRoot('//Depot/Elsewhere/a.txt', '//Depot/Main', '//Depot/Other'), null,
			'a path outside the root does not map')
		assertEq(mapPathToRoot('//Depot/MainRelease/a.txt', '//Depot/Main', '//Depot/Other'), null,
			'a sibling sharing a character prefix does not map')
		assertEq(mapPathToRoot('//depot/main/Sub/a.txt', '//Depot/Main', '//Depot/Other'),
			'//Depot/Other/Sub/a.txt', 'case-differing prefix still slices at the right offset')
	})();

	(() => {
		testName = 'same-root integration records are reverts, not forward merges'
		const root = nodeMergeRoot(subpath)!
		assert(isSameRootIntegration({toFile: '//Depot/Main/Sub/a.txt', fromFile: '//Depot/Main/Sub/a.txt'}, root),
			'a record inside the root is a revert')
		assert(!isSameRootIntegration({toFile: '//Depot/Main/Sub/a.txt', fromFile: '//Depot/Other/Sub/a.txt'}, root),
			'a record leaving the root is a forward merge')
		// The root says nothing about a record whose own queried side sits outside it, so
		// those fall back to comparing the record against itself.
		assert(isSameRootIntegration({toFile: '//Depot/Main/Elsewhere/a.txt', fromFile: '//Depot/Main/Other/a.txt'}, root),
			'outside the root, an in-stream record is still a revert')
		assert(!isSameRootIntegration({toFile: '//Depot/Main/Elsewhere/a.txt', fromFile: '//Depot/Other/a.txt'}, root),
			'outside the root, a cross-stream record is still a merge')
		assert(isSameRootIntegration({toFile: '//Depot/Main/a.txt', fromFile: '//depot/MAIN/b.txt'}, null),
			'no root: fallback is case insensitive')
	})();

	(() => {
		testName = 'sibling rootPath nodes are no longer collapsed'
		// Both roots share their first two components, so the old two-component guess could
		// not tell them apart and read every merge between them as a revert.
		const root = nodeMergeRoot(rootPathOnly)!
		assert(root !== nodeMergeRoot(siblingRootPath), 'sibling rootPath nodes stay distinct')
		assert(!isSameRootIntegration(
				{toFile: '//Depot/Proj/Branches/One/a.txt', fromFile: '//Depot/Proj/Branches/Two/a.txt'}, root),
			'a merge between sibling rootPath branches is not a revert')
		assertEq(mapPathToRoot('//Depot/Proj/Branches/One/a.txt', root, nodeMergeRoot(siblingRootPath)!),
			'//Depot/Proj/Branches/Two/a.txt', 'and it maps without re-inserting the source root')
	})();

	(() => {
		testName = 'deeper stream depots need no special casing'
		const deep = node('//Deep/Team/Stream', '//Deep/Team/Stream')
		assert(isUnderPrefix('//Deep/Team/Stream/a.txt', nodeMergeRoot(deep)!),
			'a file in a depth-2 stream is under its node root')
		assert(!isSameRootIntegration(
				{toFile: '//Deep/Team/Stream/a.txt', fromFile: '//Deep/Team/Other/a.txt'}, nodeMergeRoot(deep)!),
			'two depth-2 streams in one depot are not the same root')
	})();

	if (fails === 0) {
		logger.info(colors.info(`TrackChange tests passed (${assertions} assertions)`))
	}
	else {
		logger.error(`TrackChange tests: ${fails} failure(s) across ${assertions} assertions`)
	}
	return fails
}
