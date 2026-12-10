// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from '../common/logger';
import { runTests as backout_restore_runTests } from './backout-restore-tests';
import { runTests as backout_runTests } from './backout-tests';
import { runTests as blockage_ops_runTests } from './blockage-ops-tests';
import { runTests as botMigration_runTests } from './bot-migration-tests';
import { runTests as botMigrationChain_runTests } from './bot-migration-chain-tests';
import { runTests as conflicts_runTests } from './conflicts-tests';
import { runTests as gate_runTests } from './gate';
import { runTests as integrationCollisionLog_runTests } from './integration-collision-log-tests';
import { runTests as ipcVisibility_runTests } from './ipc-visibility-tests';
import { runTests as graph_runTests } from './graph';
import { runTests as mcp_runTests } from './mcp-tests';
import { runTests as nodeRename_runTests } from './node-rename-tests';
import { runTests as sharedArgs_runTests } from './shared-args-tests';
import { runTests as shelfSubmit_runTests } from './shelf-submit-tests';
import { runTests as notifications_runTests } from './notifications';
import { runTests as pauseState_runTests } from './pause-state-tests';
import { runTests as macro_runTests } from './macro-tests';
import { runTests as sourceTags_runTests } from './source-tags-tests';
import { runTests as targets_runTests } from './targets';
import { runTests as trackChange_runTests } from './trackchange-tests';
import { runTests as tweakables_runTests } from './tweakables-tests';
import { runTests as viewMapper_runTests } from '../common/p4-view-mapper-tests';
import { runTests as logStore_runTests } from '../common/log-store-tests';
import { runTests as logAccess_runTests } from './log-access-tests';
import { runTests as logRedact_runTests } from './log-redact-tests';

const unitTestsLogger = new ContextualLogger('Unit Tests')

const tests = [
	gate_runTests,
	graph_runTests,
	nodeRename_runTests,
	botMigration_runTests,
	botMigrationChain_runTests,
	sharedArgs_runTests,
	notifications_runTests,
	targets_runTests,
	macro_runTests,
	backout_restore_runTests,
	backout_runTests,
	blockage_ops_runTests,
	pauseState_runTests,
	conflicts_runTests,
	shelfSubmit_runTests,
	mcp_runTests,
	tweakables_runTests,
	integrationCollisionLog_runTests,
	ipcVisibility_runTests,
	viewMapper_runTests,
	sourceTags_runTests,
	trackChange_runTests,
	logStore_runTests,
	logAccess_runTests,
	logRedact_runTests
]

async function run() {
	let failed = 0
	for (const test of /**/tests/*/tests.slice(0, 3)/**/) {
		failed += await test(unitTestsLogger)	
	}

	process.exitCode = failed
}

run()
