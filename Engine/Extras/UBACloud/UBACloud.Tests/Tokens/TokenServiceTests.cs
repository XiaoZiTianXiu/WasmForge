// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Buffers.Text;
using System.Collections.Concurrent;
using System.Security.Cryptography;
using System.Text;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Providers;
using UBACloud.Providers.Fake;
using UBACloud.Tests.Support;
using UBACloud.Tokens;

namespace UBACloud.Tests.Tokens
{
	[TestClass]
	public class TokenServiceTests
	{
		static readonly byte[] s_signingKey = Convert.FromHexString("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");

		readonly ManualTimeProvider _time = new ManualTimeProvider();
		FakeSecretStore _store = null!;

		[TestInitialize]
		public async Task InitializeAsync()
		{
			IConfiguration configuration = new ConfigurationBuilder()
				.AddInMemoryCollection(new[] { new KeyValuePair<string, string?>("UBACloud:Install", "dev") })
				.Build();
			_store = new FakeSecretStore(configuration);
			await _store.PutAsync("ubacloud-dev-signing", Convert.ToBase64String(s_signingKey), CancellationToken.None);
		}

		Task<TokenService> CreateAsync() => TokenService.CreateAsync(_store, "dev", _time, NullLogger.Instance, CancellationToken.None);

		/// <summary>
		/// A store that starts empty, like a fresh install whose Terraform wrote no secret values, and counts writes.
		/// </summary>
		sealed class CountingStore : ISecretStore
		{
			public ConcurrentDictionary<string, string> Values { get; } = new ConcurrentDictionary<string, string>(StringComparer.Ordinal);

			public int Puts;

			public Task<string?> GetAsync(string name, CancellationToken ct)
				=> Task.FromResult(Values.TryGetValue(name, out string? value) ? value : null);

			public Task PutAsync(string name, string value, CancellationToken ct)
			{
				Interlocked.Increment(ref Puts);
				Values[name] = value;
				return Task.CompletedTask;
			}
		}

		sealed class ListLogger : ILogger
		{
			public List<string> Lines { get; } = new List<string>();

			public IDisposable? BeginScope<TState>(TState state) where TState : notnull => null;

			public bool IsEnabled(LogLevel logLevel) => true;

			public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
				=> Lines.Add(formatter(state, exception));
		}

		static string B64Url(byte[] data) => Convert.ToBase64String(data).TrimEnd('=').Replace('+', '-').Replace('/', '_');

		static string SignedJwt(string header, string payload)
		{
			byte[] key = HKDF.DeriveKey(HashAlgorithmName.SHA256, s_signingKey, 32, Array.Empty<byte>(), Encoding.UTF8.GetBytes("jwt"));
			string signingInput = B64Url(Encoding.UTF8.GetBytes(header)) + "." + B64Url(Encoding.UTF8.GetBytes(payload));
			return signingInput + "." + B64Url(HMACSHA256.HashData(key, Encoding.ASCII.GetBytes(signingInput)));
		}

		[TestMethod]
		public async Task Signing_key_decoded_from_base64()
		{
			TokenService tokens = await CreateAsync();

			CollectionAssert.AreEqual(s_signingKey, tokens.SigningKey.ToArray());
		}

		[TestMethod]
		public async Task Admin_secret_classifies_admin()
		{
			TokenService tokens = await CreateAsync();

			Assert.AreEqual(PrincipalKind.Admin, (await tokens.ClassifyAsync("dev-admin", CancellationToken.None)).Kind);
			Assert.AreEqual(PrincipalKind.None, (await tokens.ClassifyAsync("dev-admin ", CancellationToken.None)).Kind);
		}

		[TestMethod]
		public async Task Missing_signing_key_and_admin_are_created_once_then_reused()
		{
			CountingStore store = new CountingStore();
			ListLogger logger = new ListLogger();

			TokenService first = await TokenService.CreateAsync(store, "fresh", _time, logger, CancellationToken.None);
			TokenService second = await TokenService.CreateAsync(store, "fresh", _time, logger, CancellationToken.None);

			Assert.AreEqual(2, store.Puts, "signing key and admin written once each");
			string signingKey = store.Values["ubacloud-fresh-signing"];
			string admin = store.Values["ubacloud-fresh-admin"];
			CollectionAssert.AreEqual(Convert.FromBase64String(signingKey), first.SigningKey.ToArray());
			CollectionAssert.AreEqual(first.SigningKey.ToArray(), second.SigningKey.ToArray());
			Assert.HasCount(32, Convert.FromBase64String(signingKey));
			Assert.HasCount(32, Base64Url.DecodeFromChars(admin));
			Assert.IsFalse(admin.Contains('='), "base64url without padding");
			Assert.AreEqual(PrincipalKind.Admin, (await second.ClassifyAsync(admin, CancellationToken.None)).Kind);
			CollectionAssert.AreEqual(new[] { "created ubacloud-fresh-signing", "created ubacloud-fresh-admin" }, logger.Lines, "names only, and only when generated");
			Assert.IsFalse(store.Values.ContainsKey("ubacloud-fresh-sweep"), "no sweep secret any more");
		}

		[TestMethod]
		public async Task Existing_signing_key_and_admin_are_kept()
		{
			CountingStore store = new CountingStore();
			store.Values["ubacloud-old-signing"] = Convert.ToBase64String(s_signingKey);
			store.Values["ubacloud-old-admin"] = "terraform-admin";

			TokenService tokens = await TokenService.CreateAsync(store, "old", _time, NullLogger.Instance, CancellationToken.None);

			Assert.AreEqual(0, store.Puts);
			CollectionAssert.AreEqual(s_signingKey, tokens.SigningKey.ToArray());
			Assert.AreEqual(PrincipalKind.Admin, (await tokens.ClassifyAsync("terraform-admin", CancellationToken.None)).Kind);
		}

		[TestMethod]
		public async Task Existing_bad_signing_key_still_fails()
		{
			foreach (string bad in new[] { "not base64!", Convert.ToBase64String(new byte[31]) })
			{
				CountingStore store = new CountingStore();
				store.Values["ubacloud-old-signing"] = bad;

				await Assert.ThrowsExactlyAsync<InvalidOperationException>(() => TokenService.CreateAsync(store, "old", _time, NullLogger.Instance, CancellationToken.None), bad);
				Assert.AreEqual(bad, store.Values["ubacloud-old-signing"], "never overwritten");
			}
		}

		[TestMethod]
		public async Task Former_sweep_secret_is_not_a_principal()
		{
			TokenService tokens = await CreateAsync();

			Assert.AreEqual(PrincipalKind.None, (await tokens.ClassifyAsync("dev-sweep", CancellationToken.None)).Kind);
		}

		[TestMethod]
		public async Task Minted_developer_token_validates()
		{
			TokenService tokens = await CreateAsync();

			string token = await tokens.MintForUserAsync("alice", 4, null, CancellationToken.None);
			Principal principal = await tokens.ClassifyAsync(token, CancellationToken.None);

			Assert.AreEqual(PrincipalKind.Developer, principal.Kind);
			Assert.AreEqual(new TokenClaims("alice", 0, 4), principal.Claims);
			// A token minted by another broker instance with the same signing key validates too.
			TokenService other = await CreateAsync();
			Assert.AreEqual(PrincipalKind.Developer, (await other.ClassifyAsync(token, CancellationToken.None)).Kind);
		}

		[TestMethod]
		public async Task Revoked_version_fails()
		{
			TokenService tokens = await CreateAsync();
			TokenService otherInstance = await CreateAsync();
			string token = await tokens.MintForUserAsync("alice", 4, null, CancellationToken.None);
			Assert.AreEqual(PrincipalKind.Developer, (await otherInstance.ClassifyAsync(token, CancellationToken.None)).Kind);

			await tokens.RevokeAsync("alice", CancellationToken.None);

			Assert.AreEqual(PrincipalKind.None, (await tokens.ClassifyAsync(token, CancellationToken.None)).Kind);
			Assert.AreEqual("{\"alice\":{\"version\":1}}", await _store.GetAsync("ubacloud-dev-users", CancellationToken.None));
			string fresh = await tokens.MintForUserAsync("alice", 4, null, CancellationToken.None);
			Assert.AreEqual(new TokenClaims("alice", 1, 4), (await tokens.ClassifyAsync(fresh, CancellationToken.None)).Claims);

			// Another instance honours the revocation once its 60 s users cache expires.
			Assert.AreEqual(PrincipalKind.Developer, (await otherInstance.ClassifyAsync(token, CancellationToken.None)).Kind);
			_time.Advance(TimeSpan.FromSeconds(61));
			Assert.AreEqual(PrincipalKind.None, (await otherInstance.ClassifyAsync(token, CancellationToken.None)).Kind);
		}

		// Minted by the hand-built HS256 code with s_signingKey at 2026-01-01T00:00:00Z; tokens already handed out must keep working.
		const string GoldenToken = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJzdWIiOiJhbGljZS5iQHN0dWRpby0xIiwidmVyIjowLCJtYXgiOjR9.hAxNTBqZT0fp3HEtvqwCQ4Bbp0bT67SbJs87a5Vemto";
		const string GoldenTokenWithExpiry = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJzdWIiOiJhbGljZS5iQHN0dWRpby0xIiwidmVyIjowLCJtYXgiOjQsImV4cCI6MTc2NzIyOTIwMH0.czZ6bzcZjacr1IYy0CL7fuModROUESKenkYrvCBkSPE";

		[TestMethod]
		public async Task Token_minted_before_refactor_still_validates()
		{
			TokenService tokens = await CreateAsync();

			Assert.AreEqual(GoldenToken, await tokens.MintForUserAsync("alice.b@studio-1", 4, null, CancellationToken.None));
			Assert.AreEqual(GoldenTokenWithExpiry, await tokens.MintForUserAsync("alice.b@studio-1", 4, TimeSpan.FromHours(1), CancellationToken.None));
			Assert.AreEqual(new TokenClaims("alice.b@studio-1", 0, 4), (await tokens.ClassifyAsync(GoldenToken, CancellationToken.None)).Claims);
			Assert.AreEqual(new TokenClaims("alice.b@studio-1", 0, 4), (await tokens.ClassifyAsync(GoldenTokenWithExpiry, CancellationToken.None)).Claims);

			_time.Advance(TimeSpan.FromHours(1));
			Assert.AreEqual(PrincipalKind.None, (await tokens.ClassifyAsync(GoldenTokenWithExpiry, CancellationToken.None)).Kind, "expired at exp, not after it");
			Assert.AreEqual(PrincipalKind.Developer, (await tokens.ClassifyAsync(GoldenToken, CancellationToken.None)).Kind);
		}

		[TestMethod]
		public async Task Garbage_is_none()
		{
			TokenService tokens = await CreateAsync();
			string valid = await tokens.MintForUserAsync("alice", 4, TimeSpan.FromHours(1), CancellationToken.None);
			string[] parts = valid.Split('.');
			string badSignature = parts[0] + "." + parts[1] + "." + B64Url(new byte[32]);

			string[] garbage =
			{
				"",
				"Bearer dev-admin",
				"a.b.c",
				"...",
				badSignature,
				parts[0] + "." + parts[1] + ".",
				SignedJwt("{\"alg\":\"none\",\"typ\":\"JWT\"}", "{\"sub\":\"alice\",\"ver\":0,\"max\":4}"),
				SignedJwt("not json", "{\"sub\":\"alice\",\"ver\":0,\"max\":4}"),
				SignedJwt("{\"alg\":\"HS256\",\"typ\":\"JWT\"}", "{\"ver\":0,\"max\":4}"),
				SignedJwt("{\"alg\":\"HS256\",\"typ\":\"JWT\"}", "{\"sub\":\"\",\"ver\":0,\"max\":4}"),
				SignedJwt("{\"alg\":\"HS256\",\"typ\":\"JWT\"}", "{\"sub\":\"alice\",\"ver\":\"0\",\"max\":4}"),
				SignedJwt("{\"alg\":\"HS256\",\"typ\":\"JWT\"}", "{\"sub\":\"alice\",\"ver\":0}"),
			};
			foreach (string bearer in garbage)
			{
				Assert.AreEqual(PrincipalKind.None, (await tokens.ClassifyAsync(bearer, CancellationToken.None)).Kind, bearer);
			}

			Assert.AreEqual(PrincipalKind.Developer, (await tokens.ClassifyAsync(valid, CancellationToken.None)).Kind);
			_time.Advance(TimeSpan.FromHours(1) + TimeSpan.FromSeconds(1));
			Assert.AreEqual(PrincipalKind.None, (await tokens.ClassifyAsync(valid, CancellationToken.None)).Kind);
		}

		[TestMethod]
		public async Task Signed_token_checks_only_alg_and_its_own_claims()
		{
			TokenService tokens = await CreateAsync();
			long now = _time.GetUtcNow().ToUnixTimeSeconds();
			const string Header = "{\"alg\":\"HS256\",\"typ\":\"JWT\"}";
			const string Claims = "\"sub\":\"alice\",\"ver\":0,\"max\":4";

			string[] accepted =
			{
				SignedJwt("{\"alg\":\"HS256\"}", "{" + Claims + "}"),
				SignedJwt("{\"alg\":\"HS256\",\"typ\":\"other\",\"kid\":\"unknown\"}", "{" + Claims + "}"),
				SignedJwt(Header, "{" + Claims + $",\"exp\":{now + 1}}}"),
				SignedJwt(Header, "{" + Claims + $",\"nbf\":{now + 3600},\"iat\":{now + 3600}}}"),
				SignedJwt(Header, "{" + Claims + ",\"iss\":\"someone\",\"aud\":\"something\",\"extra\":[1]}"),
			};
			List<string> wrong = new List<string>();
			foreach (string bearer in accepted)
			{
				if ((await tokens.ClassifyAsync(bearer, CancellationToken.None)).Claims != new TokenClaims("alice", 0, 4))
				{
					wrong.Add("refused " + bearer);
				}
			}

			string[] rejected =
			{
				SignedJwt("{\"alg\":\"hs256\",\"typ\":\"JWT\"}", "{" + Claims + "}"),
				SignedJwt("{\"alg\":\"HS512\",\"typ\":\"JWT\"}", "{" + Claims + "}"),
				SignedJwt("[]", "{" + Claims + "}"),
				SignedJwt(Header, "[]"),
				SignedJwt(Header, "{" + Claims + $",\"exp\":{now}}}"),
				SignedJwt(Header, "{" + Claims + $",\"exp\":\"{now + 3600}\"}}"),
				SignedJwt(Header, "{" + Claims + ",\"exp\":1e10}"),
				SignedJwt(Header, "{\"sub\":5,\"ver\":0,\"max\":4}"),
				SignedJwt(Header, "{\"sub\":\"alice\",\"ver\":2147483648,\"max\":4}"),
				SignedJwt(Header, "{\"sub\":\"alice\",\"ver\":0,\"max\":-1}"),
				SignedJwt(Header, "{\"sub\":\"alice\",\"ver\":0,\"max\":4.5}"),
				SignedJwt(Header, "{" + Claims + "}") + ".a.b",
				SignedJwt(Header, "{" + Claims + "/*comment*/}"),
				SignedJwt(Header, "{" + Claims + ",}"),
			};
			foreach (string bearer in rejected)
			{
				if ((await tokens.ClassifyAsync(bearer, CancellationToken.None)).Kind != PrincipalKind.None)
				{
					wrong.Add("accepted " + bearer);
				}
			}
			Assert.AreEqual(0, wrong.Count, String.Join(Environment.NewLine, wrong));
		}
	}
}
