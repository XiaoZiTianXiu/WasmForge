// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Okta JWT validation for Bearer token authentication.
// Fetches and caches JWKS from the Okta authorization server,
// verifies RS256 signatures, and validates standard claims.

import * as crypto from 'crypto'
import { get } from '../common/request'
import { ContextualLogger } from '../common/logger'

const logger = new ContextualLogger('OktaJWT')

// ---------------------------------------------------------------------------
// Types
// ---------------------------------------------------------------------------

interface JWK {
	kty: string
	kid: string
	use: string
	n: string   // RSA modulus (base64url)
	e: string   // RSA exponent (base64url)
	alg?: string
}

interface JWKS {
	keys: JWK[]
}

export interface OktaClaims {
	sub: string
	iss: string
	aud: string | string[]
	exp: number
	iat: number
	nonce?: string
	preferred_username?: string
	email?: string
	name?: string
	groups?: string[]
}

// ---------------------------------------------------------------------------
// JWKS Cache
// ---------------------------------------------------------------------------

const JWKS_CACHE_TTL_MS = 60 * 60 * 1000 // 1 hour

let cachedJWKS: JWKS | null = null
let cachedJWKSTime = 0
let cachedJWKSIssuer = ''

async function fetchJWKS(issuer: string): Promise<JWKS> {
	const now = Date.now()

	// Return cached if valid and same issuer
	if (cachedJWKS && cachedJWKSIssuer === issuer && (now - cachedJWKSTime) < JWKS_CACHE_TTL_MS) {
		return cachedJWKS
	}

	const jwksUrl = `${issuer}/v1/keys`
	logger.info(`Fetching JWKS from ${jwksUrl}`)

	const response = await get({ url: jwksUrl })
	const jwks = JSON.parse(response) as JWKS

	if (!jwks.keys || !Array.isArray(jwks.keys) || jwks.keys.length === 0) {
		throw new Error('JWKS response contained no keys')
	}

	cachedJWKS = jwks
	cachedJWKSTime = now
	cachedJWKSIssuer = issuer

	logger.info(`Cached ${jwks.keys.length} keys from JWKS`)
	return jwks
}

function findKey(jwks: JWKS, kid: string): JWK | undefined {
	return jwks.keys.find(k => k.kid === kid && k.kty === 'RSA' && k.use === 'sig')
}

// ---------------------------------------------------------------------------
// Base64URL helpers
// ---------------------------------------------------------------------------

function base64urlDecode(str: string): Buffer {
	// Convert base64url to standard base64
	let b64 = str.replace(/-/g, '+').replace(/_/g, '/')
	// Add padding
	const pad = b64.length % 4
	if (pad === 2) b64 += '=='
	else if (pad === 3) b64 += '='
	return Buffer.from(b64, 'base64')
}

// ---------------------------------------------------------------------------
// JWT parsing and verification
// ---------------------------------------------------------------------------

interface JWTHeader {
	alg: string
	kid: string
	typ?: string
}

function decodeJWTParts(token: string): { header: JWTHeader; payload: OktaClaims; signatureInput: string; signature: Buffer } {
	const parts = token.split('.')
	if (parts.length !== 3) {
		throw new Error('Invalid JWT: expected 3 parts')
	}

	const header = JSON.parse(base64urlDecode(parts[0]).toString('utf8')) as JWTHeader
	const payload = JSON.parse(base64urlDecode(parts[1]).toString('utf8')) as OktaClaims
	const signature = base64urlDecode(parts[2])
	const signatureInput = `${parts[0]}.${parts[1]}`

	return { header, payload, signatureInput, signature }
}

function jwkToPublicKey(jwk: JWK): crypto.KeyObject {
	// Build a JWK object for crypto.createPublicKey
	return crypto.createPublicKey({
		key: {
			kty: 'RSA',
			n: jwk.n,
			e: jwk.e,
		},
		format: 'jwk'
	})
}

function verifySignature(signatureInput: string, signature: Buffer, publicKey: crypto.KeyObject, algorithm: string): boolean {
	// Map JWT algorithm to Node.js digest
	const digestMap: Record<string, string> = {
		'RS256': 'sha256',
		'RS384': 'sha384',
		'RS512': 'sha512',
	}
	const digest = digestMap[algorithm]
	if (!digest) {
		throw new Error(`Unsupported JWT algorithm: ${algorithm}`)
	}

	const verifier = crypto.createVerify(`RSA-${digest.toUpperCase()}`)
	verifier.update(signatureInput)
	return verifier.verify(publicKey, signature)
}

function validateClaims(claims: OktaClaims, issuer: string, audience?: string, expectedNonce?: string): string | null {
	const now = Math.floor(Date.now() / 1000)

	// Clock skew tolerance (5 minutes)
	const SKEW = 300

	if (claims.iss !== issuer) {
		return `Invalid issuer: expected "${issuer}", got "${claims.iss}"`
	}

	if (audience) {
		const aud = Array.isArray(claims.aud) ? claims.aud : [claims.aud]
		if (!aud.includes(audience)) {
			return `Invalid audience: expected "${audience}", got "${claims.aud}"`
		}
	}

	if (claims.exp && claims.exp + SKEW < now) {
		return `Token expired at ${new Date(claims.exp * 1000).toISOString()}`
	}

	if (claims.iat && claims.iat - SKEW > now) {
		return `Token issued in the future: ${new Date(claims.iat * 1000).toISOString()}`
	}

	// Replay defense for OAuth callback flows: the caller stashes a nonce in the
	// authorize URL, Okta echoes it back in the id_token, and we verify they match
	// here. A missing or mismatched nonce fails the token regardless of signature.
	if (expectedNonce) {
		if (!claims.nonce) {
			return 'Missing nonce claim'
		}
		if (claims.nonce !== expectedNonce) {
			return 'Nonce mismatch'
		}
	}

	return null
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

/**
 * Validate an Okta JWT (access token or ID token).
 *
 * Fetches JWKS from the issuer (cached for 1 hour), verifies the RS256
 * signature, and validates standard claims (iss, aud, exp, iat). When
 * `expectedNonce` is supplied, the `nonce` claim must match exactly — use this
 * on the OAuth callback path to defeat id_token replay.
 *
 * @returns Decoded claims if valid, null if validation fails.
 */
export async function validateOktaJwt(
	token: string,
	issuer: string,
	audience?: string,
	expectedNonce?: string
): Promise<OktaClaims | null> {
	try {
		// Decode JWT
		const { header, payload, signatureInput, signature } = decodeJWTParts(token)

		// Only support RSA algorithms
		if (!header.alg || !header.alg.startsWith('RS')) {
			logger.warn(`Unsupported JWT algorithm: ${header.alg}`)
			return null
		}

		if (!header.kid) {
			logger.warn('JWT missing kid header')
			return null
		}

		// Fetch JWKS and find matching key
		let jwks = await fetchJWKS(issuer)
		let key = findKey(jwks, header.kid)

		// If key not found, force refresh JWKS (key rotation)
		if (!key) {
			logger.info(`Key ${header.kid} not found in cached JWKS, refreshing`)
			cachedJWKSTime = 0 // Force refresh
			jwks = await fetchJWKS(issuer)
			key = findKey(jwks, header.kid)
		}

		if (!key) {
			logger.warn(`No matching key found for kid: ${header.kid}`)
			return null
		}

		// Verify signature
		const publicKey = jwkToPublicKey(key)
		if (!verifySignature(signatureInput, signature, publicKey, header.alg)) {
			logger.warn('JWT signature verification failed')
			return null
		}

		// Validate claims
		const claimError = validateClaims(payload, issuer, audience, expectedNonce)
		if (claimError) {
			logger.warn(`JWT claim validation failed: ${claimError}`)
			return null
		}

		return payload
	}
	catch (err) {
		logger.warn(`JWT validation error: ${err}`)
		return null
	}
}

/**
 * Invalidate the cached JWKS. Useful for testing.
 */
export function clearJWKSCache(): void {
	cachedJWKS = null
	cachedJWKSTime = 0
	cachedJWKSIssuer = ''
}
