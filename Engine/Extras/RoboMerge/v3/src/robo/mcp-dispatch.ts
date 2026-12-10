// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { ContextualLogger } from '../common/logger'
import { OperationReturnType } from './ipc'
import { EDGE_OP_REQUIRES, findTool, MCPTool, NODE_OP_REQUIRES } from './mcp-tools'
import { Status } from './status'

const dispatchLogger = new ContextualLogger('MCPDispatch')

const DEFAULT_MCP_LOG_LINES = 200

export interface MCPContext {
	user: string
	displayName: string
	tags: Set<string>
	// The caller's own access is read-only: they get only the read tools whatever the instance's mode.
	readOnly?: boolean
	// The tags write tools carry, when they differ from tags (see Session.writeTags).
	writeTags?: Set<string>
	p4Users?: string[]
	knownKeys?: string[]
	sendMessage: (msg: string, args?: any[]) => PromiseLike<OperationReturnType | null | undefined> | OperationReturnType | null | undefined
}

type Args = {[key: string]: any}
type Query = {[key: string]: string}

function badRequest(message: string): OperationReturnType {
	return {statusCode: 400, message}
}

// The server-derived half of every query, matching getQueryFromSecure().
function baseQuery(ctx: MCPContext): Query {
	return {
		who: ctx.user,
		tags: [...ctx.tags].join(','),
		p4Users: (ctx.p4Users || []).join(',')
	}
}

function tagsObject(ctx: MCPContext): {[key: string]: boolean} {
	const obj: {[key: string]: boolean} = {}
	for (const tag of ctx.tags) {
		obj[tag] = true
	}
	return obj
}

function has(obj: object, key: string): boolean {
	return Object.prototype.hasOwnProperty.call(obj, key)
}

function validateArgs(tool: MCPTool, args: Args): string | null {
	for (const name of tool.inputSchema.required ?? []) {
		if (args[name] === undefined || args[name] === null || args[name] === '') {
			return `Missing required argument "${name}"`
		}
	}
	for (const [name, value] of Object.entries(args)) {
		if (!has(tool.inputSchema.properties, name)) {
			return `Unknown argument "${name}"`
		}
		const prop = tool.inputSchema.properties[name]
		if (prop.type === 'integer') {
			if (!Number.isSafeInteger(value)) {
				return `Argument "${name}" must be an integer`
			}
			if (prop.minimum !== undefined && value < prop.minimum) {
				return `Argument "${name}" must be at least ${prop.minimum}`
			}
			if (prop.maximum !== undefined && value > prop.maximum) {
				return `Argument "${name}" must be at most ${prop.maximum}`
			}
		}
		if (prop.type === 'boolean' && typeof value !== 'boolean') {
			return `Argument "${name}" must be true or false`
		}
		if (prop.type === 'string') {
			if (typeof value !== 'string') {
				return `Argument "${name}" must be a string`
			}
			if (prop.maxLength !== undefined && value.length > prop.maxLength) {
				return `Argument "${name}" must be at most ${prop.maxLength} characters`
			}
		}
		if (prop.enum && !prop.enum.includes(value)) {
			return `Argument "${name}" must be one of: ${prop.enum.join(', ')}`
		}
	}
	return null
}

function filterStatusForUser(
	result: OperationReturnType | null | undefined, ctx: MCPContext): OperationReturnType | null {
	if (!result || result.statusCode !== 200 || !result.data) {
		return null
	}
	try {
		return {
			statusCode: 200,
			message: result.message,
			data: Status.fromIPC(result, dispatchLogger).getForUser(ctx)
		}
	}
	catch (err) {
		dispatchLogger.warn(`MCP: could not filter branch status for ${ctx.user}: ${err}`)
		return null
	}
}

function checkOperationArgs(table: {[op: string]: string[]}, operation: string, args: Args): string | null {
	if (!has(table, operation)) {
		return `Unknown operation "${operation}"`
	}
	const needed = table[operation]
	for (const name of needed) {
		if (args[name] === undefined || args[name] === null || args[name] === '') {
			return `Operation "${operation}" requires "${name}"`
		}
	}
	return null
}

function withArgs(query: Query, args: Args, names: string[]): Query {
	for (const name of names) {
		if (args[name] !== undefined && args[name] !== null) {
			query[name] = String(args[name])
		}
	}
	return query
}

// Conflict-resolution tools are their own tool rather than a node_op operation, so
// that the read half can stay readOnlyHint and stay available in readOnly mode while
// the write half carries destructiveHint. They reach the same doNodeOp either way.
async function nodeOperation(operation: string, args: Args, ctx: MCPContext, forward: string[]) {
	const query = withArgs(baseQuery(ctx), args, forward)
	return await ctx.sendMessage('doNodeOp', [args.bot, args.node, operation, query])
}

export async function dispatchTool(
	name: string, args: Args, ctx: MCPContext): Promise<OperationReturnType | null | undefined> {
	const tool = findTool(name)
	if (!tool) {
		return badRequest(`Unknown tool "${name}"`)
	}

	const argError = validateArgs(tool, args)
	if (argError) {
		return badRequest(argError)
	}

	switch (name) {
		case 'get_branches': {
			// The bot process caches the write tags for Slack actions, as for the web's getBranches.
			const query = {...baseQuery(ctx), writeTags: [...(ctx.writeTags || ctx.tags)].join(','), readOnly: ctx.readOnly ? 'true' : ''}
			const raw = await ctx.sendMessage('getBranches', [query])
			const filtered = filterStatusForUser(raw, ctx)
			if (!filtered) {
				return raw && raw.statusCode !== 200
					? raw
					: badRequest('RoboMerge could not return branch status for this user')
			}
			if (filtered.data && filtered.data.insufficientPrivelege) {
				return badRequest('RoboMerge has branches, but none this user is permitted to see')
			}
			return filtered
		}

		case 'get_branch': {
			// write tags for the caller's ops.submitShelf
			const query = {...baseQuery(ctx), writeTags: [...(ctx.writeTags || ctx.tags)].join(','), readOnly: ctx.readOnly ? 'true' : ''}
			const raw = await ctx.sendMessage('getBranch', [args.bot, args.branch, query])
			if (raw && raw.statusCode !== 200) {
				return raw
			}
			const filtered = filterStatusForUser(raw, ctx)
			if (!filtered || !filtered.data || filtered.data.branches.length === 0) {
				return badRequest(`No branch found for bot "${args.bot}" and branch "${args.branch}"`)
			}
			let branch = filtered.data.branches[0]
			if (args.edge) {
				// Edges and conflict targets are keyed by upper-cased target name.
				const key = String(args.edge).toUpperCase()
				if (!branch.edges || !branch.edges[key]) {
					return badRequest(`No edge "${args.edge}" from branch "${args.branch}" of bot "${args.bot}"`)
				}
				branch = {...branch, edges: {[key]: branch.edges[key]}, conflicts: (branch.conflicts || []).filter((c: any) => c.target === key)}
				delete branch.def
			}
			return {
				statusCode: 200,
				message: 'OK',
				data: {
					user: filtered.data.user,
					branch
				}
			}
		}

		case 'trace_route':
			return await ctx.sendMessage('traceRoute',
				[withArgs(baseQuery(ctx), args, ['cl', 'from', 'to']), tagsObject(ctx)])

		case 'track_change':
			return await ctx.sendMessage('trackChange',
				[withArgs(baseQuery(ctx), args, ['cl']), tagsObject(ctx)])

		case 'preview':
			return await ctx.sendMessage('preview', [String(args.cl), args.bot ?? ''])

		case 'is_running':
			return await ctx.sendMessage('getIsRunning', [args.bot, baseQuery(ctx)])

		case 'whoami':
			return {
				statusCode: 200,
				message: 'OK',
				data: {
					user: ctx.user,
					displayName: ctx.displayName,
					tags: [...ctx.tags],
					readOnly: ctx.readOnly === true,
					knownKeys: ctx.knownKeys
				}
			}

		case 'list_log_sources':
			return await ctx.sendMessage('getLogSources', [baseQuery(ctx)])

		case 'get_logs': {
			const query = withArgs(baseQuery(ctx), args, ['bot', 'server', 'node', 'edge', 'minLevel', 'since', 'epoch', 'limit'])
			if (query.limit === undefined) {
				query.limit = String(DEFAULT_MCP_LOG_LINES)
			}
			return await ctx.sendMessage('getLogs', [query])
		}

		case 'get_workspaces':
			return await ctx.sendMessage('getWorkspaces', [ctx.user, args.serverId])

		case 'verify_backout':
			return await ctx.sendMessage('verifyBackout',
				[withArgs(baseQuery(ctx), args, ['cl', 'serverId'])])

		case 'execute_backout':
			return await ctx.sendMessage('executeBackout',
				[withArgs(baseQuery(ctx), args, ['cl', 'serverId', 'acknowledge'])])

		case 'verify_stomp':
			return await nodeOperation('verifystomp', args, ctx, ['cl', 'target'])

		case 'verify_unlock':
			return await nodeOperation('verifyunlock', args, ctx, ['cl', 'target'])

		case 'execute_stomp':
			return await nodeOperation('stompchanges', args, ctx, ['cl', 'target'])

		case 'execute_unlock':
			return await nodeOperation('unlockchanges', args, ctx, ['cl', 'target'])

		case 'create_shelf':
			return await nodeOperation('create_shelf', args, ctx,
				['cl', 'target', 'workspace', 'skipAfterShelf'])

		case 'submit_shelf': {
			const query = withArgs(baseQuery(ctx), args, ['cl', 'shelfCl', 'resolvedBy'])
			query.target = args.edge
			return await ctx.sendMessage('doNodeOp', [args.bot, args.node, 'submit_shelf', query])
		}

		case 'submit_shelf_as':
			return await ctx.sendMessage('submitShelfAs', [withArgs(baseQuery(ctx), args, ['shelfCl', 'user', 'serverId'])])

		case 'node_op': {
			const opError = checkOperationArgs(NODE_OP_REQUIRES, args.operation, args)
			if (opError) {
				return badRequest(opError)
			}
			const query = withArgs(baseQuery(ctx), args, ['cl', 'msg'])
			return await ctx.sendMessage('doNodeOp', [args.bot, args.node, args.operation, query])
		}

		case 'edge_op': {
			const opError = checkOperationArgs(EDGE_OP_REQUIRES, args.operation, args)
			if (opError) {
				return badRequest(opError)
			}
			// a reason code marks a skipped conflict for Jira, so only a skip may carry one
			if (args.skipReasonCode !== undefined && args.operation !== 'skip') {
				return badRequest('skipReasonCode is only valid for skip')
			}
			const query = withArgs(baseQuery(ctx), args, ['cl', 'msg', 'reason', 'skipReasonCode'])
			return await ctx.sendMessage('doEdgeOp', [args.bot, args.node, args.edge, args.operation, query])
		}

		default:
			return badRequest(`Tool "${name}" is declared but not dispatched`)
	}
}
