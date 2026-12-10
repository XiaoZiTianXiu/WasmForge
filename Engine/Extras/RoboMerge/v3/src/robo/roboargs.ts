// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Args } from '../common/args';
import { clampMode, MCPMode, parseMCPMode } from './mcp-mode';
import { Vault } from './vault';

export class RoboArgs {

	private static _args: Args
	private static _vault: Vault

	// Live, admin-set overrides for a subset of args, applied from the admin
	// tweakables panel while the service is running. These are ephemeral: they
	// live only in process memory and are lost on restart, at which point every
	// value returns to the deployed env/argv config. The set of keys that may be
	// overridden is governed by the tweakables registry (tweakables.ts), not by
	// this class.
	private static _overrides: Map<string, any> = new Map()

	static Init(args: Args) {
		this._args = args
		this._vault = new Vault(args.vault)
		this._overrides.clear()
	}

	// Returns the live override for `key` if one is set, otherwise the boot value.
	private static effective<T>(key: string, bootValue: T): T {
		return this._overrides.has(key) ? this._overrides.get(key) as T : bootValue
	}

	// Set a live override. Validation of key/value is the registry's job; this
	// just stores it. Pass-through reads of the matching getter see it at once.
	static setOverride(key: string, value: any) {
		this._overrides.set(key, value)
	}

	// Drop a live override, returning the getter to its boot value.
	static clearOverride(key: string) {
		this._overrides.delete(key)
	}

	static isOverridden(key: string) {
		return this._overrides.has(key)
	}

	static get args() {
		return this._args
	}

	static get vault() {
		return this._vault
	}

	static get exclusiveLockOpenedsToRun() {
		return this.effective('exclusiveLockOpenedsToRun', this._args.exclusiveLockOpenedsToRun)
	}

	static get externalUrl() {
		return this._args.externalUrl
	}

	static get isRunningFunctionalTests() {
		return this._args.runningFunctionalTests
	}

	static get maxStompFileCount() {
		return this.effective('maxStompFileCount', this._args.maxStompFileCount)
	}

	static get stompBackoutRestoreMaxFiles() {
		return this.effective('stompBackoutRestoreMaxFiles', this._args.stompBackoutRestoreMaxFiles)
	}

	static get stompVerifyBatchSize() {
		// Guard against ROBO_STOMP_VERIFY_BATCH_SIZE=0 (which would make
		// `i += batchSize` chunking loops never advance and hang stomp verify).
		return Math.max(1, this.effective('stompVerifyBatchSize', this._args.stompVerifyBatchSize))
	}

	static get maxReconsiderFiles() {
		return this.effective('maxReconsiderFiles', this._args.maxReconsiderFiles)
	}

	// A failed merge that took at least this long blocks with no retry timer, so the
	// bot never spends that time again without a human asking for it. 0 disables.
	static get slowMergeNoRetrySeconds() {
		return this.effective('slowMergeNoRetrySeconds', this._args.slowMergeNoRetrySeconds)
	}

	// Extra merge tags, as JSON. Tolerates being read before Init: the source-tag table is
	// built on first use, which for a unit test is before any args exist.
	static get sourceTags(): string {
		return this._args ? this._args.sourceTags || '' : ''
	}

	static get slackAlertChannel() {
		return this._args.slackAlertChannel
	}

	static get slackAdminChannel() {
		return this._args.slackAdminChannel
	}

	static get useMongo() {
		return this._args.mongoDB_URI.length > 0
	}

	static get persistSettingsToFile() {
		return !this.useMongo || this._args.alwaysPersistToFile
	}

	static get hasSocketMode() {
		return !!this._vault.slackAppToken
	}

	static get ignoreUnknownTargets() {
		return !!this._args.ignoreUnknownTargets
	}

	static get stompBackoutRestoreGloballyDisabled() {
		return !!this.effective('stompBackoutRestoreGloballyDisabled', this._args.stompBackoutRestoreGloballyDisabled)
	}

	// Tags allowed to read log lines that belong to no bot (the admin tag always can).
	// Tolerates being read before Init so unit tests need no args.
	static get nonBotLogTagsRaw(): string {
		return this.effective('nonBotLogTags', this._args ? this._args.nonBotLogTags || '' : '')
	}

	static get mcpMode(): MCPMode {
		const ceiling = (parseMCPMode(this._args.mcpMode) ?? 'off')
		return clampMode(parseMCPMode(this.effective('mcpMode', ceiling)) ?? ceiling, ceiling)
	}

	static get disableIntegrationCollisionSwallow() {
		return !!this.effective('disableIntegrationCollisionSwallow', this._args.disableIntegrationCollisionSwallow)
	}
}