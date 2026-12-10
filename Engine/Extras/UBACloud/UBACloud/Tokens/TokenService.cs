// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Buffers.Text;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using Microsoft.Extensions.Logging;
using Microsoft.IdentityModel.JsonWebTokens;
using Microsoft.IdentityModel.Tokens;
using UBACloud.Providers;

namespace UBACloud.Tokens
{
	/// <summary>
	/// What a bearer token grants.
	/// </summary>
	public enum PrincipalKind
	{
		/// <summary>Not a valid token.</summary>
		None,
		/// <summary>The install's admin secret: all of <c>/v1/admin/*</c>.</summary>
		Admin,
		/// <summary>A developer JWT minted through the admin API.</summary>
		Developer,
	}

	/// <summary>
	/// Claims of a validated developer token.
	/// </summary>
	/// <param name="User">Token subject.</param>
	/// <param name="Version">User version the token was minted at; revocation bumps it.</param>
	/// <param name="MaxHelpers">Helpers this user may hold at once.</param>
	public sealed record TokenClaims(string User, int Version, int MaxHelpers);

	/// <summary>
	/// Result of classifying a bearer token.
	/// </summary>
	/// <param name="Kind">What the token grants.</param>
	/// <param name="Claims">Developer claims; null for every other kind.</param>
	public sealed record Principal(PrincipalKind Kind, TokenClaims? Claims = null)
	{
		/// <summary>Invalid token.</summary>
		public static Principal None { get; } = new Principal(PrincipalKind.None);
	}

	/// <summary>
	/// Classifies bearer tokens and mints and revokes developer JWTs (HS256 keyed by <c>HKDF(signingKey, "jwt")</c>).
	/// Secrets come from <c>ubacloud-&lt;install&gt;-{signing,admin,users}</c>; the broker creates the signing key and admin when they have no value.
	/// </summary>
	public sealed class TokenService
	{
		static readonly TimeSpan s_usersCacheTime = TimeSpan.FromSeconds(60);
		static readonly JsonWebTokenHandler s_jwtHandler = new JsonWebTokenHandler { SetDefaultTimesOnTokenCreation = false };

		readonly ISecretStore _secrets;
		readonly string _usersSecret;
		readonly TimeProvider _time;
		readonly byte[] _signingKey;
		readonly SigningCredentials _jwtSigning;
		readonly TokenValidationParameters _jwtValidation;
		readonly byte[] _adminHash;
		readonly SemaphoreSlim _usersLock = new SemaphoreSlim(1, 1);
		Dictionary<string, UserEntry> _users = new Dictionary<string, UserEntry>(StringComparer.Ordinal);
		DateTimeOffset _usersExpiry = DateTimeOffset.MinValue;

		sealed record UserEntry([property: JsonPropertyName("version")] int Version);

		TokenService(ISecretStore secrets, string install, TimeProvider time, byte[] signingKey, string admin)
		{
			_secrets = secrets;
			_usersSecret = $"ubacloud-{install}-users";
			_time = time;
			_signingKey = signingKey;
			SymmetricSecurityKey jwtKey = new SymmetricSecurityKey(HKDF.DeriveKey(HashAlgorithmName.SHA256, signingKey, 32, Array.Empty<byte>(), "jwt"u8.ToArray()));
			_jwtSigning = new SigningCredentials(jwtKey, SecurityAlgorithms.HmacSha256);
			_jwtValidation = new TokenValidationParameters
			{
				IssuerSigningKey = jwtKey,
				ValidAlgorithms = new[] { SecurityAlgorithms.HmacSha256 },
				ValidateIssuer = false,
				ValidateAudience = false,
				// exp is optional and checked against the injected clock; nbf and iat are ignored.
				ValidateLifetime = false,
			};
			_adminHash = SHA256.HashData(Encoding.UTF8.GetBytes(admin));
		}

		/// <summary>
		/// Loads the signing key (base64, at least 32 bytes) and admin secrets of an install, creating each that has no value yet:
		/// signing key from 32 random bytes in base64, admin from 32 random bytes in unpadded base64url.
		/// </summary>
		public static async Task<TokenService> CreateAsync(ISecretStore secrets, string install, TimeProvider time, ILogger logger, CancellationToken ct)
		{
			string signingKeyText = await GetOrCreateAsync(secrets, $"ubacloud-{install}-signing", () => Convert.ToBase64String(RandomNumberGenerator.GetBytes(32)), logger, ct);
			string admin = await GetOrCreateAsync(secrets, $"ubacloud-{install}-admin", () => Base64Url.EncodeToString(RandomNumberGenerator.GetBytes(32)), logger, ct);

			byte[] signingKey;
			try
			{
				signingKey = Convert.FromBase64String(signingKeyText);
			}
			catch (FormatException)
			{
				throw new InvalidOperationException($"Secret ubacloud-{install}-signing is not base64.");
			}
			if (signingKey.Length < 32)
			{
				throw new InvalidOperationException($"Secret ubacloud-{install}-signing is shorter than 32 bytes.");
			}
			return new TokenService(secrets, install, time, signingKey, admin);
		}

		static async Task<string> GetOrCreateAsync(ISecretStore secrets, string name, Func<string> create, ILogger logger, CancellationToken ct)
		{
			string? created = null;
			string value = await secrets.GetOrCreateAsync(name, () => created = create(), ct);
			if (String.IsNullOrEmpty(value))
			{
				throw new InvalidOperationException($"Secret {name} is empty.");
			}
			if (value == created)
			{
				logger.LogInformation("created {Secret}", name);
			}
			return value;
		}

		/// <summary>
		/// The decoded signing key, input of <c>LeaseCrypto.DeriveAgentSecret</c>.
		/// </summary>
		public ReadOnlySpan<byte> SigningKey => _signingKey;

		/// <summary>
		/// Classifies the value of an <c>Authorization: Bearer</c> header (without the scheme).
		/// </summary>
		public async Task<Principal> ClassifyAsync(string bearer, CancellationToken ct)
		{
			if (String.IsNullOrEmpty(bearer))
			{
				return Principal.None;
			}

			// Hashing first makes the compare constant-time regardless of length.
			byte[] bearerHash = SHA256.HashData(Encoding.UTF8.GetBytes(bearer));
			if (CryptographicOperations.FixedTimeEquals(bearerHash, _adminHash))
			{
				return new Principal(PrincipalKind.Admin);
			}

			TokenClaims? claims = await TryValidateJwtAsync(bearer);
			if (claims == null)
			{
				return Principal.None;
			}
			Dictionary<string, UserEntry> users = await GetUsersAsync(false, ct);
			if (claims.Version != CurrentVersion(users, claims.User))
			{
				return Principal.None;
			}
			return new Principal(PrincipalKind.Developer, claims);
		}

		/// <summary>
		/// Mints a developer token at the user's current version.
		/// </summary>
		public async Task<string> MintForUserAsync(string user, int maxHelpers, TimeSpan? ttl, CancellationToken ct)
		{
			ArgumentException.ThrowIfNullOrEmpty(user);
			ArgumentOutOfRangeException.ThrowIfNegative(maxHelpers);

			Dictionary<string, UserEntry> users = await GetUsersAsync(true, ct);
			Dictionary<string, object> claims = new Dictionary<string, object>
			{
				["sub"] = user,
				["ver"] = CurrentVersion(users, user),
				["max"] = maxHelpers,
			};
			if (ttl != null)
			{
				claims["exp"] = (_time.GetUtcNow() + ttl.Value).ToUnixTimeSeconds();
			}
			return s_jwtHandler.CreateToken(new SecurityTokenDescriptor { Claims = claims, SigningCredentials = _jwtSigning });
		}

		/// <summary>
		/// Invalidates every token of a user by bumping its version in the users document.
		/// </summary>
		public async Task RevokeAsync(string user, CancellationToken ct)
		{
			ArgumentException.ThrowIfNullOrEmpty(user);

			await _usersLock.WaitAsync(ct);
			try
			{
				Dictionary<string, UserEntry> users = await LoadUsersAsync(ct);
				users[user] = new UserEntry(CurrentVersion(users, user) + 1);
				await _secrets.PutAsync(_usersSecret, JsonSerializer.Serialize(users), ct);
				SetUsers(users);
			}
			finally
			{
				_usersLock.Release();
			}
		}

		static int CurrentVersion(Dictionary<string, UserEntry> users, string user)
			=> users.TryGetValue(user, out UserEntry? entry) ? entry.Version : 0;

		async Task<Dictionary<string, UserEntry>> GetUsersAsync(bool fresh, CancellationToken ct)
		{
			await _usersLock.WaitAsync(ct);
			try
			{
				if (fresh || _time.GetUtcNow() >= _usersExpiry)
				{
					SetUsers(await LoadUsersAsync(ct));
				}
				return _users;
			}
			finally
			{
				_usersLock.Release();
			}
		}

		void SetUsers(Dictionary<string, UserEntry> users)
		{
			_users = users;
			_usersExpiry = _time.GetUtcNow() + s_usersCacheTime;
		}

		async Task<Dictionary<string, UserEntry>> LoadUsersAsync(CancellationToken ct)
		{
			string? json = await _secrets.GetAsync(_usersSecret, ct);
			Dictionary<string, UserEntry>? users = String.IsNullOrEmpty(json) ? null : JsonSerializer.Deserialize<Dictionary<string, UserEntry>>(json);
			return new Dictionary<string, UserEntry>(users ?? new Dictionary<string, UserEntry>(), StringComparer.Ordinal);
		}

		async Task<TokenClaims?> TryValidateJwtAsync(string token)
		{
			TokenValidationResult result = await s_jwtHandler.ValidateTokenAsync(token, _jwtValidation);
			if (!result.IsValid || result.SecurityToken is not JsonWebToken jwt)
			{
				return null;
			}

			// Checked on the raw payload: the handler's claim reads coerce types (sub 5 to "5", exp "123" to 123).
			using JsonDocument payload = JsonDocument.Parse(Base64Url.DecodeFromChars(jwt.EncodedPayload));
			JsonElement root = payload.RootElement;
			if (root.ValueKind != JsonValueKind.Object
				|| !root.TryGetProperty("sub", out JsonElement sub) || sub.ValueKind != JsonValueKind.String || String.IsNullOrEmpty(sub.GetString())
				|| !root.TryGetProperty("ver", out JsonElement ver) || ver.ValueKind != JsonValueKind.Number || !ver.TryGetInt32(out int version)
				|| !root.TryGetProperty("max", out JsonElement max) || max.ValueKind != JsonValueKind.Number || !max.TryGetInt32(out int maxHelpers) || maxHelpers < 0)
			{
				return null;
			}
			if (root.TryGetProperty("exp", out JsonElement exp)
				&& (exp.ValueKind != JsonValueKind.Number || !exp.TryGetInt64(out long expiry) || _time.GetUtcNow().ToUnixTimeSeconds() >= expiry))
			{
				return null;
			}
			return new TokenClaims(sub.GetString()!, version, maxHelpers);
		}
	}
}
