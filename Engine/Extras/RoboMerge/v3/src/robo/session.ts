// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Sentry from '@sentry/node';
import * as crypto from 'crypto';
import { Arg, readProcessArgs } from '../common/args';
import { ContextualLogger } from '../common/logger';
import { loadConfigFile } from './config-loader'
import { Vault } from './vault'

const LdapAuth: any = require('ldapauth-fork');

export interface Credentials {
	user: string
	password: string
}

const TOKEN_VERSION = 0.7

export type SignInKind = 'okta' | 'ldap'
const SESSION_SECONDS: {[kind in SignInKind]: number} = {
	okta: 14 * 24 * 60 * 60,
	ldap: 7 * 24 * 60 * 60
}
const CLOCK_TOLERANCE_SECONDS = 60

interface SignedSession {
	authData: AuthData
	signIn: SignInKind
	issuedAt: number
	expiresAt: number
}

// Distinct from TOKEN_VERSION so a forged state token cannot pass through
// tokenToAuthData and a forged auth token cannot pass through verifyStateToken.
const STATE_TOKEN_VERSION = 'oauth-state-0.1'

// dev cookie key - should be overwritten by key from vault in production
const DEV_COOKIE_KEY = 'dev-cookie-key'

const ADMINS = ['<perforce user name>']

export interface AuthData {
	user: string,
	displayName: string,
	tags: Set<string> // tags to specify (e.g. fte, admin) or look up access
	// The user's groups that ldap.cfg.json names (absent in older sessions). Names only: their
	// Perforce accounts and readOnly flag are read from the current config each time they are used.
	p4Groups?: string[]
}

export function getSentryUser(authData : AuthData) : Sentry.User {
	const user : Sentry.User = { username: authData.user }

	let i = 0
	// role information may be helpful for triage
	authData.tags.forEach((tag) => {
		user[`role${i}`] = tag
		i++
	})

	return user
}

const COMMAND_LINE_ARGS: {[param: string]: (Arg<any>)} = {
	vault: {
		match: /^-vault_path=(.+)$/,
		env: 'ROBO_VAULT_PATH',
		dflt: '/vault'
	}
}

const sessionStartupLogger = new ContextualLogger('Session Startup')
const maybeNullArgs = readProcessArgs(COMMAND_LINE_ARGS, sessionStartupLogger)
if (!maybeNullArgs) {
	process.exit(1)
}
const args = maybeNullArgs

export class Session {
	public static VAULT_PATH = args.vault

	public static onLoginAttempt: ((result: string) => void) | null = null

	// Synchronous startup: vault-derived secrets (cookie key + stashed LDAP admin
	// password). Safe at import time; needs no Perforce. The LDAP config itself is
	// loaded lazily by ensureLdapConfig, which may read from Perforce.
	static initCookieKey(logger: ContextualLogger) {
		const vault = new Vault(Session.VAULT_PATH, logger)
		if (vault.valid) {
			Session.ldapAdminPassword = vault.ldapPassword
			Session.COOKIE_KEY = vault.cookieKey
			return
		}

		Session.COOKIE_KEY = DEV_COOKIE_KEY
		logger.warn('No vault or no LDAP creds in vault (this is ok for testing)')
	}

	// Loads the LDAP config (server-config + bot-groups) on first use, memoized.
	// May read from the default Perforce instance when the config dir is a depot
	// path, so callers must ensure that connection is initialized first. On
	// failure the memo is cleared so the next call retries.
	static ensureLdapConfig(logger: ContextualLogger): Promise<void> {
		if (!Session.ldapConfigPromise) {
			Session.ldapConfigPromise = Session._loadLdapConfig(logger).catch(err => {
				Session.ldapConfigPromise = null
				throw err
			})
		}
		return Session.ldapConfigPromise
	}

	private static async _loadLdapConfig(logger: ContextualLogger) {
		Session.applyLdapConfig(JSON.parse(await loadConfigFile('ldap.cfg.json', logger)), logger)
	}

	// Builds the whole config before touching live state, so a bad file changes nothing.
	private static applyLdapConfig(ldapConfig: any, logger: ContextualLogger) {
		if (!ldapConfig || typeof ldapConfig !== 'object' || Array.isArray(ldapConfig)) {
			throw new Error('ldap.cfg.json must hold an object')
		}
		const serverConfig = ldapConfig['server-config']
		if (Session.ldapAdminPassword !== undefined) {
			if (!serverConfig || typeof serverConfig !== 'object') {
				throw new Error('ldap.cfg.json has no server-config')
			}
			serverConfig.adminPassword = Session.ldapAdminPassword
		}
		const botGroups = ldapConfig['bot-groups']
		if (botGroups !== undefined && !Array.isArray(botGroups)) {
			throw new Error('ldap.cfg.json bot-groups must be a list')
		}

		const tagsByGroup = new Map<string, string[]>()
		const standIns = new Map<string, Map<string, string>>()
		const readOnlyGroups = new Set<string>()
		for (const botGroup of botGroups || []) {
			if (!botGroup || typeof botGroup !== 'object' || typeof botGroup.group !== 'string') {
				logger.warn('Ignoring a bot-groups entry without a group name')
				continue
			}
			const unknown = Object.keys(botGroup).filter(key => !['group', 'tags', 'p4Protections', 'readOnly'].includes(key))
			if (unknown.length > 0) {
				logger.warn(`Ignoring unknown keys in bot-groups entry "${botGroup.group}": ${unknown.join(', ')}`)
			}
			if (tagsByGroup.has(botGroup.group)) {
				logger.warn(`bot-groups lists "${botGroup.group}" more than once; the last entry wins`)
				standIns.delete(botGroup.group)
				readOnlyGroups.delete(botGroup.group)
			}
			// Optional "readOnly": true. Members get no write access unless another of their groups gives it.
			if (botGroup.readOnly === true) {
				readOnlyGroups.add(botGroup.group)
			}
			else if (botGroup.readOnly !== undefined && botGroup.readOnly !== false) {
				logger.warn(`bot-groups entry "${botGroup.group}" has a readOnly that is not true or false; treating it as read-only`)
				readOnlyGroups.add(botGroup.group)
			}
			const tags = botGroup.tags === undefined ? [] : botGroup.tags
			if (!Array.isArray(tags) || !tags.every((tag: any) => typeof tag === 'string')) {
				logger.warn(`Ignoring the tags of bot-groups entry "${botGroup.group}": expected a list of tag names`)
				tagsByGroup.set(botGroup.group, [])
			}
			else {
				tagsByGroup.set(botGroup.group, tags)
			}
			// Optional "p4Protections": {"<perforce server id>": {"user": "<name>"} or {"group": "<name>"}}.
			// That Perforce user's or group's protections stand in for a log viewer with no account
			// of their own on that server, but only for members of this group. It is never shared
			// through a tag, so a group that shares a tag with this one does not get it. The
			// default server is "default".
			if (botGroup.p4Protections !== undefined) {
				const accounts = new Map<string, string>()
				const raw = botGroup.p4Protections
				if (!raw || typeof raw !== 'object' || Array.isArray(raw)) {
					logger.warn(`Ignoring p4Protections for group "${botGroup.group}": expected an object of server id to {"user": name} or {"group": name}`)
				}
				else {
					for (const [server, value] of Object.entries(raw)) {
						const subject = Session.protectionSubject(value)
						if (!Session.isPlainName(server) || !subject) {
							logger.warn(`Ignoring p4Protections entry "${server}" for group "${botGroup.group}": expected a server id and {"user": name} or {"group": name}`)
							continue
						}
						accounts.set(server, subject)
					}
				}
				standIns.set(botGroup.group, accounts)
			}
		}

		Session.LDAP_CONFIG = serverConfig
		Session.BOT_GROUPS = tagsByGroup
		Session.GROUP_P4_USERS = standIns
		Session.READ_ONLY_GROUPS = readOnlyGroups
	}

	// Test hook: loads a config as if it had been read from ldap.cfg.json.
	static __setLdapConfigForTest(ldapConfig: any, logger: ContextualLogger) {
		Session.applyLdapConfig(ldapConfig, logger)
		Session.ldapConfigPromise = Promise.resolve()
	}

	// "user:<name>" or "group:<name>", or null when the value is not exactly one plain name.
	private static protectionSubject(value: any): string | null {
		if (!value || typeof value !== 'object' || Array.isArray(value) || Object.keys(value).length !== 1) {
			return null
		}
		const kind = Object.keys(value)[0]
		const name = value[kind]
		if ((kind !== 'user' && kind !== 'group') || typeof name !== 'string' || !Session.isPlainName(name.trim())) {
			return null
		}
		return `${kind}:${name.trim()}`
	}

	private static isPlainName(name: string) {
		return /^[A-Za-z0-9_][A-Za-z0-9_.-]*$/.test(name) && !name.includes('..')
	}

	// The groups in this list that ldap.cfg.json names, so a stand-in added to one (and loaded
	// at the next restart) applies to members who are already signed in.
	static p4GroupsOf(groups: Iterable<string>): string[] {
		return [...new Set([...groups].filter(group => Session.BOT_GROUPS.has(group)))]
	}

	// True when every configured group in this list is readOnly: a writable group always wins.
	// Read from the current config, like the stand-ins below. No configured groups means not read-only.
	static isReadOnly(groups: Iterable<string>): boolean {
		const configured = Session.p4GroupsOf(groups)
		return configured.length > 0 && configured.every(group => Session.READ_ONLY_GROUPS.has(group))
	}

	// The tags a caller may write with: a readOnly group's tags widen what they can see, never what
	// they can change. A caller in no readOnly group keeps the tags they signed in with.
	static writeTags(groups: Iterable<string>, tags: Set<string>): Set<string> {
		const configured = Session.p4GroupsOf(groups)
		if (!configured.some(group => Session.READ_ONLY_GROUPS.has(group))) {
			return tags
		}
		return Session.groupsToTags(configured.filter(group => !Session.READ_ONLY_GROUPS.has(group)))
	}

	// The stand-in Perforce users and groups the config now gives the groups in this list, as
	// "server=user:name" or "server=group:name" entries without repeats.
	static groupsToP4Users(groups: Iterable<string>): string[] {
		const found = new Set<string>()
		for (const group of groups) {
			for (const [server, account] of Session.GROUP_P4_USERS.get(group) || []) {
				found.add(`${server}=${account}`)
			}
		}
		return [...found]
	}

	// Server id -> accounts, from the entries made by groupsToP4Users.
	static p4UsersByServer(entries: string[]): Map<string, string[]> {
		const byServer = new Map<string, string[]>()
		for (const entry of entries) {
			const split = entry.indexOf('=')
			if (split <= 0) {
				continue
			}
			const server = entry.slice(0, split)
			byServer.set(server, [...(byServer.get(server) || []), entry.slice(split + 1)])
		}
		return byServer
	}

	static async login(creds: Credentials, logger: ContextualLogger): Promise<string | null> {
		await Session.ensureLdapConfig(logger)
		return new Promise<string | null>((done, fail) => {
			// LdapAuth modifies the config, so copy to be clean (probably doesn't matter)
			logger.info(`checking LDAP groups for user "${creds.user}"`)

			const config: any = {}
			Object.assign(config, Session.LDAP_CONFIG)
			const auth = new LdapAuth(config)

			logger.info(`LDAP: auth helper created (${creds.user} log-in)`)

			const startTime = Date.now()
			auth.on('error', fail)
			auth.authenticate(creds.user, creds.password, (err: any | null, userData: any) => {
				const duration = Math.round((Date.now() - startTime) / 1000)
				logger.info(`LDAP for "${creds.user}" took ${duration}s`)

				if (err) {
					if (err.name === 'InvalidCredentialsError' ||
						(typeof(err) === 'string' && err.startsWith('no such user'))) {

						logger.info(`Log-in failed: ${err.name}, ${err} (${creds.user})`)
						if (Session.onLoginAttempt) {
							Session.onLoginAttempt('fail')
						}
						done(null)
					}
					else {
						// unknown error
						logger.printException(err, `LDAP error`)
						if (Session.onLoginAttempt) {
							Session.onLoginAttempt('error')
						}
						fail(err)
					}
					return
				}

				let tags = new Set<string>()
				const groupNames: string[] = []

				if (userData._groups) {
					for (const groupInfo of userData._groups) {
						const groupNameMatch = groupInfo.dn.match(/CN=([^,]+),/)
						if (!groupNameMatch) {
							continue
						}
						groupNames.push(groupNameMatch[1])
						const tagsForGroup = Session.BOT_GROUPS.get(groupNameMatch[1])
						if (tagsForGroup) {
							tags = new Set<string>([...tagsForGroup, ...tags])
						}
					}
				}

				// Add admin tags to users based on admins array
				if (ADMINS.indexOf(creds.user) > -1) {
					tags.add("admin")
				}

				const authData: AuthData = {
					user: creds.user, displayName: userData.displayName || creds.user, tags,
					p4Groups: Session.p4GroupsOf(groupNames)
				}
				done(Session.authDataToToken(authData, 'ldap'))

				if (Session.onLoginAttempt) {
					Session.onLoginAttempt('success')
				}
			})
		})
	}

	// Resolve a verified set of group names (from an Okta /v1/userinfo response or
	// equivalent trusted source) into the tag set used by SecureHandler routes.
	static groupsToTags(groups: string[]): Set<string> {
		let tags = new Set<string>()
		for (const groupName of groups) {
			const tagsForGroup = Session.BOT_GROUPS.get(groupName)
			if (tagsForGroup) {
				tags = new Set<string>([...tagsForGroup, ...tags])
			}
		}
		return tags
	}

	// The configured bot-group -> tag keys, for auth diagnosis. Admin-only: the keys
	// name every access group, so anyone else gets undefined.
	static getBotGroupKeys(tags: Set<string>): string[] | undefined {
		return tags.has('admin') ? [...Session.BOT_GROUPS.keys()] : undefined
	}

	// Process-local cache of user -> RoboMerge tags, keyed by lower-cased username. In the bot
	// process, a web approve call (which carries the user's session tags) populates it, so a
	// later Slack approve by the same user - which has no session - can reuse them instead of
	// staying indeterminate. Tags are as fresh as the user's last web visit; the cache is not
	// shared across a multi-instance bot pool.
	private static tagsByUser = new Map<string, Set<string>>()

	static cacheUserTags(user: string, tags: Set<string>) {
		if (user) {
			Session.tagsByUser.set(user.toLowerCase(), new Set(tags))
		}
	}

	static getCachedTags(user: string): Set<string> | undefined {
		return user ? Session.tagsByUser.get(user.toLowerCase()) : undefined
	}

	// Short-lived signed envelope for OAuth-handshake state. Uses the same
	// HMAC primitive as auth cookies but a distinct version tag so a state
	// cookie can never round-trip through tokenToAuthData and vice versa.
	static mintStateToken(payload: object, ttlSeconds: number): string {
		const envelope = {
			v: STATE_TOKEN_VERSION,
			exp: Math.floor(Date.now() / 1000) + ttlSeconds,
			...payload
		}
		const buf = Buffer.from(JSON.stringify(envelope), 'utf8')
		const mac = Session.macForTokenBuffer(buf)
		return `${buf.toString('base64')}:${mac}`.replace(/\+/g, '-').replace(/\//g, '_')
	}

	static verifyStateToken<T extends object>(token: string): T | null {
		const parts = token.replace(/-/g, '+').replace(/_/g, '/').split(':')
		if (parts.length !== 2) {
			return null
		}
		const dataBuf = Buffer.from(parts[0], 'base64')
		if (Session.macForTokenBuffer(dataBuf) != parts[1]) {
			return null
		}
		const obj = JSON.parse(dataBuf.toString('utf8'))
		if (obj.v !== STATE_TOKEN_VERSION) {
			return null
		}
		if (typeof obj.exp !== 'number' || obj.exp < Math.floor(Date.now() / 1000)) {
			return null
		}
		return obj as T
	}

	static tokenToAuthData(token: string): AuthData | null {
		const session = Session.tokenToSession(token)
		return session && session.authData
	}

	private static tokenToSession(token: string, now = Date.now()): SignedSession | null {
		const parts = token.replace(/-/g, '+').replace(/_/g, '/').split(':')
		if (parts.length !== 2) {
			return null
		}
		const dataBuf = Buffer.from(parts[0], 'base64')
		if (Session.macForTokenBuffer(dataBuf) != parts[1]) {
			return null
		}
		const obj = JSON.parse(dataBuf.toString('utf8'))
		if (obj.version !== TOKEN_VERSION || !obj.user || !obj.displayName || !Array.isArray(obj.tags)) {
			return null
		}
		const nowSeconds = Math.floor(now / 1000)
		if ((obj.signIn !== 'okta' && obj.signIn !== 'ldap') || typeof obj.iat !== 'number' || typeof obj.exp !== 'number' ||
			obj.iat - CLOCK_TOLERANCE_SECONDS > nowSeconds || obj.exp + CLOCK_TOLERANCE_SECONDS < nowSeconds) {
			return null
		}
		const authData: AuthData = {
			user: obj.user,
			displayName: obj.displayName,
			tags: new Set([...obj.tags]),
			p4Groups: Array.isArray(obj.p4Groups) ? obj.p4Groups.filter((g: any) => typeof g === 'string') : []
		}
		return { authData, signIn: obj.signIn, issuedAt: obj.iat, expiresAt: obj.exp }
	}

	// Returns the same sign-in re-signed with fresh times once over half its lifetime has passed; otherwise null.
	static renewToken(token: string, now = Date.now()): string | null {
		const session = Session.tokenToSession(token, now)
		const nowSeconds = Math.floor(now / 1000)
		if (!session || nowSeconds > session.expiresAt || nowSeconds - session.issuedAt <= (session.expiresAt - session.issuedAt) / 2) {
			return null
		}
		return Session.authDataToToken(session.authData, session.signIn, now)
	}

	// Max-Age for the cookie: the remaining lifetime for LDAP, null (a browser-session cookie) for Okta.
	static cookieMaxAgeSeconds(token: string, now = Date.now()): number | null {
		const session = Session.tokenToSession(token, now)
		return session && session.signIn === 'ldap' ? Math.max(0, session.expiresAt - Math.floor(now / 1000)) : null
	}

	private static macForTokenBuffer(buf: Buffer) {
		return crypto.createHmac('sha256', Session.COOKIE_KEY!).update(buf).digest('base64')
	}

	static authDataToToken(authData: AuthData, signIn: SignInKind, now = Date.now()) {
		const authDataForToken: any = {}
		Object.assign(authDataForToken, authData)
		authDataForToken.version = TOKEN_VERSION
		authDataForToken.tags = [...authData.tags]
		authDataForToken.signIn = signIn
		authDataForToken.iat = Math.floor(now / 1000)
		authDataForToken.exp = authDataForToken.iat + SESSION_SECONDS[signIn]
		return Session.signTokenData(authDataForToken)
	}

	private static signTokenData(data: object) {
		const adBuf = Buffer.from(JSON.stringify(data), 'utf8')
		const mac = Session.macForTokenBuffer(adBuf)
		return `${adBuf.toString('base64')}:${mac}`.replace(/\+/g, '-').replace(/\//g, '_')
	}

	// Test hook: signs arbitrary token data with the cookie key.
	static __signForTest(data: object) {
		return Session.signTokenData(data)
	}

	private static LDAP_CONFIG: any | null = null
	private static COOKIE_KEY: string | null = null

	// LDAP admin password read from the vault at startup, applied to LDAP_CONFIG
	// once the config file has loaded.
	private static ldapAdminPassword: string | undefined

	// Memoized promise for the (possibly Perforce-backed) LDAP config load.
	private static ldapConfigPromise: Promise<void> | null = null

	private static BOT_GROUPS = new Map<string, string[]>()
	private static GROUP_P4_USERS = new Map<string, Map<string, string>>()
	private static READ_ONLY_GROUPS = new Set<string>()

////////////////////////////
// ALL CODE BELOW IS TESTS

	private static _testSingleToken(testName: string, authData: AuthData, logger: ContextualLogger, other?: AuthData) {
		const token = Session.authDataToToken(authData, 'okta')
		let tokenToDecode
		if (!other) {
			tokenToDecode = token
		}
		else {
			const otherToken = Session.authDataToToken(other, 'okta')

			const otherTokenParts = otherToken.replace(/-/g, '+').replace(/_/g, '\\').split(':')
			const tokenParts = token.replace(/-/g, '+').replace(/_/g, '\\').split(':')

			// hack together fake token, to check it's rejected as necessary

			tokenToDecode = `${otherTokenParts[0]}:${tokenParts[1]}`
		}

		const decoded = Session.tokenToAuthData(tokenToDecode)

		// !decoded means mismatch
		if (other) {
			if (decoded) {
				throw new Error(`${testName}: Decoded but shouldn't have!`)
			}

			// ok - correctly rejected mismatch
			logger.info(`Passed '${testName}'!`)
			return
		}

		if (!decoded) {
			throw new Error(`${testName}: Failed to decode!`)
		}

		// should match now
		if (!decoded.user || !(decoded.tags instanceof Set)) {
			throw new Error(`${testName}: Invalid decoded data!`)
		}

		if (decoded.user.toLowerCase() !== authData.user.toLowerCase() ||
			![...decoded.tags].every(x => authData.tags.has(x))
		) {
			throw new Error(`${testName}: Mismatch!`)
		}

		logger.info(`Passed '${testName}'`)
	}

	static _testTokenSigning(logger: ContextualLogger) {
		const TEST_DATA: AuthData = {user: '<p4 user name>', displayName: '-', tags: new Set(['admin'])}
		
		Session._testSingleToken('match', TEST_DATA, logger)
		Session._testSingleToken('mismatched user', TEST_DATA, logger, {user: '<p4 user name>', displayName: '-', tags: new Set(['admin'])})
		Session._testSingleToken('mismatched tag', TEST_DATA, logger, {user: '<p4 user name>', displayName: '-', tags: new Set(['admn'])})
		// actually always going to encode user as lower case
		Session._testSingleToken('mismatched user case', TEST_DATA, logger, {user: '<p4 user name>', displayName: '-', tags: new Set(['admin'])})
		Session._testSingleToken('mismatched tag, case only', TEST_DATA, logger, {user: '<p4 user name>', displayName: '-', tags: new Set(['ADMIN'])})
		Session._testSingleToken('match, no tags', {user: '<p4 user name>', displayName: '-', tags: new Set([])}, logger)
		// (~~~~ forces a + in base 64 which gets replaced with a -). Quite a few of the MACs generated also test replacement
		Session._testSingleToken('match, with replaced character', {user: '<p4 user name>', displayName: '-', tags: new Set(['~~~~'])}, logger)
	}
}

Session.initCookieKey(sessionStartupLogger)

if (process.argv.indexOf('__TEST__') !== -1) {
	Session._testTokenSigning(sessionStartupLogger.createChild('Testing'))
}
