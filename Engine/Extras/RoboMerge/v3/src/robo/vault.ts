// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import * as fs from 'fs';
import { ContextualLogger, sanitizeError } from '../common/logger';

export class Vault {

    private _vault: any
    readonly valid: boolean = false

    constructor(vaultPath: string, vaultLogger?: ContextualLogger) {

        if (!vaultLogger) {
            vaultLogger = new ContextualLogger('Vault Init')
        }

        try {
            var vaultString = fs.readFileSync(vaultPath + '/vault.json', 'ascii')
        }
        catch (err) {
            vaultLogger.warn(sanitizeError(`Warning, failed to read vault (ok in dev): ${err}`))
            return
        }
        
        try {
            this._vault = JSON.parse(vaultString)
        }
        catch (err) {
            vaultLogger.error(`Failed to parse vault file: ${err}`)
            return
        }

        this.valid = true
    }

    get slackTokens() {
        return this._vault && this._vault['slack-tokens']
    }

    get slackAppToken(): string | undefined {
        return this._vault && this._vault['slack-tokens'] && this._vault['slack-tokens']['app']
    }

    get cookieKey() {
        return this._vault && this._vault['cookie-key']
    }

    get ldapPassword() {
        return this._vault && this._vault['ldap-password']
    }

    // { url, email, username, token, assigneeFormat } for skip->Jira reporting
    get jiraAuth() {
        return this._vault && this._vault['jira-auth']
    }
    
    get perforceServers() { 
        const servers = this._vault && this._vault['servers']
        return servers ? new Map(Object.entries(servers)) : null
    }
}