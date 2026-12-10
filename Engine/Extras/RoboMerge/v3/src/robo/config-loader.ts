// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Loads config files (ldap.cfg.json, okta.cfg.json) from a configurable
// location. Defaults to the local 'config' directory for backwards
// compatibility. If the directory starts with '//' it is treated as a
// Perforce depot path and the file is read via 'p4 print' through RoboMerge's
// own connection to the default Perforce instance (so it uses the same
// P4PORT/user/ticket the app uses, not ambient shell state).

import * as fs from 'fs'
import { Arg, readProcessArgs } from '../common/args'
import { ContextualLogger } from '../common/logger'
import { PerforceContext } from '../common/perforce'

const configLoaderLogger = new ContextualLogger('Config Loader')

const COMMAND_LINE_ARGS: {[param: string]: Arg<any>} = {
	configDir: {
		match: /^-config_dir=(.+)$/,
		env: 'ROBO_CONFIG_DIR',
		dflt: 'config'
	}
}

const args = readProcessArgs(COMMAND_LINE_ARGS, configLoaderLogger)
const CONFIG_DIR: string = (args ? args.configDir : 'config').replace(/[\/\\]+$/, '')

// True when the config directory is a Perforce depot path. Callers that read
// config early (the watchdog) use this to decide whether a default Perforce
// connection must be initialized first.
export function configDirIsDepotPath(): boolean {
	return CONFIG_DIR.startsWith('//')
}

// Read a config file's contents. filename is relative to the configured config
// directory (e.g. 'ldap.cfg.json'). Depot paths are read via PerforceContext
// (default instance); local paths are read from disk.
export async function loadConfigFile(filename: string, logger: ContextualLogger): Promise<string> {
	const configPath = `${CONFIG_DIR}/${filename}`
	if (configDirIsDepotPath()) {
		return PerforceContext.getServerContext(logger).print(configPath)
	}
	return fs.promises.readFile(configPath, 'utf8')
}

// Human-readable location of a config file, for error messages.
export function configFilePath(filename: string): string {
	return `${CONFIG_DIR}/${filename}`
}
