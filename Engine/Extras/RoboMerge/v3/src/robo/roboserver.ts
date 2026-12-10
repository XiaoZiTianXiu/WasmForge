// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
import * as Sentry from '@sentry/node';
import * as fs from 'fs';
import { Marked, Parser, Renderer, RendererObject, Tokens } from 'marked';
import * as querystring from 'querystring';
import { Arg, readProcessArgs } from '../common/args';
import { ContextualLogger, sanitizeError } from '../common/logger';
import { PerforceContext } from '../common/perforce';
import { AppInterface, ensureRegExp, getCookie, Handler, RequestOpts, WebRequest, WebServer } from '../common/webserver';
import { OperationReturnType } from './ipc';
import { MCPContext } from './mcp-dispatch';
import { serveMcpRequest } from './mcp-jsonrpc';
import { MCPMode, parseMCPMode, READ_ONLY_CALLER_MESSAGE, resolveMode, retainedMode } from './mcp-mode';
import { SHARED_ARGS } from './shared-args';
import { postToRobomergeAlerts } from './notifications';
import { OktaClaims, validateOktaJwt } from './okta-jwt';
import {
	buildAuthorizeUrl,
	buildCallbackUrl,
	exchangeCodeForTokens,
	fetchUserInfo,
	generatePkce,
	generateStateAndNonce,
	loadOktaConfig,
	OktaConfig,
	sanitizeRedirect
} from './okta-oauth';
import { AuthData, getSentryUser, Session } from './session';
import { Status } from './status';

import * as Mustache from 'mustache'

// Heading anchor ids, using the slug rules of marked 4's headerIds so existing #links keep working
function slugify(text: string, seen: Map<string, number>) {
	let slug = text.toLowerCase().trim()
		.replace(/<[!\/a-z].*?>/ig, '')
		.replace(/[\u2000-\u206F\u2E00-\u2E7F\\'!"#$%&()*+,./:;<=>?@[\]^`{|}~]/g, '')
		.replace(/\s/g, '-')
	const count = seen.get(slug)
	if (count !== undefined) {
		seen.set(slug, count + 1)
		slug = `${slug}-${count + 1}`
	}
	seen.set(slug, 0)
	return slug
}

// marked calls these with the full Renderer as 'this', so the defaults can be called through it
function helpRenderer(): RendererObject {
	const slugs = new Map<string, number>()
	return {
		heading({tokens, depth}) {
			const id = slugify(this.parser.parseInline(tokens, this.parser.textRenderer), slugs)
			return `<h${depth} id="${id}">${this.parser.parseInline(tokens)}</h${depth}>\n`
		},

		// Add some bootstrap classes to enhance rendering
		table(token) {
			return Renderer.prototype.table.call(this as Renderer, token)
				.replace('<table>', '<table class="table table-responsive table-hover table-bordered table-striped" align="center">')
				.replace('<thead>', '<thead class="thead-light">')
		},

		image(token) {
			return Renderer.prototype.image.call(this as Renderer, token).replace('<img', '<img class="rounded mx-auto d-block"')
		}
	}
}

// Nested list of links to every heading, matching the ids helpRenderer gives them
function buildToc(markdown: string) {
	const md = new Marked()
	const headings: Tokens.Heading[] = []
	md.walkTokens(md.lexer(markdown), token => {
		if (token.type === 'heading') {
			headings.push(token as Tokens.Heading)
		}
	})

	const minDepth = Math.min(...headings.map(h => h.depth))
	const parser = new Parser()
	const slugs = new Map<string, number>()
	return headings.map(h => {
		const text = parser.parseInline(h.tokens, parser.textRenderer)
		return `${'  '.repeat(h.depth - minDepth)}- [${text.replace(/[\[\]\\]/g, '\\$&')}](#${slugify(text, slugs)})`
	}).join('\n') + '\n'
}

// Allows instance to skip over sign-in and HTTPS
const roboserverStartupLogger = new ContextualLogger('Roboserver Startup')

// counting calls to branches just out of interest
export let branchesRequests = 0

// Transient, in-memory record of each user's most recent sign-in (raw groups + the
// mapping result), for self-service diagnosis via /api/whoami
const lastLoginDiagByUser = new Map<string, any>()

// Bearer auth resolves groups from Okta's userinfo endpoint (the lean custom-AS
// access token carries none). Cache the result per user with a short TTL so a
// polling programmatic client doesn't trigger a userinfo round-trip on every API
// call; group changes still propagate within the TTL.
const bearerGroupsByUser = new Map<string, { groups: string[]; expiresAt: number }>()
const BEARER_GROUPS_CACHE_TTL_MS = 5 * 60 * 1000

// RoboArgs.Init clears the bot's override on every respawn, so the last lowered
// mode is held here to keep it applied. Only setTweakable clears it: from here a
// respawn and a reset both look like the bot reporting the deployed value.
let lastLoweredMcpMode: MCPMode | undefined

function mcpCeiling(): MCPMode {
	return parseMCPMode(ENVIRONMENT.mcpMode) ?? 'off'
}

let ENVIRONMENT: {[param: string]: any}
(() => {
	const COMMAND_LINE_ARGS: {[param: string]: (Arg<any>)} = {
		...SHARED_ARGS,
		devModeUser: {
			match: /^-devModeUser=(.+)$/,
			env: 'ROBO_DEV_MODE_USER',
			dflt: ''
		},
		devModeAdmin: {
			match: /^(-devModeAdmin)$/,
			parse: str => str === "false" ? false : true,
			env: 'ROBO_DEV_MODE_ADMIN',
			dflt: true
		},
		useAuthInDev: {
			match: /^(-useAuthInDev)$/,
			parse: str => str === "false" ? false : true,
			env: 'ROBO_USE_AUTH_IN_DEV',
			dflt: false
		},
		oktaSignIn: {
			match: /^(-oktaSignIn)$/,
			parse: str => str === "false" ? false : true,
			env: 'OKTA_SIGN_IN',
			dflt: false
		},
		// Accept an Okta access token as `Authorization: Bearer <token>` on API
		// routes for programmatic (non-browser) access. On by default; set
		// OKTA_BEARER_API=false (or -oktaBearerApi=false) to disable.
		oktaBearerApi: {
			match: /^(-oktaBearerApi)$/,
			parse: str => str === "false" ? false : true,
			env: 'OKTA_BEARER_API',
			dflt: true
		},
		ldapSignIn: {
			match: /^(-ldapSignIn)$/,
			parse: str => str === "false" ? false : true,
			env: 'LDAP_SIGN_IN',
			dflt: true
		},
	}

	const env = readProcessArgs(COMMAND_LINE_ARGS, roboserverStartupLogger)
	if (!env) {
		process.exit(1)
	}
	ENVIRONMENT = env
})()

if (ENVIRONMENT.devMode) {
	roboserverStartupLogger.warn('Running in DEV_MODE')
}
if (ENVIRONMENT.previewOnly) {
	roboserverStartupLogger.warn('Running in PREVIEW_MODE')
}

function readUtf8File(path: string) {
	return new Promise<string>((done, fail) =>
		fs.readFile(path, 'utf8', (err: NodeJS.ErrnoException | null, content: string) =>
			err ? fail(err) : done(content)))
}

/** A page whose link-preview tags need this instance's address, written as {{externalUrl}}. */
async function readPageWithUrl(path: string, externalUrl: string) {
	return (await readUtf8File(path)).split('{{externalUrl}}').join(externalUrl.replace(/\/$/, ''))
}

interface SecureRequestOpts extends RequestOpts {
	requiredTags?: string[]
	// Skip the write check on a non-GET route that does its own (POST /mcp).
	allowReadOnly?: boolean
}

function SecureHandler(verb: string, route: RegExp | string, opts?: SecureRequestOpts) {
	return (_target: RoboWebApp, _funcName: string, desc: PropertyDescriptor) => {
		const originalMethod = desc.value

		const func: any = async function (this: RoboWebApp, ...args: any[]) {
			const isWrite = verb !== 'GET' && !(opts && opts.allowReadOnly)
			const redirectResult = await this.redirect(this.secure, opts && opts.requiredTags, isWrite)
			if (redirectResult) {
				return redirectResult
			}
			return await originalMethod.call(this, ...args)
		}

		func.verb = verb
		func.route = ensureRegExp(route)
		func.secure = true
		if (opts) {
			func.opts = opts
		}

		desc.value = func
		return desc
	}
}

interface BackendFunctions {
	sendMessage: (msg: string, args?: any[]) => any,
	getLogTail: Function | null
	getLastCrash: Function
	stopBot: Function
	startBot: Function
}

export class RoboServer {

	constructor(externalUrl: string, sendMessage: (msg: string, args?: any[]) => any, getLogTail: Function | null,
		getLastCrash: Function, stopBot: Function, startBot: Function, behindLoadBalancer?: boolean) {
		this.server = new WebServer(this.roboserverLogger, behindLoadBalancer)
		this.functions = {
			sendMessage: sendMessage,
			getLogTail: getLogTail,
			getLastCrash: getLastCrash,
			stopBot: stopBot,
			startBot: startBot
		}

		//this.server.addFileMapping('/', 'index.html')
		// `/login` is served by the GET /login handler on RoboWebApp — it serves
		// the page on plain visits and handles the Okta OAuth callback when ?code=
		// is present.

		// Visual-only mock pages under /mocks/. These serve canned data so the
		// dashboard, skip, stomp, and trackchange flows can be evaluated for
		// correctness without putting a live server into a specific state.
		this.server.addFileMapping('/mocks', 'mocks/index.html')
		this.server.addFileMapping('/mocks/', 'mocks/index.html')
		this.server.addFileMapping('/mocks/*.html', 'mocks/$1.html')
		this.server.addFileMapping('/mocks/*.js', 'mocks/$1.js')

		this.server.addFileMapping('/js/*.js', 'js/$1.js')
		this.server.addFileMapping('/css/*.css', 'css/$1.css')
		this.server.addFileMapping('/img/*.png', 'images/$1.png')
		this.server.addFileMapping('/img/*.jpg', 'images/$1.jpg')
		this.server.addFileMapping('/img/*.gif', 'images/$1.gif')
		this.server.addFileMapping('/img/background/*.png', 'images/background/$1.png')
		this.server.addFileMapping('/img/background/*.jpg', 'images/background/$1.jpg')
		this.server.addFileMapping('/img/background/*.gif', 'images/background/$1.gif')

		// Fonts
		this.server.addFileMapping('/webfonts/*.eot', 'webfonts/$1.eot', {filetype: 'application/octet-stream'})
		this.server.addFileMapping('/webfonts/*.svg', 'webfonts/$1.svg', {filetype: 'application/octet-stream'})
		this.server.addFileMapping('/webfonts/*.ttf', 'webfonts/$1.ttf', {filetype: 'application/octet-stream'})
		this.server.addFileMapping('/webfonts/*.woff', 'webfonts/$1.woff', {filetype: 'application/octet-stream'})
		this.server.addFileMapping('/webfonts/*.woff2', 'webfonts/$1.woff2', {filetype: 'application/octet-stream'})
		
		this.server.addApp(RoboWebApp, (req: WebRequest) => new RoboWebApp(req, this.server.secure, this.functions, externalUrl, this.roboserverLogger));
	}

	open(...args: any[]) {
		return this.server.open(...args)
	}

	close() {
		return this.server.close()
	}

	isSecure() {
		return this.server.secure
	}

	// Don't create a child from Watchdog process, just make a new toplevel logger
	private readonly roboserverLogger: ContextualLogger = new ContextualLogger('RoboServer')
	private server: WebServer
	private functions: BackendFunctions
}

class RoboWebApp implements AppInterface {
	private readonly webAppLogger: ContextualLogger
	private authData: AuthData | null = null
	private renewedAuthToken: string | null = null

	// could put access to various parts of request in an App base class?
	constructor(
		private request: WebRequest, 
		public secure: boolean, 
		private functions: BackendFunctions, 
		private externalUrl: string, 
		parentLogger: ContextualLogger) {
		this.webAppLogger = parentLogger.createChild('WebApp')
	}

	@SecureHandler('GET', '/', {filetype: 'text/html'})
	indexPage() {
		return readPageWithUrl('public/index.html', this.externalUrl)
	}

	@SecureHandler('GET', '/allbots', {filetype: 'text/html'})
	allBotsPage() {
		return readUtf8File('public/allbots.html')
	}

	@SecureHandler('GET', '/trackchange/*', {filetype: 'text/html'})
	async trackChange(clStr: string) {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const cl = parseInt(clStr)
		if (isNaN(cl)) {
			return {statusCode: 400, message: 'Invalid changelist number'}
		}

		const params = new URLSearchParams()
		params.set('cl', cl.toString())
		for (const key of ['bots', 'depots', 'streams']) {
			const val = this.request.url.searchParams.get(key)
			if (val) params.set(key, val)
		}
		const query = `/trackchange?${params.toString()}`

		const swarmURL = PerforceContext.getServerConfig()?.swarmURL
		const template = await readUtf8File('public/trackchange.html')
		return Mustache.render(template, {cl, query, swarmURL})
	}

	@SecureHandler('GET', '/trackchange/*/*', {filetype: 'text/html'})
	async trackChangeOnServer(serverId: string, clStr: string) {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const cl = parseInt(clStr)
		if (isNaN(cl)) {
			return {statusCode: 400, message: 'Invalid changelist number'}
		}

		if (!/^[\w\-\.]+$/.test(serverId)) {
			return {statusCode: 400, message: 'Invalid server ID'}
		}

		const params = new URLSearchParams()
		params.set('cl', cl.toString())
		params.set('serverId', serverId)
		for (const key of ['bots', 'depots', 'streams']) {
			const val = this.request.url.searchParams.get(key)
			if (val) params.set(key, val)
		}
		const query = `/trackchange?${params.toString()}`

		const swarmURL = PerforceContext.getServerConfig(serverId)?.swarmURL
		const template = await readUtf8File('public/trackchange.html')
		return Mustache.render(template, {cl, query, swarmURL})
	}

	@SecureHandler('GET', '/backout/*', {filetype: 'text/html'})
	async backoutPage(clStr: string) {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const cl = parseInt(clStr)
		if (isNaN(cl)) {
			return {statusCode: 400, message: 'Invalid changelist number'}
		}

		const serverId = this.request.url.searchParams.get('serverId') || ''
		if (serverId && !/^[\w\-\.]+$/.test(serverId)) {
			return {statusCode: 400, message: 'Invalid server ID'}
		}

		const swarmURL = PerforceContext.getServerConfig(serverId || undefined)?.swarmURL
		const template = await readUtf8File('public/backout.html')
		return Mustache.render(template, {cl, serverId, swarmURL})
	}

	@SecureHandler('GET', '/trackchange')
	getTrackedChanges() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const tagsObj: {[key: string]: boolean} = {}
		for (const tag of this.authData.tags) {
			tagsObj[tag] = true
		}

		return this.sendMessage('trackChange', [this.getQueryFromSecure(), tagsObj])
	}

	@SecureHandler('GET', '/api/backout/verify')
	verifyBackout() {
		return this.sendMessage('verifyBackout', [this.getQueryFromSecure()])
	}

	@SecureHandler('POST', '/api/backout/execute')
	executeBackout() {
		return this.sendMessage('executeBackout', [this.getQueryFromSecure()])
	}

	@SecureHandler('POST', '/api/shelf/submit_as')
	submitShelfAs() {
		return this.sendMessage('submitShelfAs', [this.getQueryFromSecure()])
	}


	@Handler('GET', '/preview/*', {filetype: 'text/html'})
	previewNoBot(clStr: string) {
		return this.preview(clStr)
	}

	@Handler('GET', '/preview.html', {filetype: 'text/html'}) 
	previewNoBotHtml() {
		const clStr = this.request.url.searchParams.get('cl')
		return clStr ? this.preview(clStr) : {statusCode: 400, message: "Query argument cl required"}
	}

	@Handler('GET', '/preview/*/*', {filetype: 'text/html'})
	async preview(clStr: string, singleBot?: string) {

		const cl = parseInt(clStr)
		if (isNaN(cl)) {
			return {statusCode: 400, message: 'Invalid changelist number'}
		}

		if (singleBot && !/^[\w\-\.]+$/.test(singleBot)) {
			return {statusCode: 400, message: 'Invalid bot name'}
		}

		let query = `/preview?cl=${cl}`
		if (singleBot) {
			query += '&bot=' + encodeURIComponent(singleBot)
		}

		const template = await readUtf8File('public/preview.html')
		return Mustache.render(template, {cl, query})
	}

	@Handler('GET', '/preview') 
	previewData() {
		const queryObj: {[key: string]: string} = {}
		for (const [key, val] of this.request.url.searchParams) {
			queryObj[key] = val
		}

		return this.sendMessage('preview', [queryObj.cl, queryObj.bot || ''])
	}

	private static async renderMarkdownFile(filename: string) {
		const helpWrapper = fs.readFileSync('public/markdown-template.html', 'utf8')
		let markdown = fs.readFileSync(filename, 'utf8')

		// Generate a table of contents and replace the designated token (<!--toc-->) with it
		markdown = markdown.replace(/<!--\s*toc\s*-->/ig, () => buildToc(markdown))

		const html = new Marked({gfm: true, silent: true, renderer: helpRenderer()}).parse(markdown, {async: false})
		return helpWrapper.replace('[RENDERED_MARKDOWN_GOES_HERE]', () => html)
	}

	@Handler('GET', '/help', {filetype: 'text/html'}) 
	renderHelp() { return RoboWebApp.renderMarkdownFile('README.md') }

	@Handler('GET', '/contact', {filetype: 'text/html'})
	renderContactInfo() { return RoboWebApp.renderMarkdownFile('ContactInfo.md') }

	// Browsers open /api/* endpoints directly when the user clicks a footer
	// button (Logs / Last Crash / P4 Tasks / Branch Data). The raw text/JSON
	// rendered by the browser doesn't pick up the dark-mode CSS. When the
	// request looks like a browser navigation (Accept: text/html), wrap the
	// payload in a minimal HTML doc that loads the theme stylesheets.
	// XHR/curl callers (Accept: application/json or */*) still get raw data.
	private wantsHtml(): boolean {
		const accept = this.request.headers?.['accept']
		const acceptStr: string = Array.isArray(accept) ? (accept[0] || '') : (accept || '')
		return typeof acceptStr === 'string' && acceptStr.indexOf('text/html') !== -1
	}

	// saveName adds a Save button that downloads the shown text as <saveName>-<time>.log.
	private wrapApiHtml(rawContent: any, title: string, saveName?: string): any {
		// Accept strings, plain objects, anything. Strings render as-is;
		// everything else is pretty-printed JSON so "[object Object]" never
		// leaks through (the last_crash endpoint, for example, returns an
		// object describing the crash, not a string).
		const text = typeof rawContent === 'string'
			? rawContent
			: JSON.stringify(rawContent, null, 2)
		const escaped = text
			.replace(/&/g, '&amp;')
			.replace(/</g, '&lt;')
			.replace(/>/g, '&gt;')
		const html = `<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<title>ROBOMERGE - ${title}</title>
<link rel="icon" href="/img/robo-r.png" type="image/png">
<link rel="stylesheet" href="/css/main.css">
<link rel="stylesheet" href="/css/darkmode.css">
<script src="/js/dark-mode.js"></script>
${saveName ? '<script src="/js/save-log.js"></script>' : ''}
<style>
	body { margin: 0; padding: 0 0 2em 0; font-family: sans-serif; }
	.api-header .api-save { margin-left: auto; padding: 0.2em 0.9em; font-size: 0.85rem; cursor: pointer; color: inherit; background: transparent; border: 1px solid var(--rm-table-border, #ccc); border-radius: 4px; }
	.api-header { display: flex; align-items: center; padding: 0.5em 1em; border-bottom: 1px solid var(--rm-table-border, #ddd); }
	.api-header img { height: 2em; margin-right: 0.75em; }
	.api-header h1 { margin: 0; font-size: 1rem; font-weight: 600; opacity: 0.8; }
	pre.api-output { margin: 1em; padding: 1em; border: 1px solid var(--rm-table-border, #ddd); border-radius: 4px; background: var(--rm-card-bg, #fafafa); overflow: auto; font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; font-size: 0.85rem; white-space: pre-wrap; word-break: break-word; }
</style>
</head>
<body>
<div class="api-header">
	<a href="/"><img id="logoimg" src="/img/logo.png" alt="Robomerge"></a>
	<h1>${title}</h1>
	${saveName ? `<button type="button" class="api-save" data-save-from="apiOutput" data-save-name="${saveName}">Save</button>` : ''}
</div>
<pre id="apiOutput" class="api-output">${escaped}</pre>
</body>
</html>`
		return {
			statusCode: 200,
			message: html,
			headers: [['Content-Type', 'text/html; charset=utf-8']]
		}
	}

	@SecureHandler('GET', '/logs', {filetype: 'text/html'})
	logsPage() {
		return readUtf8File('public/logs.html')
	}

	// Bots, nodes and edges the caller may read logs for, and whether the caller may also read
	// the server (non-bot) log. The bot process decides, from the caller's tags.
	@SecureHandler('GET', '/api/logs/sources', {headers: [['Cache-Control', 'no-store']]})
	async getLogSources() {
		const result = await this.sendMessage('getLogSources', [await this.getLogQuery()])
		return RoboWebApp.noStore(result)
	}

	// Per-bot log lines, filtered by bot/node/edge/level and paged with a cursor. Open to anyone
	// who can see the bot; server lines need the nonBotLogTags tweakable (admin always can).
	@SecureHandler('GET', '/api/logs', {headers: [['Cache-Control', 'no-store']]})
	async getLogs() {
		const result = await this.sendMessage('getLogs', [await this.getLogQuery()])
		return RoboWebApp.noStore(result)
	}

	// The stand-ins of the caller's groups, looked up in the loaded ldap.cfg.json on each request
	// rather than kept in the session, so a stand-in changed in the config (and loaded at the next
	// restart) applies to people who are already signed in. Empty (every depot path hidden) when
	// the config could not be loaded.
	private async currentP4Users(): Promise<string[]> {
		if (!await this.ldapConfigLoaded('log viewers get no stand-ins')) {
			return []
		}
		return Session.groupsToP4Users(this.authData ? this.authData.p4Groups || [] : [])
	}

	// The signed-in caller's write access: whether they are read-only, and the tags their writes
	// carry (see Session.writeTags). Fails closed when the config cannot load.
	private async callerAccess(): Promise<{readOnly: boolean, writeTags: Set<string>}> {
		const groups = this.authData!.p4Groups || []
		if (groups.length === 0) {
			return {readOnly: false, writeTags: this.authData!.tags}
		}
		if (!await this.ldapConfigLoaded(`${this.authData!.user} is treated as read-only`)) {
			return {readOnly: true, writeTags: new Set()}
		}
		return {readOnly: Session.isReadOnly(groups), writeTags: Session.writeTags(groups, this.authData!.tags)}
	}

	private async ldapConfigLoaded(consequence: string): Promise<boolean> {
		try {
			await Session.ensureLdapConfig(this.webAppLogger)
			return true
		}
		catch (err) {
			this.webAppLogger.warn(sanitizeError(`Could not load ldap.cfg.json, so ${consequence}: ${err}`))
			return false
		}
	}

	private async getLogQuery() {
		const query = this.getQueryFromSecure()
		query.p4Users = (await this.currentP4Users()).join(',')
		return query
	}

	// The bot process is absent, paused or restarting, so there is no log to read.
	private static readonly botProcessUnavailable = { statusCode: 503, message: 'RoboMerge is not running or is restarting; try again shortly' }

	// The reply differs per viewer, so no cache may keep it for someone else. A success is
	// returned as its bare data, because the web server sends the whole wrapper when a result
	// carries data; no-store comes from the route options. An error sets its own header.
	private static noStore(result: any) {
		const reply = result || RoboWebApp.botProcessUnavailable
		if (reply.statusCode === 200 && reply.data) {
			return reply.data
		}
		return { ...reply, headers: [['Cache-Control', 'no-store']] }
	}

	// The unfiltered tail of the watchdog's output: every bot's lines, unredacted.
	@SecureHandler('GET', '/api/logs/raw', {requiredTags: ['admin']})
	getRawLogs() {
		// logs are only available in IPC mode
		const raw = this.functions.getLogTail ? this.functions.getLogTail() : '<logs not available>'
		return this.wantsHtml() ? this.wrapApiHtml(raw, 'Logs', 'robomerge-raw') : raw
	}

	@SecureHandler('GET', '/api/last_crash', {requiredTags: ['admin']})
	getLastCrash() {
		const raw = (this.functions.getLastCrash && this.functions.getLastCrash()) || 'No crashes (yay!).'
		return this.wantsHtml() ? this.wrapApiHtml(raw, 'Last Crash') : raw
	}

	@SecureHandler('POST', '/api/control/start', {requiredTags: ['fte']})
	startBot() {
		this.webAppLogger.info('Restart requested by: ' + this.authData!.user)
		this.functions.startBot()
		return 'OK'
	}

	@SecureHandler('POST', '/api/control/stop', {requiredTags: ['fte']})
	stopBot() {
		this.webAppLogger.info('Emergency stop requested by: ' + this.authData!.user)

		this.functions.stopBot()
		return 'OK'
	}

	// Used in automation, return simple true or false
	@SecureHandler('GET', '/api/control/isrunning/*')
	async getIsRunning(botname: string): Promise<boolean> {
		const result = await this.sendMessage('getIsRunning', [botname, this.getQueryFromSecure()])
		return result.data ? new Boolean(result.data).valueOf() : false
	}

	@SecureHandler('POST', '/api/control/restart-bot/*', {requiredTags: ['fte']})
	async restartBot(botname: string) {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		return await this.sendMessage('restartBot', [botname, this.authData.user])
	}

	// not SecureHandler, so it doesn't get redirected
	@Handler('POST', '/dologin')
	async login() {
		// Login fixation defense: refuse cross-origin POSTs. Without this, an
		// attacker can host a page that auto-POSTs their own credentials here;
		// the Set-Cookie response plants the attacker's session in the victim's
		// browser regardless of where the request came from.
		if (!this.isSameOrigin()) {
			return {statusCode: 403, message: 'cross-origin login not permitted'}
		}

		if (!this.request.reqData) {
			return {statusCode: 400, message: 'no log-in data received'}
		}

		const creds = querystring.parse(this.request.reqData)
		if (!creds.user || Array.isArray(creds.user) || !creds.password || Array.isArray(creds.password)) {
			return {statusCode: 400, message: 'invalid log-in data'}
		}

		const token = await Session.login({user: creds.user, password: creds.password}, this.webAppLogger);
		if (!token) {
			return {statusCode: 401, message: 'invalid credentials'}
		}

		// Set the cookie server-side so it gets HttpOnly + SameSite. Previously
		// the client wrote the cookie via document.cookie, which prevented
		// HttpOnly.
		return {statusCode: 200, message: 'ok', headers: [
			['Set-Cookie', this.buildAuthCookie(token)],
			['Cache-Control', 'no-store'],
			['Pragma', 'no-cache']
		] as [string, string][]}
	}

	// Clear the auth cookie server-side. The browser must see Set-Cookie with
	// Max-Age=0 to drop an HttpOnly cookie — document.cookie writes from JS
	// can't reach it.
	@Handler('POST', '/dologout')
	async logout() {
		// CSRF defense: refuse cross-origin POSTs. Forced-logout is annoying
		// rather than catastrophic, but the check is cheap.
		if (!this.isSameOrigin()) {
			return {statusCode: 403, message: 'cross-origin logout not permitted'}
		}
		return {statusCode: 200, message: 'ok', headers: [
			['Set-Cookie', this.buildClearAuthCookie()],
			['Cache-Control', 'no-store'],
			['Pragma', 'no-cache']
		] as [string, string][]}
	}

	// Step 1 of Okta sign-in: build the authorize URL with PKCE + state + nonce,
	// stash everything we need to verify the callback in a signed short-lived
	// cookie, and 302 the browser to Okta. The browser never sees Okta tokens —
	// they come back to the server on the callback path below.
	@Handler('GET', '/oktaStart')
	async oktaStart() {
		if (!ENVIRONMENT.oktaSignIn) {
			return {statusCode: 404, message: 'Okta sign-in is not enabled on this instance'}
		}

		let cfg
		try {
			cfg = await loadOktaConfig(this.webAppLogger)
		}
		catch (err) {
			this.webAppLogger.warn(`oktaStart: failed to load Okta config: ${err}`)
			return {statusCode: 500, message: 'Okta sign-in is not configured'}
		}

		const redirectAfterLogin = sanitizeRedirect(this.request.url.searchParams.get('redirect'))
		const { verifier, challenge } = generatePkce()
		const { state, nonce } = generateStateAndNonce()
		const redirectUri = buildCallbackUrl(this.externalUrl)

		const authorizeUrl = buildAuthorizeUrl(cfg, { state, nonce, challenge, redirectUri })

		const stateToken = Session.mintStateToken({ state, nonce, codeVerifier: verifier, redirect: redirectAfterLogin }, 600)
		const stateCookie = `oauth_state=${stateToken}; Max-Age=600; Path=/; HttpOnly; SameSite=Lax${this.secure ? '; Secure' : ''}`

		return {statusCode: 302, message: '', headers: [
			['Location', authorizeUrl],
			['Set-Cookie', stateCookie],
			['Cache-Control', 'no-store'],
			['Pragma', 'no-cache']
		] as [string, string][]}
	}

	// `/login` is the sign-in page AND the registered Okta redirect URI. When
	// the browser comes back from Okta the URL carries ?code=&state=, which we
	// detect here and run as the callback. Plain visits get the static HTML.
	@Handler('GET', '/login', {filetype: 'text/html'})
	async loginPage() {
		const code = this.request.url.searchParams.get('code')
		const state = this.request.url.searchParams.get('state')
		const oktaError = this.request.url.searchParams.get('error')

		if (oktaError) {
			const desc = this.request.url.searchParams.get('error_description') || ''
			this.webAppLogger.warn(`Okta callback returned error: ${oktaError} - ${desc}`)
			return {statusCode: 400, message: `Okta sign-in failed: ${oktaError}`}
		}

		if (code && state) {
			return this.handleOktaCallback(code, state)
		}

		return readPageWithUrl('public/login.html', this.externalUrl)
	}

	private async handleOktaCallback(code: string, state: string) {
		if (!ENVIRONMENT.oktaSignIn) {
			return {statusCode: 400, message: 'Okta sign-in is not enabled on this instance'}
		}

		const stateCookie = getCookie(this.getCookies(), 'oauth_state')
		if (!stateCookie) {
			return {statusCode: 400, message: 'Missing oauth state cookie — sign-in flow expired or did not start on this server'}
		}

		const stateData = Session.verifyStateToken<{ state: string; nonce: string; codeVerifier: string; redirect: string }>(stateCookie)
		if (!stateData) {
			return {statusCode: 400, message: 'Invalid or expired oauth state'}
		}

		if (stateData.state !== state) {
			return {statusCode: 400, message: 'OAuth state mismatch'}
		}

		let cfg
		try {
			cfg = await loadOktaConfig(this.webAppLogger)
		}
		catch (err) {
			this.webAppLogger.warn(`oktaCallback: failed to load Okta config: ${err}`)
			return {statusCode: 500, message: 'Okta sign-in is not configured'}
		}

		const redirectUri = buildCallbackUrl(this.externalUrl)

		let tokens
		try {
			tokens = await exchangeCodeForTokens(cfg, { code, codeVerifier: stateData.codeVerifier, redirectUri })
		}
		catch (err) {
			this.webAppLogger.warn(`oktaCallback: token exchange failed: ${err}`)
			return {statusCode: 400, message: 'Okta sign-in failed: could not exchange code for tokens'}
		}

		const claims = await validateOktaJwt(tokens.idToken, cfg.issuer, cfg.clientId, stateData.nonce)
		if (!claims) {
			return {statusCode: 400, message: 'Okta sign-in failed: id_token verification failed'}
		}

		const groups: string[] = Array.isArray(claims.groups) ? claims.groups : []

		const user = claims.preferred_username || claims.sub
		const displayName = claims.name || user

		// bot-group -> tag mapping lives in the LDAP config; make sure it's loaded
		await Session.ensureLdapConfig(this.webAppLogger)
		const tags = Session.groupsToTags(groups)

		lastLoginDiagByUser.set(user, {
			at: new Date().toISOString(),
			method: 'okta',
			oktaGroups: groups,
			resolvedTags: [...tags]
		})

		const authToken = Session.authDataToToken({ user, displayName, tags, p4Groups: Session.p4GroupsOf(groups) }, 'okta')

		const authCookie = this.buildAuthCookie(authToken)

		this.webAppLogger.info(`Okta sign-in successful: ${user} (${groups.length} groups, tags: ${[...tags].join(',') || 'none'})`)

		return {statusCode: 302, message: '', headers: [
			['Location', stateData.redirect],
			['Set-Cookie', authCookie],
			['Cache-Control', 'no-store'],
			['Pragma', 'no-cache']
		] as [string, string][]}
	}

	// Peer endpoint for Slack interactive payloads that landed on another instance
	// in the Socket Mode pool. The forwarding instance POSTs the raw Slack payload
	// here; we proxy it to the child via IPC so dispatch runs in the process that
	// holds the Slack context. Auth validation happens on the child side against
	// the app-level token loaded from the vault.
	@Handler('POST', '/slack/forward')
	async slackForward(): Promise<any> {
		const authHeader = this.request.headers?.['authorization']
		const authStr = Array.isArray(authHeader) ? authHeader[0] : authHeader

		if (!this.request.reqData) {
			return { statusCode: 400, message: 'Missing payload' }
		}

		const result = await this.functions.sendMessage('slackForward', [authStr, this.request.reqData])

		// view_submission dispatch may return a response_action JSON payload in
		// result.message; echo it back as JSON so the caller can relay it to Slack
		// in the envelope ACK.
		if (result?.message && typeof result.message === 'string') {
			try {
				const parsed = JSON.parse(result.message)
				if (parsed?.response_action) {
					return { statusCode: 200, message: JSON.stringify(parsed), headers: [['Content-Type', 'application/json']] }
				}
			}
			catch { /* not JSON — fall through */ }
		}
		return { statusCode: result?.statusCode ?? 200, message: result?.message ?? '' }
	}

	@Handler('GET', '/signInMethod')
	async signInMethod() {
		const signIn = {
			okta: ENVIRONMENT.oktaSignIn,
			ldap: ENVIRONMENT.ldapSignIn
		};
		return signIn;
	}

	@Handler('GET', '/helpPageURL')
	async helpPageURL() {
		return ENVIRONMENT.helpPageURL
	}

	@SecureHandler('PUT', '/api/control/verbose/*')
	async setVerbose(onOff: string): Promise<OperationReturnType> {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}
		return await this.sendMessage('setVerbose', [onOff.toLowerCase() === 'on'])
	}

	//@SecureHandler('POST', '/api/control/verbosity/*', {requiredTags: ['admin']})
	@SecureHandler('PUT', '/api/control/verbosity/*', {requiredTags: ['admin']})
	async setVerbosity(level: string): Promise<OperationReturnType> {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		return await this.sendMessage('setVerbosity', [level.toLowerCase()])
	}

	// Self-service auth diagnosis: returns only the caller's own identity, resolved
	// tags, and the raw groups from their most recent sign-in. Any authenticated user
	// may call it -- no requiredTags -- so a user who resolved to zero tags can still
	// see why. knownKeys is admin-only (see Session.getBotGroupKeys).
	@SecureHandler('GET', '/api/whoami')
	async whoami() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const data = {
			user: this.authData.user,
			displayName: this.authData.displayName,
			tags: [...this.authData.tags],
			readOnly: (await this.callerAccess()).readOnly,
			knownKeys: Session.getBotGroupKeys(this.authData.tags),
			lastLogin: lastLoginDiagByUser.get(this.authData.user) || null
		}

		return this.wantsHtml()
			? this.wrapApiHtml(JSON.stringify(data, null, 2), 'Who Am I')
			: data
	}

	@SecureHandler('GET', '/api/user/*/workspaces')
	async getWorkspaces(serverID: string): Promise<OperationReturnType> {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		return await this.sendMessage('getWorkspaces', [this.authData.user, serverID])
	}

	@SecureHandler('POST', '/mcp', {allowReadOnly: true})
	async mcp() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const access = await this.callerAccess()
		const ctx: MCPContext = {
			user: this.authData.user,
			displayName: this.authData.displayName,
			tags: this.authData.tags,
			readOnly: access.readOnly,
			writeTags: access.writeTags,
			p4Users: await this.currentP4Users(),
			knownKeys: Session.getBotGroupKeys(this.authData.tags),
			sendMessage: (msg: string, args?: any[]) => this.sendMessage(msg, args)
		}

		const contentType = this.request.headers?.['content-type']
		const contentTypeStr = (Array.isArray(contentType) ? contentType[0] : contentType) || ''

		return await serveMcpRequest(
			await this.resolveMcpMode(), contentTypeStr, this.request.reqData || '', ctx)
	}

	private async resolveMcpMode(): Promise<MCPMode> {
		const ceiling = mcpCeiling()
		let reported: any
		try {
			const result = await this.sendMessage('getMcpMode')
			reported = result && result.data
		}
		catch (err) {
			this.webAppLogger.warn(`MCP mode: could not read the live value (${err}); using "${lastLoweredMcpMode || ceiling}"`)
			return lastLoweredMcpMode || ceiling
		}
		const resolved = resolveMode(ceiling, reported, lastLoweredMcpMode)
		if (resolved.warning) {
			this.webAppLogger.warn(resolved.warning)
		}
		lastLoweredMcpMode = resolved.lastLowered
		return resolved.mode
	}

	@SecureHandler('GET', '/api/branches')
	async getBranches() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		++branchesRequests

		const setDebugData = (scope: Sentry.Scope, status: any) => {
			scope.setTag('operation', 'getBranches')
			scope.setUser(getSentryUser(this.authData!))
			if (!status) {
				scope.setExtra('status', status)
			} else {
				scope.setExtra('status', JSON.stringify(status))
				scope.setExtra('status.statusCode', status.statusCode)
			}

		}

		// Status might be null if sendMessage fails, in which case we send only auth data
		// The bot process caches the write tags for Slack actions, which have no session.
		const query = this.getQueryFromSecure()
		const access = await this.callerAccess()
		query.writeTags = [...access.writeTags].join(',')
		query.readOnly = access.readOnly ? 'true' : ''
		const status: any | null = await this.sendMessage('getBranches', [query])
		const onlyAuthData = {
			branches: [], started: false,
			user: {
				userName: this.authData.user,
				displayName: this.authData.displayName,
				privileges: this.authData.tags
			}
		}

		const respond = (data: any) => this.wantsHtml()
			? this.wrapApiHtml(JSON.stringify(data, null, 2), 'Branch Data')
			: data

		if (!status) {
			Sentry.withScope((scope) => {
				setDebugData(scope, status)
				Sentry.captureMessage('getBranches returned a null or undefined result', 'warning')
			})
			return respond(onlyAuthData)
		}
		else if (status.statusCode && status.statusCode === 503) { // Handle 503 as Robomerge is still starting up
			return respond(onlyAuthData)
		}
		else if (status.statusCode && status.statusCode !== 200) {
			// Unknown error case. Log it in Sentry but continue
			Sentry.withScope((scope) => {
				setDebugData(scope, status)
				Sentry.captureMessage('Warning: getBranches returned a status code that was neither 200 nor 503')
			})
			return respond(onlyAuthData)
		}

		const statusFromIPC = Status.fromIPC(status, this.webAppLogger)

		if (!statusFromIPC) {
			// This shouldn't return null since we handled error cases earlier. Log it in Sentry but continue
			Sentry.withScope((scope) => {
				setDebugData(scope, status)
				Sentry.captureMessage('Status.fromIPC() returned a null result') // This shouldn't happen after our error catching.
			})
			return respond(onlyAuthData)
		}

		return respond(statusFromIPC.getForUser(this.authData))
	}

	@SecureHandler('GET', '/api/bot/*/branch/*')
	async getBranch(botname: string, branchname: string) {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		// for the caller's ops.submitShelf
		const query = this.getQueryFromSecure()
		const access = await this.callerAccess()
		query.writeTags = [...access.writeTags].join(',')
		query.readOnly = access.readOnly ? 'true' : ''
		const branchStatus: OperationReturnType | null = await this.sendMessage('getBranch', [botname, branchname, query])

		if (branchStatus && branchStatus.statusCode !== 200) {
			return {statusCode: branchStatus.statusCode, message: branchStatus.message}
		}

		// sendMessage succeeds
		if (branchStatus) {
			const filteredStatus = Status.fromIPC(branchStatus, this.webAppLogger).getForUser(this.authData)
			
			if (filteredStatus.branches.length > 0) {
				return {
					user: {
						userName: this.authData.user,
						displayName: this.authData.displayName,
						privileges: this.authData.tags
					},
					branch: filteredStatus.branches[0]
				}
			}

			// No branches found (or authorized)
			return {
				statusCode: 400,
				message: `No branch found for bot "${botname}" and branch "${branchname}"`
			}
		}
		else {
			// Server error
			return {
				statusCode: 500,
				message: `Robomerge failed to retrieve branch information for ${botname}::${branchname}.`
			}
		}
	}

	@SecureHandler('POST', '/api/op/bot/*/node/*/edge/*/op/*')
	async edgeOp(botname: string, nodeName: string, edgeName: string, edgeOp: string) {
		return await this.sendMessage('doEdgeOp', [botname, nodeName, edgeName, edgeOp, this.getQueryFromSecure()])
	}

	@SecureHandler('POST', '/api/op/bot/*/node/*/op/*')
	async nodeOp(botname: string, nodeName: string, nodeOp: string) {
		return await this.sendMessage('doNodeOp', [botname, nodeName, nodeOp, this.getQueryFromSecure()])
	}

	// Running Perforce commands, masked like the log viewer; see listP4Tasks for who sees which.
	@SecureHandler('GET', '/api/p4tasks', {headers: [['Cache-Control', 'no-store']]})
	async getP4Tasks() {
		const data = RoboWebApp.noStore(await this.sendMessage('getp4tasks', [await this.getLogQuery()]))
		if (!Array.isArray(data) || !this.wantsHtml()) {
			return data
		}
		// The page's own headers replace the route's, so it needs no-store as well.
		const page = this.wrapApiHtml(JSON.stringify(data, null, 2), 'P4 Tasks')
		return { ...page, headers: [...page.headers, ['Cache-Control', 'no-store']] }
	}

	// Admin tweakables panel: live, admin-only, ephemeral overrides. See
	// tweakables.ts. The admin tag is the gate here; the bot side records who.
	@SecureHandler('GET', '/admin', {requiredTags: ['admin'], filetype: 'text/html'})
	adminPage() {
		return readUtf8File('public/admin.html')
	}

	@SecureHandler('GET', '/api/admin/tweakables', {requiredTags: ['admin']})
	async getTweakables() {
		return (await this.sendMessage('getTweakables')).data
	}

	@SecureHandler('POST', '/api/admin/tweakables/*', {requiredTags: ['admin']})
	async setTweakable(key: string) {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const query = this.getQueryFromSecure()
		if (query.value === undefined) {
			return {statusCode: 400, message: 'Missing "value" query parameter'}
		}

		this.webAppLogger.info(`Tweakable '${key}' change requested by ${this.authData.user}`)
		const result = await this.sendMessage('setTweakable', [key, query.value, this.authData.user])
		if (key === 'mcpMode' && result && result.statusCode === 200) {
			lastLoweredMcpMode = retainedMode(query.value, mcpCeiling())
		}
		return result
	}

	@SecureHandler('GET', '/api/admin/backout-restore-log', {requiredTags: ['admin']})
	async getBackoutRestoreLog() {
		return (await this.sendMessage('getBackoutRestoreLog')).data
	}

	@SecureHandler('GET', '/api/admin/integration-collision-log', {requiredTags: ['admin']})
	async getIntegrationCollisionLog() {
		return (await this.sendMessage('getIntegrationCollisionLog')).data
	}

	@SecureHandler('POST', '/api/crashserver', {requiredTags: ['admin']})
	async crashServer() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const msg = `${this.authData.user} requested total Robomerge crash for ${this.externalUrl}.`
		this.webAppLogger.error(msg)
		await postToRobomergeAlerts(msg)
		throw new Error(msg)
	}

	@SecureHandler('POST', '/api/crashapi', {requiredTags: ['admin']})
	async crashAPI() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		this.webAppLogger.error(`API Crash requested by ${this.authData.user}`)
		return this.sendMessage('crashAPI', [this.authData.user])
	}

	@SecureHandler('POST', '/api/bot/*/crashgraphBot', {requiredTags: ['admin']})
	async crashGraphBot(botname: string) {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		this.webAppLogger.error(`GraphBot crash of ${botname} requested by ${this.authData.user}`)
		return await this.sendMessage('crashGraphBot', [botname, this.authData.user])
	}

	// Simple test message which assumes user has an email address taking the form of user@companyname.com
	// Example usage:
	// curl -X POST -k -v --cookie "auth=AUTH_COOKIE_FROM_BROWSER" https://robomerge.companyname.net/api/test/directmessage/user
	@SecureHandler('POST', '/api/test/directmessage/*', {requiredTags: ['admin']})
	sendTestDirectMessage(user : string) {
		this.webAppLogger.verbose('Received request for direct message')
		return this.sendMessage('sendTestDirectMessage', [user])
	}

	@SecureHandler('GET', '/debug/persistence/*', {requiredTags: ['fte']})
	async getPersistence(botname: string) {
		// hack in query here
		if (botname === 'branches-requests') {
			return branchesRequests
		}

		const result = await this.sendMessage('getPersistence', [botname, this.getQueryFromSecure()])
		if (!result.data) {
			return {statusCode: result.statusCode || 400, message: result.message || 'unexpected data format'}
		}
		return result.data
	}

	@SecureHandler('GET', '/api/trace-route')
	async traceRoute() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const query = this.getQueryFromSecure()
		if (!query.cl || !query.from || !query.to) {
			return {statusCode: 400, message: '"cl", "from" and "to" query arguments required'}
		}

		const tagsObj: {[key: string]: boolean} = {}
		for (const tag of this.authData.tags) {
			tagsObj[tag] = true
		}

		const result = await this.sendMessage('traceRoute', [query, tagsObj])
		return result.data ? {...result, success: true, route: result.data} :
			{...result, success: false, code: result.message}
			
	}

	@SecureHandler('GET', '/debug/dump-graph')
	async dumpGraph() {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const tagsObj: {[key: string]: boolean} = {}
		for (const tag of this.authData.tags) {
			tagsObj[tag] = true
		}

		return (await this.sendMessage('dumpGraph', [tagsObj])).data
	}

	// https://localhost:4433/op/acknowledge?bot=TEST&branch=Main&cl=1237983421
	@SecureHandler('GET', '/op/*', {filetype: 'text/html'})
	async nodeOpLanding(operation: string) {
		let query = this.getQueryFromSecure()

		// Require these query variables: bot, branch and CL
		if (!query["bot"]) {
			return {statusCode: 400, message: `ERROR: Must specify bot for node operation.`}
		}
		if (!query["branch"]) {
			return {statusCode: 400, message: `ERROR: Must specify branch for node operation.`}
		}
		if (!query["cl"]) {
			return {statusCode: 400, message: `ERROR: Must specify changelist for node operation.`}
		}

		switch (operation) {
			case "acknowledge":
				return await readUtf8File('public/acknowledge.html')

			case "skip":
				return await readUtf8File('public/skip.html')
			
			case "createshelf":
				return await readUtf8File('public/createshelf.html')

			case "stomp":
				return await readUtf8File('public/stomp.html')

			case "unlock":
				return await readUtf8File('public/unlock.html')

			case "approve":
				return await readUtf8File('public/approve.html')

			default:
				return {statusCode: 404, message: `Unknown node operation requested: "${operation}"`}
		}
	}

	public async redirect(secureServer: boolean, requiredTags?: string[], isWrite = false) {
		if (secureServer) {
			const authResult = await this.resolveCookieOrBearerAuth()
			if (authResult) {
				return authResult
			}
		}
		else if (ENVIRONMENT.devMode) {
			if (ENVIRONMENT.useAuthInDev) {
				// Dev over plain http: same cookie-then-Bearer resolution the secure
				// branch uses, so the API can be exercised with an Okta access token
				// locally (prod still requires TLS to reach the secure branch).
				const authResult = await this.resolveCookieOrBearerAuth()
				if (authResult) {
					return authResult
				}
			}
			else {
				const user = ENVIRONMENT.devModeUser || 'dev'
				const tags = ENVIRONMENT.devModeAdmin ? new Set(['fte', 'admin']) : new Set(['fte'])
				this.authData = {
					user,
					displayName: `${user} (dev mode)`,
					tags
				}
			}
		}
		else {
			return {statusCode: 403 /* Forbidden */, message: 'Sign-in over HTTPS required'}
		}

		if (!this.authData) {
			return this.loginRedirect()
		}

		// A write carries only the tags the caller may write with, here and in what the handler sends on.
		if (isWrite) {
			const access = await this.callerAccess()
			if (access.readOnly) {
				return {statusCode: 403 /* Forbidden */, message: READ_ONLY_CALLER_MESSAGE}
			}
			this.authData = {...this.authData, tags: access.writeTags}
		}

		if (requiredTags) {
			for (const tag of requiredTags) {
				if (!this.authData.tags.has(tag)) {
					return {statusCode: 403 /* Forbidden */, message: `Tag <${tag}> required`}
				}
			}
		}

		// fine, carry on
		return null
	}

	private loginRedirect() {
		let redirectString = this.request.url.pathname
		if (this.request.url.search) {
			redirectString = `${redirectString}${this.request.url.search}`
		}
		return {statusCode: 302, message: 'Must log in', headers: [
			['Location', `/login?redirect=${encodeURIComponent(redirectString)}`],
			['Cache-Control', 'no-store'],
			['Pragma', 'no-cache']
		] as [string, string][]}
	}

	// Resolve auth for a request: prefer the RoboMerge `auth` cookie, then an
	// `Authorization: Bearer` Okta access token for programmatic clients. Returns a
	// result to short-circuit on (a Bearer 401, or the login redirect when neither
	// is present); returns null once this.authData is set. Shared by the secure and
	// dev-http branches of redirect().
	private async resolveCookieOrBearerAuth(): Promise<{statusCode: number, message: string} | null> {
		const authToken = getCookie(this.getCookies(), 'auth')
		if (authToken) {
			this.authData = Session.tokenToAuthData(authToken)
			this.renewedAuthToken = Session.renewToken(authToken)
		}

		// No RoboMerge auth cookie: let a programmatic client authenticate with an
		// Okta access token via `Authorization: Bearer`. tryBearerAuth returns a 401
		// when a token was supplied but failed validation, or null (authData unset)
		// when no Bearer header is present so browsers fall through to login.
		if (!this.authData) {
			const bearerResult = await this.tryBearerAuth()
			if (bearerResult) {
				return bearerResult
			}
		}

		if (!this.authData) {
			return this.loginRedirect()
		}

		return null
	}

	// Resolve a Bearer user's groups from Okta's userinfo endpoint, cached per user
	// with a short TTL so a polling client doesn't hit Okta on every API call. The
	// caller has already verified the token's signature, issuer, expiry, and cid, so
	// `user` is trusted; we additionally require the userinfo response to describe
	// that same subject before trusting its groups. Returns null on any subject mismatch
	// or fetch error: signing in with no groups would drop a readOnly group's restriction.
	private async bearerGroupsForUser(cfg: OktaConfig, token: string, user: string): Promise<string[] | null> {
		const now = Date.now()
		const cached = bearerGroupsByUser.get(user)
		if (cached && cached.expiresAt > now) {
			return cached.groups
		}

		try {
			const info = await fetchUserInfo(cfg, token)
			if (info.user !== user) {
				this.webAppLogger.warn(`Bearer auth: userinfo subject "${info.user}" does not match token subject "${user}"; refusing the token`)
				return null
			}
			bearerGroupsByUser.set(user, { groups: info.groups, expiresAt: now + BEARER_GROUPS_CACHE_TTL_MS })
			return info.groups
		}
		catch (err) {
			this.webAppLogger.warn(`Bearer auth: userinfo fetch failed: ${err}`)
			return null
		}
	}

	// Authenticate an `Authorization: Bearer <token>` Okta access token for
	// programmatic API access. Mirrors the server-side validation the browser
	// sign-in callback does: verify the JWT against Okta's JWKS, then map the
	// token's groups to RoboMerge tags. Returns:
	//   - null and sets this.authData when the token is valid
	//   - null when no Bearer header is present (caller falls through to the
	//     normal cookie / login-redirect behaviour)
	//   - a 401 when a Bearer header was supplied but failed validation
	private async tryBearerAuth(): Promise<{statusCode: number, message: string} | null> {
		if (!ENVIRONMENT.oktaBearerApi) {
			return null
		}

		const header = this.request.headers?.['authorization']
		const headerStr = Array.isArray(header) ? header[0] : header
		const match = headerStr && headerStr.match(/^Bearer\s+(.+)$/i)
		if (!match) {
			return null
		}
		const token = match[1].trim()

		let cfg
		try {
			cfg = await loadOktaConfig(this.webAppLogger)
		}
		catch (err) {
			this.webAppLogger.warn(`Bearer auth: failed to load Okta config: ${err}`)
			return {statusCode: 401, message: 'Bearer authentication unavailable'}
		}

		// No audience arg: an Okta access token's aud is the authorization server,
		// not the client. We bind the token to RoboMerge via the cid claim below.
		const claims = await validateOktaJwt(token, cfg.issuer)
		if (!claims) {
			return {statusCode: 401, message: 'Invalid or expired bearer token'}
		}

		// Bind the token to the RoboMerge Okta app: a token minted for a different
		// client must not authenticate here. Okta stamps the requesting client in cid.
		const cid = (claims as OktaClaims & {cid?: string}).cid
		if (cid !== cfg.clientId) {
			this.webAppLogger.warn(`Bearer auth: token cid "${cid}" does not match RoboMerge client`)
			return {statusCode: 401, message: 'Bearer token was not issued for RoboMerge'}
		}

		const user = claims.preferred_username || claims.sub
		if (!user) {
			return {statusCode: 401, message: 'Bearer token missing subject'}
		}
		const displayName = claims.name || user

		// bot-group -> tag mapping lives in the LDAP config; make sure it's loaded
		await Session.ensureLdapConfig(this.webAppLogger)

		let groups: string[] = Array.isArray(claims.groups) ? claims.groups : []
		if (groups.length === 0) {
			const fetched = await this.bearerGroupsForUser(cfg, token, user)
			if (!fetched) {
				return {statusCode: 503, message: 'Could not look up your RoboMerge groups; try again'}
			}
			groups = fetched
		}
		const tags = Session.groupsToTags(groups)

		this.authData = {user, displayName, tags, p4Groups: Session.p4GroupsOf(groups)}

		lastLoginDiagByUser.set(user, {
			at: new Date().toISOString(),
			method: 'bearer',
			oktaGroups: groups,
			resolvedTags: [...tags]
		})

		this.webAppLogger.info(`Bearer auth successful: ${user} (${groups.length} groups, tags: ${[...tags].join(',') || 'none'})`)
		return null
	}

	private sendMessage(msg: string, args?: any[]): OperationReturnType | Promise<OperationReturnType> {
		// Standard way to capture sendMessage errors
		const captureError = (err: Error) => {
			if (err) {
				Sentry.withScope((scope) => {
					scope.setTag('message', msg)
					scope.setUser(this.getSentryUser())
					if (args) {
						args.forEach((arg, index) => { scope.setExtra(`arg${index}`, arg) })
					}
					Sentry.captureException(err)
				})
			}
		}

		let returnVal
		try {
			returnVal = this.functions.sendMessage(msg, args)
		}
		catch (err) {
			captureError(err as Error)
			returnVal = { statusCode: 500, message: `Error processing request` }
		}

		// Some implementations of sendMessage are Promises. Check for imbedded errors
		if (returnVal instanceof Promise) {
			returnVal.then((result) => {
				if (result && result.data && result.data.error) {
					const err = new Error(result.data.error.message)
					err.stack = result.data.error.stack
					err.name = result.data.error.name
					captureError(err)
				}
			})
		}

		return returnVal
	}

 	private getCookies() {
		return decodeURIComponent(this.request.cookies).split(';')
	}

	// Build the Set-Cookie header value for the auth cookie. HttpOnly keeps
	// document.cookie from seeing the token (DOM XSS can't read it); SameSite=Lax
	// allows the cookie to travel on top-level GET navigations from Slack/email
	// links (the legitimate /op/* entry points) but blocks it on cross-site POST.
	// Secure is conditional on the server actually running TLS so dev-mode
	// HTTP doesn't strip the cookie at the browser.
	private buildAuthCookie(token: string): string {
		const maxAge = Session.cookieMaxAgeSeconds(token)
		return `auth=${token}; Path=/;${maxAge === null ? '' : ` Max-Age=${maxAge};`} HttpOnly; SameSite=Lax${this.secure ? '; Secure' : ''}`
	}

	// no-store keeps a shared cache from handing the renewed cookie to someone else.
	extraResponseHeaders(): [string, string][] {
		return this.renewedAuthToken ? [['Set-Cookie', this.buildAuthCookie(this.renewedAuthToken)], ['Cache-Control', 'no-store']] : []
	}

	private buildClearAuthCookie(): string {
		return `auth=; Path=/; Max-Age=0; HttpOnly; SameSite=Lax${this.secure ? '; Secure' : ''}`
	}

	// Same-origin check for state-changing POST endpoints (/dologin, /dologout).
	// /dologin now sets the auth cookie via Set-Cookie, so without this check an
	// attacker can host a page that auto-POSTs creds and silently plants their
	// own session in the victim's browser (login fixation). /dologout has the
	// same exposure for forced logout. SameSite=Lax doesn't block top-level
	// POSTs in all browser versions, and Set-Cookie is honored regardless of
	// the requesting origin. Origin header is sent by all modern browsers on
	// state-changing requests; absence is treated as untrusted.
	private isSameOrigin(): boolean {
		const originHeader = this.request.headers?.['origin']
		const originStr = Array.isArray(originHeader) ? originHeader[0] : originHeader
		if (!originStr) {
			return false
		}
		try {
			const requestOrigin = new URL(originStr)
			const expectedOrigin = new URL(this.externalUrl)
			return requestOrigin.host === expectedOrigin.host
				&& requestOrigin.protocol === expectedOrigin.protocol
		} catch {
			return false
		}
	}

	private getQueryFromSecure() : {[key: string]: string} {
		if (!this.authData) {
			throw new Error('Secure call but no auth data?')
		}

		const queryObj: {[key: string]: string} = {}
		for (const [key, val] of this.request.url.searchParams) {
			queryObj[key] = val
		}

		// overwrite any incoming 'who' on query string - should not be affected by client
		queryObj.who = this.authData.user
		// The requester's RoboMerge tags, server-derived from the signed session, travel to the
		// bot process (separate process) so tag-based approver filters can authorize the web
		// user. Overwrite after the loop so a client can't inject its own tags.
		queryObj.tags = [...this.authData.tags].join(',')
		// Same for the default Perforce accounts; only the log handlers fill them in (getLogQuery).
		queryObj.p4Users = ''
		// whoEmail is a trusted, server-derived value only (set by the Slack dispatcher to
		// map a Slack user to a P4 identity). A web client must never supply it, or it could
		// approve as another user - strip anything that came in on the query string.
		delete queryObj.whoEmail
		// Server-derived too: only getBranches and getBranch fill them in.
		delete queryObj.writeTags
		delete queryObj.readOnly
		return queryObj
	}

	/*private getQuery() : {[key: string]: string} {
		if (this.authData) {
			throw new Error('do not use getQuery for secure calls')
		}

		const queryObj: {[key: string]: string} = {}
		for (const [key, val] of this.request.url.searchParams) {
			queryObj[key] = val
		}
		return queryObj
	}*/

	getSentryUser() : Sentry.User {
		if (!this.authData) {
			throw new Error('Requesting security information for sentry, but no auth data?')
		}

		return getSentryUser(this.authData)
	}
}

// Raw operation parameters for building Slack interactive button values
export interface BlockageNodeOpParams {
	bot: string
	branch: string
	cl: number
	// The robomerge instance that should handle this action (its externalUrl)
	host: string
	// For acknowledge and skip (the edge/target branch name)
	edge?: string
	// For createShelf, stomp, unlock, approve (the target branch name - same value as edge)
	target?: string
	// For createShelf (the target branch stream, used for workspace lookup)
	targetStream?: string
}

export interface BlockageNodeOpUrls {
	acknowledgeUrl: string
	createShelfUrl?: string
	skipUrl?: string
	stompUrl?: string
	unlockUrl?: string
	approveUrl?: string
	// Raw params for Slack interactive buttons
	params?: BlockageNodeOpParams
}
export class OperationUrlHelper {
	static createAcknowledgeUrl(externalRobomergeUrl: string, botname: string, branchname: string, changelistNum: string, edge?: string) {
		return `${externalRobomergeUrl}/op/acknowledge?` +
			`bot=${encodeURIComponent(botname)}`+ 
			`&branch=${encodeURIComponent(branchname)}` +
			`&cl=${encodeURIComponent(changelistNum)}` +
			(edge ? `&edge=${encodeURIComponent(edge)}` : "")
	}
	
	static createCreateShelfUrl(externalRobomergeUrl: string, botname: string, branchname: string, changelistNum: string, target: string, targetStream?: string) {
		let url = `${externalRobomergeUrl}/op/createshelf?` +
			`bot=${encodeURIComponent(botname)}`+ 
			`&branch=${encodeURIComponent(branchname)}` +
			`&cl=${encodeURIComponent(changelistNum)}` +
			`&target=${encodeURIComponent(target)}` +
			`${targetStream ? `&targetStream=${encodeURIComponent(targetStream)}` : ""}`
	
		return url
	}
	
	static createSkipUrl(externalRobomergeUrl: string, botname: string, branchname: string, changelistNum: string, targetEdge: string, reason?: string) {
		return `${externalRobomergeUrl}/op/skip?` +
			`bot=${encodeURIComponent(botname)}`+ 
			`&branch=${encodeURIComponent(branchname)}` +
			`&cl=${encodeURIComponent(changelistNum)}` +
			`&edge=${encodeURIComponent(targetEdge)}` +
			(reason ? `&reason=${encodeURIComponent(reason)}` : "")
	}

	static createStompUrl(externalRobomergeUrl: string, botname: string, branchname: string, changelistNum: string, target: string) {
		return `${externalRobomergeUrl}/op/stomp?` +
			`bot=${encodeURIComponent(botname)}`+ 
			`&branch=${encodeURIComponent(branchname)}` +
			`&cl=${encodeURIComponent(changelistNum)}` +
			`&target=${encodeURIComponent(target)}`
	}
	
	static createUnlockUrl(externalRobomergeUrl: string, botname: string, branchname: string, changelistNum: string, target: string) {
		return `${externalRobomergeUrl}/op/unlock?` +
			`bot=${encodeURIComponent(botname)}`+
			`&branch=${encodeURIComponent(branchname)}` +
			`&cl=${encodeURIComponent(changelistNum)}` +
			`&target=${encodeURIComponent(target)}`
	}

	static createApproveUrl(externalRobomergeUrl: string, botname: string, branchname: string, changelistNum: string, target: string) {
		return `${externalRobomergeUrl}/op/approve?` +
			`bot=${encodeURIComponent(botname)}`+
			`&branch=${encodeURIComponent(branchname)}` +
			`&cl=${encodeURIComponent(changelistNum)}` +
			`&target=${encodeURIComponent(target)}`
	}

}

// Test hook: the decorated method carries the verb and route the webserver reads
// at registration time, plus the `secure` marker SecureHandler sets. Exported so
// mcp-tests.ts can pin the security contract of POST /mcp without a socket.
// Test hook: a web app whose bot process is a stub, signed in as the given user.
export function __logAppForTest(authData: AuthData, url: string, sendMessage: (msg: string, args?: any[]) => any, headers?: {[name: string]: string}) {
	const app: any = new RoboWebApp({url: new URL(url), cookies: '', headers} as any, true,
		{sendMessage} as any, 'https://robomerge.test', new ContextualLogger('LogAppTest'))
	app.authData = authData
	return {
		getLogs: (): Promise<any> => app.getLogs(),
		getLogSources: (): Promise<any> => app.getLogSources(),
		getP4Tasks: (): Promise<any> => app.getP4Tasks(),
		getQueryFromSecure: (): {[key: string]: string} => app.getQueryFromSecure()
	}
}

// Test hook: resolves a request's auth cookie the way secure handlers do.
export async function __cookieAuthForTest(cookies: string) {
	const app: any = new RoboWebApp({url: new URL('https://robomerge.test/api/test'), cookies} as any, true,
		{} as any, 'https://robomerge.test', new ContextualLogger('CookieAuthTest'))
	const result = await app.resolveCookieOrBearerAuth()
	return {
		extraResponseHeaders: (): [string, string][] => app.extraResponseHeaders(),
		result: result as {statusCode: number} | null,
		authData: app.authData as AuthData | null,
		authCookie: (token: string): string => app.buildAuthCookie(token)
	}
}

// Test hook: secure handlers called through their decorators, signed in by the auth cookie.
export function __secureAppForTest(cookies: string, sendMessage: (msg: string, args?: any[]) => any, url = 'https://robomerge.test/api/test', mcpBody = '') {
	const app: any = new RoboWebApp({url: new URL(url), cookies, headers: {'content-type': 'application/json'}, reqData: mcpBody} as any, true,
		{sendMessage} as any, 'https://robomerge.test', new ContextualLogger('SecureAppTest'))
	return {
		nodeOp: (): Promise<any> => app.nodeOp('bot', 'node', 'pause'),
		restartBot: (): Promise<any> => app.restartBot('bot'),
		getBranches: (): Promise<any> => app.getBranches(),
		whoami: (): Promise<any> => app.whoami(),
		mcp: (): Promise<any> => app.mcp()
	}
}

export const __mcpRouteForTest: {verb: string, route: RegExp, secure: boolean, opts?: SecureRequestOpts} = {
	verb: (RoboWebApp.prototype as any).mcp.verb,
	route: (RoboWebApp.prototype as any).mcp.route,
	secure: (RoboWebApp.prototype as any).mcp.secure === true,
	opts: (RoboWebApp.prototype as any).mcp.opts
}

export const __p4TasksRouteForTest: {secure: boolean, opts?: SecureRequestOpts} = {
	secure: (RoboWebApp.prototype as any).getP4Tasks.secure === true,
	opts: (RoboWebApp.prototype as any).getP4Tasks.opts
}
