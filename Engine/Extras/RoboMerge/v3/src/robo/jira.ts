// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from '../common/logger'
import { PerforceContext } from '../common/perforce'
import { get, post } from '../common/request'
import { BranchGraphInterface } from './branch-interfaces'
import { BotConfig } from './branchdefs'
import { PersistentConflict, Resolution } from './conflict-interfaces'
import { BotEventHandler, BotEvents } from './events'
import { RoboArgs } from './roboargs'

// Last-resort issue type when the template issue cannot be fetched. A skip must
// never lose its ticket, so we still create something.
const DEFAULT_ISSUE_TYPE = 'Task'

// The template issue owns the summary/description wording (and labels). RoboMerge only
// substitutes ${token} placeholders, so the ticket wording can be reworked or restructured
// on the template Jira without a code change. Supported tokens (all resolve to a string):
//   ${cl}               the skipped changelist number
//   ${source}           source branch display name
//   ${target}           target branch display name
//   ${author}           the user who skipped (Jira/P4 name), or 'unknown'
//   ${version}          target stream fix version (see fixVersionPattern)
//   ${disposition}      '- need redo' (will redo) or '- not relevant' (won't)
//   ${redoStatement}    the redo/not-redo sentence
//   ${closeInstruction} for redo skips: a blank line + the close-CL sentence; else empty
// Unknown tokens are left intact so typos surface in the ticket instead of vanishing.

// Substitute ${token} placeholders from the map; leave unknown tokens untouched.
function applyTokens(pattern: string, tokens: {[k: string]: string}): string {
	return pattern.replace(/\$\{(\w+)\}/g, (whole, key) => (key in tokens ? tokens[key] : whole))
}

// Minimal HTTP surface so unit tests can inject a fake transport.
export interface JiraTransport {
	get(args: {url: string, headers?: {[h: string]: any}}): Promise<string>
	post(args: {url: string, headers?: {[h: string]: any}, body: string, contentType?: string}): Promise<string>
}

const defaultTransport: JiraTransport = { get, post }

// Parse a Jira response without letting the raw body reach an exception message:
// a reflecting proxy could bounce the Authorization header into a non-JSON body,
// and JSON.parse embeds a prefix of its input in the SyntaxError it throws.
function parseJiraJson(resp: string): any {
	try {
		return JSON.parse(resp)
	}
	catch (err) {
		throw new Error(`Jira returned non-JSON response (${resp.length} bytes)`)
	}
}

export interface JiraConfig {
	url: string
	templateIssue: string     // issue whose fields (type/priority/labels/components/summary/description) are cloned; the project key is derived from it
	redoStatus: string        // resting status for 'willredo'/programmatic skips, e.g. 'To Do'
	notRelevantStatus: string // resting status for 'notrelevant' skips, e.g. 'Closed'
	reporterUser: string      // vault auth identity recorded as the ticket reporter
	assigneeFormat: string    // 'accountId' (Jira Cloud) | 'name' (Server/DC, tests)
	setFixVersion: boolean    // attach a fix version derived from the target stream
	fixVersionPattern: string // regex; capture 1 (or full match) = fix version. '' = leaf as-is; set but no match (Main/dev) = no fix version
	assignSkipper: boolean    // assign the ticket to the user who skipped
}

// Optional narrow hook so a created skip-Jira can be announced elsewhere (e.g. the skip's
// Slack thread) without coupling this module to the notifications/Slack layer. status is the
// resting status actually reached ('' if none was set or the transition was unavailable).
export type JiraSkipNotifier = (info: {
	cl: number
	branchArg: string
	jiraKey: string
	jiraUrl: string
	status: string
}) => void

// Thin Jira REST wrapper. Basic auth: base64(user:secret) where user/secret are
// username/token (Server/DC PAT) or email/token (Cloud API token), per assigneeFormat.
export class JiraClient {
	private readonly authHeader: string
	private readonly baseUrl: string

	constructor(baseUrl: string, creds: {user: string, secret: string}, private transport: JiraTransport = defaultTransport) {
		this.baseUrl = baseUrl.replace(/\/+$/, '')
		this.authHeader = 'Basic ' + Buffer.from(`${creds.user}:${creds.secret}`).toString('base64')
	}

	private headers() {
		return { 'Authorization': this.authHeader, 'Accept': 'application/json' }
	}

	// GET /rest/api/2/issue/{key} -> the issue's fields, or null.
	async getIssue(key: string): Promise<any | null> {
		const encodedKey = encodeURIComponent(key)
		const resp = await this.transport.get({
			url: `${this.baseUrl}/rest/api/2/issue/${encodedKey}?fields=issuetype,priority,labels,description,components,summary`,
			headers: this.headers()
		})
		const parsed = parseJiraJson(resp)
		return (parsed && parsed.fields) || null
	}

	// POST /rest/api/2/issue -> issue key (e.g. "FT-1")
	async createIssue(fields: any): Promise<string> {
		const resp = await this.transport.post({
			url: `${this.baseUrl}/rest/api/2/issue`,
			headers: this.headers(),
			contentType: 'application/json',
			body: JSON.stringify({ fields })
		})
		const parsed = parseJiraJson(resp)
		if (!parsed || !parsed.key) {
			// Don't echo the raw response body: a reflecting proxy could bounce the
			// Authorization header back into it and thence into the logs.
			throw new Error('Jira createIssue returned no issue key')
		}
		return parsed.key
	}

	// GET /rest/api/3/user/search?query=<email> -> first accountId or null
	async findAccountIdByEmail(email: string): Promise<string | null> {
		const resp = await this.transport.get({
			url: `${this.baseUrl}/rest/api/3/user/search?query=${encodeURIComponent(email)}`,
			headers: this.headers()
		})
		const users = parseJiraJson(resp)
		if (Array.isArray(users) && users.length > 0 && users[0].accountId) {
			return users[0].accountId
		}
		return null
	}

	// Move the issue to a target, matched by transition name OR resulting status name
	// (case-insensitive) - the two often differ (transition 'Close' -> status 'Closed').
	// Returns false if no such transition is available from the current status.
	async transitionIssue(key: string, target: string): Promise<boolean> {
		const encodedKey = encodeURIComponent(key)
		const listResp = await this.transport.get({
			url: `${this.baseUrl}/rest/api/2/issue/${encodedKey}/transitions`,
			headers: this.headers()
		})
		const listParsed = parseJiraJson(listResp)
		const transitions: any[] = (listParsed && listParsed.transitions) || []
		const wanted = target.toLowerCase()
		const match = transitions.find(t => t &&
			((typeof t.name === 'string' && t.name.toLowerCase() === wanted)
				|| (t.to && typeof t.to.name === 'string' && t.to.name.toLowerCase() === wanted)))
		if (!match) {
			return false
		}
		await this.transport.post({
			url: `${this.baseUrl}/rest/api/2/issue/${encodedKey}/transitions`,
			headers: this.headers(),
			contentType: 'application/json',
			body: JSON.stringify({ transition: { id: String(match.id) } })
		})
		return true
	}
}

export class JiraReporter implements BotEventHandler {
	private readonly logger: ContextualLogger

	constructor(
		private readonly client: JiraClient,
		private readonly config: JiraConfig,
		private readonly branchGraph: BranchGraphInterface,
		private readonly p4: PerforceContext,
		parentLogger: ContextualLogger,
		private readonly notifySkip?: JiraSkipNotifier
	) {
		this.logger = parentLogger.createChild('JiraReporter')
	}

	// Fire-and-forget: a skip must never be blocked or failed by Jira problems.
	// The skip has already committed by the time this fires.
	onBranchUnblocked(conflict: PersistentConflict) {
		this.reportSkip(conflict).catch(err =>
			this.logger.printException(err, `Jira-on-skip failed for CL ${conflict.cl}`))
	}

	private async reportSkip(conflict: PersistentConflict) {
		// Every skip creates a Jira; programmatic skips (Shelve & Skip, gate advances)
		// carry no reason code and stay Open.
		if (conflict.resolution !== Resolution.SKIPPED) {
			return
		}
		const reasonCode = conflict.resolvingReasonCode
		// 'notrelevant' means the work won't be redone; 'willredo' and programmatic skips
		// (no code) mean it will.
		const willRedo = reasonCode !== 'notrelevant'

		const source = this.displayName(conflict.blockedBranchName)
		const target = conflict.targetBranchName ? this.displayName(conflict.targetBranchName) : '(unknown)'
		const tokens = this.buildTokens(conflict, willRedo, source, target)

		// Clone the template so Jira controls the base fields (type/priority/labels/components),
		// then let the template's own summary/description drive the wording via ${token}
		// substitution. The template is authoritative: a field it leaves blank stays blank.
		const fields: any = await this.cloneTemplateFields()
		fields.project = { key: projectKeyFromIssue(this.config.templateIssue) }
		if (typeof fields.summary === 'string') {
			fields.summary = applyTokens(fields.summary, tokens)
		}
		if (typeof fields.description === 'string') {
			fields.description = applyTokens(fields.description, tokens)
		}

		// The vault auth user is the ticket reporter.
		const reporter = await this.resolveReporter()
		if (reporter) {
			fields.reporter = reporter
		}

		// Marker for the target stream, requested as a fix version (not a component).
		// A pattern that doesn't match (Main/dev) yields no version, so add nothing.
		if (this.config.setFixVersion) {
			const streamName = this.targetStreamName(conflict.targetBranchName)
			const version = streamName && this.fixVersionFor(streamName)
			if (version) {
				fields.fixVersions = [{ name: version }]
			}
		}

		if (this.config.assignSkipper) {
			const assignee = await this.resolveAssignee(conflict.resolvingAuthor)
			if (assignee) {
				fields.assignee = assignee
			}
			else if (conflict.resolvingAuthor) {
				this.logger.warn(`Jira-on-skip: could not resolve assignee for '${conflict.resolvingAuthor}'; creating unassigned`)
			}
		}

		const key = await this.createWithFixVersionFallback(fields)
		this.logger.info(`Created Jira ${key} for CL ${conflict.cl} skip (${reasonCode || 'no reason code'}) by ${conflict.resolvingAuthor || 'unknown'}`)

		// Move the ticket to its resting status: redo work -> To Do, not relevant -> Closed.
		// A project's create-default status (e.g. 'Needs Triage') is never what we want, so
		// always transition; warn if the target isn't reachable rather than fail the skip.
		const restingStatus = willRedo ? this.config.redoStatus : this.config.notRelevantStatus
		let reportedStatus = ''
		if (restingStatus) {
			const transitioned = await this.client.transitionIssue(key, restingStatus)
			if (transitioned) {
				reportedStatus = restingStatus
				this.logger.info(`Transitioned Jira ${key} to '${restingStatus}'`)
			}
			else {
				this.logger.warn(`Jira ${key}: no transition to '${restingStatus}' available; left at create default`)
			}
		}

		// Announce the created ticket (and the status actually reached) wherever the skip was
		// reported, e.g. its Slack thread. Guarded and non-fatal: a notify failure must never
		// fail the skip.
		if (this.notifySkip) {
			try {
				this.notifySkip({
					cl: conflict.cl,
					branchArg: conflict.targetBranchName || conflict.kind,
					jiraKey: key,
					jiraUrl: `${this.config.url.replace(/\/+$/, '')}/browse/${key}`,
					status: reportedStatus
				})
			}
			catch (err) {
				this.logger.printException(err, `Jira-on-skip: failed to announce ${key}`)
			}
		}
	}

	// Copy type/priority/labels/components from the template issue. Components matter
	// beyond styling: some projects make it a mandatory create field, so a template with
	// a component is what lets the create succeed. On any failure, fall back to a minimal
	// type so the skip still gets a ticket.
	private async cloneTemplateFields(): Promise<any> {
		const base: any = {}
		try {
			const tf = await this.client.getIssue(this.config.templateIssue)
			if (tf) {
				if (tf.issuetype && tf.issuetype.name) {
					base.issuetype = { name: tf.issuetype.name }
				}
				if (tf.priority && tf.priority.name) {
					base.priority = { name: tf.priority.name }
				}
				if (Array.isArray(tf.labels) && tf.labels.length > 0) {
					base.labels = tf.labels.slice()
				}
				if (Array.isArray(tf.components) && tf.components.length > 0) {
					base.components = tf.components.map((c: any) => c.id ? { id: c.id } : { name: c.name })
				}
				// Raw (tokenized) summary/description patterns; reportSkip substitutes tokens.
				if (typeof tf.summary === 'string' && tf.summary.length > 0) {
					base.summary = tf.summary
				}
				if (typeof tf.description === 'string' && tf.description.length > 0) {
					base.description = tf.description
				}
			}
		}
		catch (err) {
			this.logger.printException(err, `Jira-on-skip: template fetch failed for '${this.config.templateIssue}'; creating minimal ticket`)
		}
		if (!base.issuetype) {
			base.issuetype = { name: DEFAULT_ISSUE_TYPE }
		}
		return base
	}

	// A fix version that doesn't exist in the project makes create 400. Never lose the
	// ticket over it: retry once without the fix version.
	private async createWithFixVersionFallback(fields: any): Promise<string> {
		try {
			return await this.client.createIssue(fields)
		}
		catch (err) {
			if (!fields.fixVersions) {
				throw err
			}
			this.logger.warn(`Jira-on-skip: create failed (fix version may not exist in project); retrying without fix version`)
			const retry = Object.assign({}, fields)
			delete retry.fixVersions
			return await this.client.createIssue(retry)
		}
	}

	private displayName(upperName: string): string {
		const branch = this.branchGraph.getBranch(upperName)
		return (branch && branch.name) || upperName
	}

	// Leaf of the target branch's stream path (e.g. //depot/Foo/Main -> Main),
	// falling back to the branch display name.
	private targetStreamName(upperName?: string): string | undefined {
		if (!upperName) {
			return undefined
		}
		const branch = this.branchGraph.getBranch(upperName)
		if (!branch) {
			return upperName
		}
		if (branch.stream) {
			const leaf = branch.stream.split('/').filter(seg => seg.length > 0).pop()
			if (leaf) {
				return leaf
			}
		}
		return branch.displayName || branch.name
	}

	// Fix version derived from the target stream leaf. With no fixVersionPattern the leaf is
	// used as-is; otherwise the pattern's first capture group (or full match) is the version
	// (e.g. pattern 'Release-(.+)' turns 'Release-42.00' into '42.00'). A pattern that does not
	// match (e.g. a Main/dev stream) yields '' so no fix version is set. A bad (throwing)
	// pattern falls back to the leaf so a config typo doesn't silently drop every fix version.
	private fixVersionFor(streamLeaf: string): string {
		const pattern = this.config.fixVersionPattern
		if (!pattern) {
			return streamLeaf
		}
		try {
			const m = new RegExp(pattern).exec(streamLeaf)
			if (m) {
				return m[1] !== undefined ? m[1] : m[0]
			}
			return ''
		}
		catch (err) {
			this.logger.warn(`Jira-on-skip: bad fixVersionPattern '${pattern}'; using stream leaf '${streamLeaf}'`)
			return streamLeaf
		}
	}

	// Values substituted into the template summary/description patterns.
	// See the token contract documented above applyTokens.
	private buildTokens(conflict: PersistentConflict, willRedo: boolean, source: string, target: string): {[k: string]: string} {
		const streamName = this.targetStreamName(conflict.targetBranchName)
		return {
			cl: String(conflict.cl),
			source,
			target,
			author: conflict.resolvingAuthor || 'unknown',
			version: streamName ? this.fixVersionFor(streamName) : '',
			disposition: willRedo ? '- need redo' : '- not relevant',
			redoStatement: willRedo
				? 'The author must redo this work in the target stream'
				: 'The author will not redo this work (not relevant to the target stream)',
			// Redone work must be traceable: ask the author to record the redo CL on close.
			closeInstruction: willRedo ? '\n\nThe author must provide the CL when closing this Jira.' : ''
		}
	}

	// The ticket reporter is the vault auth identity. name mode uses the raw username;
	// accountId mode resolves the auth email (config.reporterUser) to an accountId.
	private async resolveReporter(): Promise<any | null> {
		const user = this.config.reporterUser
		if (!user) {
			return null
		}
		if (this.config.assigneeFormat === 'name') {
			return { name: user }
		}
		let accountId: string | null = null
		try {
			accountId = await this.client.findAccountIdByEmail(user)
		}
		catch (err) {
			// Never lose the ticket over a reporter lookup: fall through and let Jira
			// default the reporter to the caller.
			this.logger.printException(err, `Jira-on-skip: reporter accountId lookup failed for '${user}'`)
			return null
		}
		return accountId ? { accountId } : null
	}

	// Jira Cloud needs an accountId; resolve P4 user -> email -> accountId.
	// Server/DC and the dummy test server take the raw name.
	private async resolveAssignee(user?: string): Promise<any | null> {
		if (!user) {
			return null
		}
		if (this.config.assigneeFormat === 'name') {
			return { name: user }
		}
		let email: string | null | undefined
		try {
			email = await this.p4.getEmail(user)
		}
		catch (err) {
			this.logger.printException(err, `Jira-on-skip: email lookup failed for '${user}'`)
			return null
		}
		if (!email) {
			return null
		}
		let accountId: string | null = null
		try {
			accountId = await this.client.findAccountIdByEmail(email)
		}
		catch (err) {
			// A transient lookup failure must not lose the ticket: fall through unassigned.
			this.logger.printException(err, `Jira-on-skip: accountId lookup failed for '${user}'; creating unassigned`)
			return null
		}
		return accountId ? { accountId } : null
	}
}

// A loopback jira url means we're talking to the local dummy server, not real Jira.
function isLoopbackUrl(url: string): boolean {
	let host = ''
	try {
		host = new URL(url).hostname
	}
	catch (err) {
		return false
	}
	return host === 'localhost' || host === '127.0.0.1' || host === '::1'
}

// name  -> Server/DC: Basic base64(username:token), assignee {name}
// accountId -> Cloud: Basic base64(email:apiToken), assignee resolved via email
function resolveJiraCreds(auth: any): {user: string, secret: string} | null {
	const format = auth.assigneeFormat === 'accountId' ? 'accountId' : 'name'
	const user = format === 'accountId' ? auth.email : auth.username
	const secret = auth.token
	if (!user || !secret) {
		return null
	}
	return { user, secret }
}

// The template issue key IS the project: 'OPS-100' -> 'OPS'. Skip tickets are filed into
// the same project as the template, so the project is never configured separately - it's
// the key prefix before the last '-'.
export function projectKeyFromIssue(templateIssue: string): string {
	const dash = templateIssue.lastIndexOf('-')
	return dash > 0 ? templateIssue.slice(0, dash) : templateIssue
}

// Per-bot: enabled only when the bot opts in and its jira block is complete.
export function jiraIsEnabled(botConfig: BotConfig): boolean {
	return !!(botConfig && botConfig.jiraOnSkip && botConfig.jira
		&& botConfig.jira.templateIssue)
}

// Mirrors bindBadgeHandler: registers the skip->Jira handler on a bot's events.
// No-op (registers nothing) unless the bot opts in and vault creds are present.
export function bindJiraReporter(events: BotEvents, branchGraph: BranchGraphInterface, logger: ContextualLogger, notifySkip?: JiraSkipNotifier) {
	const botConfig = events.botConfig
	if (!jiraIsEnabled(botConfig)) {
		return
	}
	const jira = botConfig.jira!

	const auth = RoboArgs.vault && RoboArgs.vault.jiraAuth
	if (!auth || !auth.url) {
		logger.warn(`Jira-on-skip enabled for '${events.botname}' but vault has no jira-auth; not registering`)
		return
	}

	const creds = resolveJiraCreds(auth)
	if (!creds) {
		logger.warn(`Jira-on-skip enabled for '${events.botname}' but vault jira-auth is incomplete; not registering`)
		return
	}

	// Basic-auth credentials are only as safe as the transport: refuse plain http to a
	// remote host so the base64 secret can't be recovered on the wire. Loopback is exempt.
	if (!/^https:/i.test(auth.url) && !isLoopbackUrl(auth.url)) {
		logger.warn(`Jira-on-skip: refusing non-https jira url for '${events.botname}' (credentials would be sent in the clear); not registering`)
		return
	}

	const config: JiraConfig = {
		url: auth.url,
		templateIssue: jira.templateIssue,
		redoStatus: jira.redoStatus || 'To Do',
		notRelevantStatus: jira.notRelevantStatus || 'Closed',
		reporterUser: creds.user,
		assigneeFormat: auth.assigneeFormat === 'accountId' ? 'accountId' : 'name',
		setFixVersion: jira.setFixVersion !== false,
		fixVersionPattern: jira.fixVersionPattern || '',
		assignSkipper: jira.assignSkipper !== false
	}

	const client = new JiraClient(config.url, creds)
	const p4 = PerforceContext.getServerContext(logger)
	events.registerHandler(new JiraReporter(client, config, branchGraph, p4, logger, notifySkip))
	logger.info(`Enabled Jira-on-skip reporting for '${events.botname}' (project ${projectKeyFromIssue(config.templateIssue)})`)
}
