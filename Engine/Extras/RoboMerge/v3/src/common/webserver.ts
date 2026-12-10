// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Don't import from '../robo/roboserver' because it requires methods from this class, and the cyclical requirements causes issues
import * as Sentry from '@sentry/node';
import * as fs from 'fs';
import * as http from 'http';
import * as https from 'https';
import * as Path from 'path';
import { URL } from 'url';
import { getSentryUser, Session } from '../robo/session';
import { ContextualLogger } from './logger';

const MIME_TYPES = new Map([
	['js', 'application/javascript'],
	['ts', 'application/javascript'],
	['json', 'application/json'],
	['css', 'text/css'],
	['text', 'text/plain'],
	['txt', 'text/plain'],
	['html', 'text/html'],
	['png', 'image/png'],
	['jpg', 'image/jpeg'],
	['gif', 'image/gif'],
	['wasm', 'application/wasm'],
])

export function ensureRegExp(route: RegExp | string) {
	if (route instanceof RegExp) {
		return route
	}

	// allow any character it wildcards at the moment
	// should maybe require ** to match /
	route = route
			.replace(/([().+?])/g, '\\$1')
			.replace(/\*/g, '([^/]*)')

	return new RegExp(`^${route}$`)
}

const COOKIE_REGEX = /\s*(.*?)=(.*)/
export function getCookie(cookies: string[], name: string) {
	// Skip empty values: browsers can carry multiple cookies of the same name
	// at different paths 
	for (const cookieKV of cookies) {
		const match = cookieKV.match(COOKIE_REGEX)
		if (match && match[1].toLowerCase() === name.toLowerCase() && match[2] !== '') {
			return match[2]
		}
	}
	return null
}

export interface RequestOpts {
	filetype?: string
	headers?: [string, string][]
	secureOnly?: boolean
}

export interface ResponseObj {
	statusCode: number
	message: string
}

export interface AppInterface {

}

export interface WebRequest {
	url: URL,
	cookies: string
	reqData?: string
	headers?: Record<string, string | string[] | undefined>
}

interface AppConstructor {
	new(req: WebRequest, ...extraArgs: any[]): AppInterface
}

type MakeApp = (req: WebRequest) => AppInterface

export type Response = ResponseObj | string;

// Take the verb, route and content type arguments from the decorator and add
// them to the class methods
// (calling HTTP methods 'verb's and class methods 'func's to distinguish)
export function Handler(verb: string, route: RegExp | string, opts?: RequestOpts) {
	return (_target: AppInterface, _funcName: string, desc: PropertyDescriptor) => {
		desc.value.verb = verb
		desc.value.route = ensureRegExp(route)
		if (opts) {
			desc.value.opts = opts
		}
		return desc
	}
}

type HandlerFunc = (res: http.ServerResponse, req: WebRequest, match: string[]) => any

interface HandlerInternal
{
	route: RegExp
	verb: string
	handler: HandlerFunc
	secureOnly: boolean
}

export interface CertFiles {
	key: string
	cert: string
}

export class WebServer {
	protected server: http.Server | https.Server | null = null

	protected serverLogger: ContextualLogger

	public secure = false
	protected behindLoadBalancer = false

	constructor(parentLogger: ContextualLogger, behindLoadBalancer?: boolean) {
		this.serverLogger = parentLogger.createChild('WebServer')
		this.behindLoadBalancer = behindLoadBalancer || false
	}

	addApp(appType: AppConstructor, inMakeApp?: MakeApp) {
		const makeApp = inMakeApp || ((request: WebRequest) => new appType(request))

		// add handlers registered by decorator
		// (for now priority is based on order)

		const proto = appType.prototype;
		for (const propName of Object.getOwnPropertyNames(proto)) {
			const prop = (<any>proto)[propName]
			if (prop.route && prop.verb) {
				// @todo more logging of incorrect stuff

				this.handlers.push({
					route: prop.route,
					verb: prop.verb,
					handler: (response: http.ServerResponse, req: WebRequest, match: string[]) => 
						this.handleCustomRequest(makeApp(req), response, req, prop, match),
					secureOnly: prop.opts && prop.opts.secureOnly
				})
			}
		}
	}

	open(optPort?: number, protocol?: string, certFiles?: CertFiles) {
		if (this.server) {
			throw new Error('already open')
		}

		protocol = protocol || 'https'
		const isSelfSecure = protocol.toLowerCase() !== 'http'
		this.secure = this.behindLoadBalancer || isSelfSecure
		const port = optPort || (this.secure ? 443 : 80)


		if (this.secure && isSelfSecure) {
			// cast because @types/node doesn't seem to know about this constructor
			this.server = new (https.Server as any)(certFiles!)
		}
		else {
			this.server = new http.Server
		}

		this.server!.on('request', (request, response) => this.onRequest(request, response))

		this.serverLogger.info(`Web server listening on port ${port} over ${protocol}`)

		if (this.behindLoadBalancer) {
			this.serverLogger.info(`Web server secure behind loadbalancer, running as http but presuming secure.`)
		} else if (isSelfSecure) {
			this.serverLogger.info(`Web server using local installed certs for https.`)
		} else {
			this.serverLogger.warn(`Web server may be unsecure`)
		}

		return new Promise<void>((done, _fail) => this.server!.listen(port, done))
	}

	async close() {
		if (this.server) {
			// close the server to new connections
			await new Promise<void>((done: () => void, _fail) => this.server!.close(done))
			this.server = null
		}
	}

	addFileMapping(route: string | RegExp, filePattern: string, opts?: RequestOpts) {
		let filetype = opts && opts.filetype;
		if (!filetype) {
			if (!(route instanceof RegExp)) {
				const lastDotIndex = route.lastIndexOf('.')
				if (lastDotIndex !== -1) {
					filetype = route.substring(lastDotIndex + 1)
				}
			}
		}

		if (!filetype) {
			const lastDotIndex = filePattern.lastIndexOf('.')
			if (lastDotIndex === -1) {
				throw new Error('File type or file extension required')
			}
			filetype = filePattern.substring(lastDotIndex + 1)
		}
		if (!MIME_TYPES.has(filetype) && filetype.split('/').length !== 2) {
			throw new Error(`Unknown file type '${filetype}'`)
		}

		let encoding: BufferEncoding | null = null
		let mimeType = MIME_TYPES.get(filetype)
		if (mimeType) {
			// assuming known file types other than images are text
			// HACK HACK HACK - any headers currently turn off utf8 decoding
			if (!mimeType.startsWith('image/') && !(opts && 'headers' in opts)) {
				encoding = 'utf8'
			}
		}
		else {
			mimeType = filetype
		}

		const routeRegExp = ensureRegExp(route)
		this.handlers.push({
			route: routeRegExp,
			verb: 'GET',

// handler: (response: http.ServerResponse, req: WebRequest, match: string[]) => 
// 	this.handleCustomRequest(makeApp(req.path, req.cookies), response, req, prop, match),

			handler: (response: http.ServerResponse, req: WebRequest, _match: string[]) =>
				this.handleFileRequest(response, filePattern, encoding, mimeType!, routeRegExp, req.url.pathname!, opts && opts.headers),
			secureOnly: !!(opts && opts.secureOnly)
		})
	}

	public addHandler(route: RegExp | string, verb: string, handler: HandlerFunc, opts?: RequestOpts) {
		this.handlers.push({route: ensureRegExp(route), verb: verb, handler: handler, secureOnly: !!(opts && opts.secureOnly)})
	}

	public static writeJSONOrText(response: http.ServerResponse, result: any) {
		if (typeof(result) === 'object') {
			response.writeHead(200, {'Content-Type': 'application/json'})
			response.end(JSON.stringify(result, null, '  '))
		}
		else {
			response.writeHead(200, {'Content-Type': 'text/plain'})
			response.end(result.toString())
		}
	}

	private static makeHeadersObject(kvs: [string, string][]) {
		const headers: any = {};
		for (const [k, v] of kvs) {
			headers[k] = v;
		}
		return headers;
	}

	// Defense-in-depth headers added to every response, including error paths.
	// CSP is deliberately not set here — meaningful CSP requires moving every
	// inline event handler out of HTML templates and dynamic JS first, which
	// is a separate audit.
	// TODO: add CSP once inline handlers are migrated to bound listeners.
	private addSecurityHeaders(headers: any) {
		if (!headers['X-Content-Type-Options']) {
			headers['X-Content-Type-Options'] = 'nosniff'
		}
		if (!headers['X-Frame-Options']) {
			headers['X-Frame-Options'] = 'DENY'
		}
		if (!headers['Referrer-Policy']) {
			headers['Referrer-Policy'] = 'same-origin'
		}
		if (this.secure && !headers['Strict-Transport-Security']) {
			headers['Strict-Transport-Security'] = 'max-age=31536000; includeSubDomains'
		}
	}

	// Same defaults applied directly to a ServerResponse before writeHead is
	// called — used on error paths (404/500) that call writeHead(code) without
	// a headers dict.
	private setSecurityHeadersOnResponse(response: http.ServerResponse) {
		if (!response.hasHeader('X-Content-Type-Options')) {
			response.setHeader('X-Content-Type-Options', 'nosniff')
		}
		if (!response.hasHeader('X-Frame-Options')) {
			response.setHeader('X-Frame-Options', 'DENY')
		}
		if (!response.hasHeader('Referrer-Policy')) {
			response.setHeader('Referrer-Policy', 'same-origin')
		}
		if (this.secure && !response.hasHeader('Strict-Transport-Security')) {
			response.setHeader('Strict-Transport-Security', 'max-age=31536000; includeSubDomains')
		}
	}

	private handleFileRequest(response: http.ServerResponse, filePattern: string, encoding: BufferEncoding | null,
								mimeType: string, route: RegExp, path: string, inHeaders?: [string, string][]) {
		const filePath = path.replace(route, filePattern)
		if (filePath.search(/\.\./) !== -1) {
			throw new Error('relative paths not allowed!')
		}

		// serve the file
		fs.readFile(filePath[0] === '/' ? filePath : Path.join('./public/', filePath), encoding, (err, data) => {
			if (err) {
				this.setSecurityHeadersOnResponse(response)
				response.writeHead(404)
				response.end(`File not found: ${filePath}`)
			}
			else {
				const headers = inHeaders ? WebServer.makeHeadersObject(inHeaders) : {};
				headers['Content-Type'] = mimeType;
				this.addSecurityHeaders(headers)
				response.writeHead(200, headers)
				response.end(data)
			}
		})
	}

	private async handleCustomRequest(app: AppInterface, response: http.ServerResponse, _req: WebRequest, prop: Function, match: string[]) {
		let result;
		try {
			result = await prop.call(app, ...match.slice(1))
		}
		catch (err) {
			// Capture error in sentry
			Sentry.withScope((scope) => {
				scope.setTag('host', _req.url.host)
				scope.setExtra('url', _req.url.toString())

				// Capture user information, if able
				if (_req.cookies) {
					const auth = getCookie(_req.cookies.split(';'), 'auth')
					if (auth) {
						const authData = Session.tokenToAuthData(auth)
						if (authData) {
							scope.setUser(getSentryUser(authData))
						}
					}
				}
				
				Sentry.captureException(err)
			})

			this.setSecurityHeadersOnResponse(response)
			response.writeHead(500)
			response.end(`Error handling not implemented yet: ${String(err)}\n${(err as Error).stack}`)
			return
		}

		const opts = (prop as any).opts
		const headersArray = result.headers || (opts && opts.headers)
		const headers: any = headersArray ? WebServer.makeHeadersObject(headersArray) : {};
		// Headers the handler set itself (sign-in and sign-out cookies) win.
		const extraResponseHeaders: (() => [string, string][]) | undefined = (app as any).extraResponseHeaders
		for (const [key, value] of extraResponseHeaders ? extraResponseHeaders.call(app) : []) {
			if (!Object.keys(headers).some(existing => existing.toLowerCase() === key.toLowerCase())) {
				headers[key] = value
			}
		}
		this.addSecurityHeaders(headers)

		const code = result.statusCode || 200;
		// If we have data along with the result, be sure not to lose it -- the end user will need it
		const content = result.data || !result.message ? result : result.message

		if (code === 200) {
			if (opts && opts.filetype) {
				const encoding = opts.filetype.startsWith('text') ? 'utf8' : 'binary'
				headers['Content-Type'] = opts.filetype
				response.writeHead(code, headers)
				response.write(content, encoding)
				response.end(null, encoding)
				return
			}
			if (typeof(content) === 'object') {
				headers['Content-Type'] = 'application/json'
				response.writeHead(code, headers)
				response.end(JSON.stringify(content, null, '  '))
				return
			}
		}

		// Only fall back to text/plain when the handler didn't supply its own
		// Content-Type. Some handlers (e.g. the HTML-wrapped API pages, slack
		// forward) return `{ statusCode, message, headers: [...]}` and rely on
		// that header surviving the response build.
		if (!headers['Content-Type']) {
			headers['Content-Type'] = 'text/plain'
		}
		response.writeHead(code, headers)
		response.end(content.toString())
	}

	private readRequestData(req: http.IncomingMessage) {
		return new Promise<string>((done, _fail) => {
			// assuming text or base64 post data
			let reqData = ''
			req.on('data', (chunk: Buffer) => {
				reqData += chunk.toString('utf8')
			})

			req.on('end', () => done(reqData))
		});
	}

	private async onRequest(req: http.IncomingMessage, response: http.ServerResponse) {
		let url = null
		try {
			url = new URL(`http${this.secure ? 's' : ''}://${req.headers.host}${req.url!}`)
		}
		catch (err) {
			this.serverLogger.printException(err, 'Request error')
		}

		if (!url || !url.pathname) {
			this.setSecurityHeadersOnResponse(response)
			response.writeHead(500)
			response.end('URL parse failure')
			return
		}

		let reqData = ''
		if (req.method === 'POST' || req.method === 'PUT') {
			reqData = await this.readRequestData(req)
		}

		for (const handler of this.handlers) {
			if (req.method !== handler.verb || (handler.secureOnly && !this.secure)) {
				continue
			}

			const match = url.pathname.match(handler.route)
			if (match) {
				try {
					await handler.handler(response, {url: url, cookies: req.headers.cookie as string, reqData, headers: req.headers as Record<string, string | string[] | undefined>}, match)
				}
				catch (err) {
					if (match[0] === '/api/crashme') {
						throw err
					}

					this.setSecurityHeadersOnResponse(response)
					response.writeHead(500)
					response.end(`Internal server error: ${String(err)}`)
				}
				return
			}
		}

		this.setSecurityHeadersOnResponse(response)
		response.writeHead(404)
		response.end('Resource not found: ' + url.toString() + ' ' + this.handlers.length)
	}

	private handlers: HandlerInternal[] = []
}
