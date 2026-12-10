// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { dispatchTool, MCPContext } from './mcp-dispatch'
import { clampMode, MCPMode, READ_ONLY_CALLER_MESSAGE, writesAllowed } from './mcp-mode'
import { findTool, MCP_TOOLS, MCPTool } from './mcp-tools'

export const MCP_PROTOCOL_VERSION = '2025-11-25'

const PARSE_ERROR = -32700
const INVALID_REQUEST = -32600
const METHOD_NOT_FOUND = -32601
const INVALID_PARAMS = -32602

export interface JsonRpcResponse {
	statusCode: number
	body: string
}

const NO_CONTENT: JsonRpcResponse = {statusCode: 204, body: ''}

export interface MCPRouteResult {
	statusCode: number
	message?: string
	headers?: string[][]
}

export const MCP_OFF_MESSAGE = 'This RoboMerge instance does not serve MCP.'

export function mcpOffResult(): MCPRouteResult {
	return {statusCode: 404, message: MCP_OFF_MESSAGE}
}

export function mcpJsonResult(response: JsonRpcResponse): MCPRouteResult {
	if (response.statusCode === 204) {
		return {statusCode: 204}
	}
	return {
		statusCode: response.statusCode,
		message: response.body,
		headers: [['Content-Type', 'application/json']]
	}
}

function result(id: any, value: any): JsonRpcResponse {
	return {statusCode: 200, body: JSON.stringify({jsonrpc: '2.0', id, result: value})}
}

function error(id: any, code: number, message: string): JsonRpcResponse {
	return {statusCode: 200, body: JSON.stringify({jsonrpc: '2.0', id: id ?? null, error: {code, message}})}
}

function toolResult(payload: any, isError: boolean): any {
	const text = typeof payload === 'string' ? payload : JSON.stringify(payload, null, 2)
	return isError ? {content: [{type: 'text', text}], isError: true} : {content: [{type: 'text', text}]}
}

function toolsForMode(mode: MCPMode): MCPTool[] {
	if (mode === 'off') {
		return []
	}
	return MCP_TOOLS.filter(t => t.annotations.readOnlyHint || writesAllowed(mode))
}

export async function serveMcpRequest(
	mode: MCPMode, contentType: string, body: string, ctx: MCPContext): Promise<MCPRouteResult> {
	if (mode === 'off') {
		return mcpOffResult()
	}
	if (!contentType.toLowerCase().startsWith('application/json')) {
		return {statusCode: 415, message: 'POST /mcp requires Content-Type: application/json'}
	}
	return mcpJsonResult(await handleJsonRpc(body, ctx, mode))
}

export async function handleJsonRpc(body: string, ctx: MCPContext, mode: MCPMode): Promise<JsonRpcResponse> {
	let request: any
	try {
		request = JSON.parse(body)
	}
	catch {
		return error(null, PARSE_ERROR, 'Parse error')
	}

	if (!request || typeof request !== 'object' || Array.isArray(request) || typeof request.method !== 'string') {
		return error(request && request.id, INVALID_REQUEST, 'Invalid request')
	}

	const isNotification = request.method.startsWith('notifications/')
	if (isNotification) {
		return NO_CONTENT
	}
	if (request.id === undefined || request.id === null) {
		return error(null, INVALID_REQUEST, `Method "${request.method}" requires an id`)
	}

	// A read-only caller is served as if the instance were readOnly.
	const callerMode = ctx.readOnly ? clampMode(mode, 'readOnly') : mode
	switch (request.method) {
		case 'initialize':
			return result(request.id, {
				protocolVersion: MCP_PROTOCOL_VERSION,
				capabilities: {tools: {}},
				serverInfo: {name: 'robomerge', version: '1.0.0'}
			})

		case 'tools/list':
			return result(request.id, {
				tools: toolsForMode(callerMode).map(t => ({
					name: t.name,
					description: t.description,
					inputSchema: t.inputSchema,
					annotations: t.annotations
				}))
			})

		case 'tools/call': {
			const params = request.params
			if (!params || typeof params.name !== 'string') {
				return error(request.id, INVALID_PARAMS, 'tools/call requires params.name')
			}

			if (mode === 'off') {
				return result(request.id, toolResult('This RoboMerge instance does not serve MCP.', true))
			}
			const requested = findTool(params.name)
			if (requested && !requested.annotations.readOnlyHint && !writesAllowed(callerMode)) {
				const reason = writesAllowed(mode)
					? READ_ONLY_CALLER_MESSAGE
					: `MCP write operations are disabled on this RoboMerge instance (mode: ${mode})`
				return result(request.id, toolResult(
					`${reason}. "${params.name}" is a write. Read tools remain available.`,
					true))
			}

			const args = params.arguments && typeof params.arguments === 'object' ? params.arguments : {}
			const isWrite = requested && !requested.annotations.readOnlyHint
			const op = await dispatchTool(params.name, args, isWrite && ctx.writeTags ? {...ctx, tags: ctx.writeTags} : ctx)
			if (!op || op.statusCode !== 200) {
				return result(request.id, toolResult(op ? op.message : 'RoboMerge returned no result', true))
			}
			return result(request.id, toolResult(op.data !== undefined ? op.data : op.message, false))
		}

		default:
			return error(request.id, METHOD_NOT_FOUND, `Method "${request.method}" not found`)
	}
}
