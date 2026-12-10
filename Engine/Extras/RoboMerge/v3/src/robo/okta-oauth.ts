// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Server-side OAuth 2.0 Authorization Code + PKCE helpers for the Okta sign-in
// flow. Companion to okta-jwt.ts (which verifies id_tokens received from Okta).
//
// Why this module exists: the original Okta sign-in let the browser run the
// entire OAuth flow and then POST plaintext user/group strings to the server,
// which signed them into an auth cookie without any verification (H1 #3660363,
// Critical). The fix moves the handshake server-side — the browser only ever
// triggers the redirect; tokens are exchanged and verified by the server.

import * as crypto from 'crypto'
import { get, post } from '../common/request'
import { ContextualLogger } from '../common/logger'
import { configFilePath, loadConfigFile } from './config-loader'

const logger = new ContextualLogger('OktaOAuth')

const OAUTH_SCOPES = ['openid', 'profile', 'email', 'groups']

export interface OktaConfig {
	clientId: string
	issuer: string
}

export interface OktaUserInfo {
	user: string
	displayName: string
	groups: string[]
}

let cachedConfig: OktaConfig | null = null

export async function loadOktaConfig(callerLogger?: ContextualLogger): Promise<OktaConfig> {
	if (cachedConfig) {
		return cachedConfig
	}
	const raw = JSON.parse(await loadConfigFile('okta.cfg.json', callerLogger || logger))
	if (!raw.clientId || !raw.issuer) {
		throw new Error(`${configFilePath('okta.cfg.json')} missing clientId or issuer`)
	}
	cachedConfig = { clientId: raw.clientId, issuer: raw.issuer }
	return cachedConfig
}

function base64url(buf: Buffer): string {
	return buf.toString('base64').replace(/=+$/, '').replace(/\+/g, '-').replace(/\//g, '_')
}

export interface PkcePair {
	verifier: string
	challenge: string
}

export function generatePkce(): PkcePair {
	const verifier = base64url(crypto.randomBytes(32))
	const challenge = base64url(crypto.createHash('sha256').update(verifier).digest())
	return { verifier, challenge }
}

export function generateStateAndNonce(): { state: string; nonce: string } {
	return {
		state: crypto.randomBytes(16).toString('hex'),
		nonce: crypto.randomBytes(16).toString('hex')
	}
}

export interface AuthorizeUrlParams {
	state: string
	nonce: string
	challenge: string
	redirectUri: string
}

export function buildAuthorizeUrl(cfg: OktaConfig, params: AuthorizeUrlParams): string {
	const url = new URL(`${cfg.issuer}/v1/authorize`)
	url.searchParams.set('response_type', 'code')
	url.searchParams.set('client_id', cfg.clientId)
	url.searchParams.set('redirect_uri', params.redirectUri)
	url.searchParams.set('scope', OAUTH_SCOPES.join(' '))
	url.searchParams.set('state', params.state)
	url.searchParams.set('nonce', params.nonce)
	url.searchParams.set('code_challenge', params.challenge)
	url.searchParams.set('code_challenge_method', 'S256')
	return url.toString()
}

export interface TokenExchangeParams {
	code: string
	codeVerifier: string
	redirectUri: string
}

export interface TokenExchangeResult {
	idToken: string
}

export async function exchangeCodeForTokens(cfg: OktaConfig, params: TokenExchangeParams): Promise<TokenExchangeResult> {
	const body = new URLSearchParams({
		grant_type: 'authorization_code',
		code: params.code,
		redirect_uri: params.redirectUri,
		client_id: cfg.clientId,
		code_verifier: params.codeVerifier
	}).toString()

	const response = await post({
		url: `${cfg.issuer}/v1/token`,
		body,
		contentType: 'application/x-www-form-urlencoded',
		headers: { 'Accept': 'application/json' }
	})

	const parsed = JSON.parse(response) as { id_token?: string; access_token?: string; error?: string; error_description?: string }
	if (parsed.error) {
		throw new Error(`Okta token exchange failed: ${parsed.error} - ${parsed.error_description ?? ''}`)
	}
	if (!parsed.id_token) {
		throw new Error('Okta token exchange response missing id_token')
	}
	return { idToken: parsed.id_token }
}

export async function fetchUserInfo(cfg: OktaConfig, accessToken: string): Promise<OktaUserInfo> {
	const raw = await get({
		url: `${cfg.issuer}/v1/userinfo`,
		headers: { 'Authorization': `Bearer ${accessToken}`, 'Accept': 'application/json' }
	})
	const parsed = JSON.parse(raw) as { preferred_username?: string; sub?: string; name?: string; groups?: string[] }

	const user = parsed.preferred_username || parsed.sub
	if (!user) {
		throw new Error('Okta userinfo missing preferred_username and sub')
	}
	return {
		user,
		displayName: parsed.name || user,
		groups: Array.isArray(parsed.groups) ? parsed.groups : []
	}
}

// Block obvious open-redirect attempts in the post-login `?redirect=` param.
// We only accept absolute server-relative paths starting with a single slash.
export function sanitizeRedirect(value: string | null | undefined): string {
	if (!value || typeof value !== 'string') {
		return '/'
	}
	if (!value.startsWith('/')) {
		return '/'
	}
	if (value.startsWith('//') || value.startsWith('/\\')) {
		return '/'
	}
	if (/[\x00-\x1f]/.test(value)) {
		return '/'
	}
	return value
}

export function buildCallbackUrl(externalUrl: string): string {
	const trimmed = externalUrl.replace(/\/+$/, '')
	return `${trimmed}/login`
}

// Re-exported only so callers don't have to import the logger separately.
export const oktaOAuthLogger = logger
