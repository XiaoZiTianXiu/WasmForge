// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Http.Json;
using System.Text;
using System.Text.Json;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Providers.Fake;
using UBACloud.Tokens;
using Broker = UBACloud.Tests.Api.HordeEndpointTests.Broker;

namespace UBACloud.Tests.Api
{
	[TestClass]
	public class AgentAndAdminEndpointTests
	{
		const string AdminSecret = "dev-admin";
		const string LeaseIdHex = "0123456789abcdef01234567";

		// What the agent sends and reads.
		static readonly JsonSerializerOptions s_agentJson = new JsonSerializerOptions(JsonSerializerDefaults.Web);

		static readonly string[] s_adminOnlyRoutes =
		{
			"POST /v1/admin/tokens",
			"POST /v1/admin/tokens/alice/revoke",
			"GET /v1/admin/status",
			"GET /v1/admin/whoami",
		};

		static async Task<string> StartUnregisteredHelperAsync(Broker broker)
		{
			broker.Time.Advance(Reconciler.TickInterval + TimeSpan.FromSeconds(1));
			await broker.Services.GetRequiredService<FakeProvider>().SetTargetAsync(1, 0, CancellationToken.None);
			await broker.Services.GetRequiredService<Reconciler>().TickAsync(broker.Time.GetUtcNow(), CancellationToken.None);
			return broker.Services.GetRequiredService<LeaseBook>().Snapshot().Single().InstanceId;
		}

		static HeartbeatRequest Heartbeat(Broker broker, byte[] secret, string instanceId, Guid bootId, string state, string? leaseId = null)
		{
			long ts = broker.Time.GetUtcNow().ToUnixTimeSeconds();
			return new HeartbeatRequest(instanceId, bootId, state, leaseId, ts, LeaseCrypto.HeartbeatMac(secret, instanceId, bootId, state, leaseId, ts));
		}

		static HeartbeatRequest Heartbeat(Broker broker, string instanceId, Guid bootId, string state, string? leaseId = null)
			=> Heartbeat(broker, LeaseCrypto.DeriveAgentSecret(broker.Services.GetRequiredService<TokenService>().SigningKey, instanceId, bootId), instanceId, bootId, state, leaseId);

		static Task<HttpResponseMessage> PostAgentAsync<T>(Broker broker, string route, T body)
			=> broker.Client(null).PostAsJsonAsync($"/v1/agent/{route}", body, s_agentJson);

		static Task<HttpResponseMessage> PostJsonAsync(HttpClient client, string path, string json)
			=> client.PostAsync(path, new StringContent(json, Encoding.UTF8, "application/json"));

		static Task<HttpResponseMessage> SendAsync(HttpClient client, string route)
		{
			string[] parts = route.Split(' ');
			HttpRequestMessage request = new HttpRequestMessage(new HttpMethod(parts[0]), parts[1]);
			if (request.Method == HttpMethod.Post)
			{
				request.Content = new StringContent("""{"user":"mallory","maxHelpers":100}""", Encoding.UTF8, "application/json");
			}
			return client.SendAsync(request);
		}

		static async Task AssertEmpty401Async(HttpResponseMessage response, string what)
		{
			Assert.AreEqual(HttpStatusCode.Unauthorized, response.StatusCode, what);
			Assert.AreEqual("", await response.Content.ReadAsStringAsync(), what);
		}

		static async Task<JsonElement> ReadJsonAsync(HttpResponseMessage response)
		{
			string body = await response.Content.ReadAsStringAsync();
			Assert.AreEqual(HttpStatusCode.OK, response.StatusCode, body);
			using JsonDocument document = JsonDocument.Parse(body);
			return document.RootElement.Clone();
		}

		[TestMethod]
		public async Task Register_with_fake_identity_returns_secret()
		{
			using Broker broker = new Broker();
			string id = await StartUnregisteredHelperAsync(broker);
			Guid bootId = Guid.NewGuid();

			HttpResponseMessage response = await PostAgentAsync(broker, "register", new RegisterRequest($"fake:{id}", bootId, 32, 7000, null));

			JsonElement json = await ReadJsonAsync(response);
			byte[] expected = LeaseCrypto.DeriveAgentSecret(broker.Services.GetRequiredService<TokenService>().SigningKey, id, bootId);
			Assert.AreEqual(Convert.ToHexStringLower(expected), json.GetProperty("agentSecretHex").GetString());
			Assert.AreEqual(id, json.GetProperty("instanceId").GetString());
			Assert.AreEqual(15, json.GetProperty("heartbeatSeconds").GetInt32());
			Assert.AreEqual("no-store", response.Headers.CacheControl?.ToString());

			RegisterResponse? registered = JsonSerializer.Deserialize<RegisterResponse>(json, s_agentJson);
			Assert.IsNotNull(registered);
			HttpResponseMessage heartbeat = await PostAgentAsync(broker, "heartbeat", Heartbeat(broker, Convert.FromHexString(registered.AgentSecretHex), id, bootId, "Idle"));
			Assert.AreEqual("None", (await ReadJsonAsync(heartbeat)).GetProperty("action").GetString());
			Assert.AreEqual(HelperState.Idle, broker.Services.GetRequiredService<LeaseBook>().Get(id)?.State);
		}

		[TestMethod]
		public async Task Register_with_foreign_identity_is_401()
		{
			using Broker broker = new Broker();
			string id = await StartUnregisteredHelperAsync(broker);

			await AssertEmpty401Async(await PostAgentAsync(broker, "register", new RegisterRequest($"gcp:{id}", Guid.NewGuid(), 32, 7000, null)), "foreign identity");
			await AssertEmpty401Async(await PostAgentAsync(broker, "register", new RegisterRequest($"fake:{id}", Guid.Empty, 32, 7000, null)), "empty boot id");
			await AssertEmpty401Async(await PostAgentAsync(broker, "register", new { bootId = Guid.NewGuid(), cores = 32 }), "no identity");
			Assert.AreNotEqual(HelperState.Idle, broker.Services.GetRequiredService<LeaseBook>().Get(id)?.State);
		}

		[TestMethod]
		public async Task Bad_mac_heartbeat_and_preempted_are_401()
		{
			using Broker broker = new Broker();
			string id = await StartUnregisteredHelperAsync(broker);
			HeartbeatRequest forged = Heartbeat(broker, id, Guid.NewGuid(), "Idle") with { Mac = new string('0', 64) };

			await AssertEmpty401Async(await PostAgentAsync(broker, "heartbeat", forged), "heartbeat");
			await AssertEmpty401Async(await PostAgentAsync(broker, "preempted", forged with { State = "Preempted" }), "preempted");
			await AssertEmpty401Async(await PostAgentAsync(broker, "heartbeat", new { bootId = Guid.NewGuid(), state = "Idle" }), "no instance id");
			Assert.IsNull(broker.Services.GetRequiredService<LeaseBook>().Get(id)?.LastHeartbeat);
		}

		[TestMethod]
		public async Task Heartbeat_rebuilds_state()
		{
			using Broker broker = new Broker();
			FakeProvider provider = broker.Services.GetRequiredService<FakeProvider>();
			await provider.SetTargetAsync(2, 0, CancellationToken.None);
			string[] ids = (await provider.ListAsync(CancellationToken.None)).Helpers.Select(x => x.InstanceId).ToArray();
			LeaseBook book = broker.Services.GetRequiredService<LeaseBook>();
			Assert.AreEqual(0, book.Snapshot().Count, "a restarted broker knows no helper");

			HttpResponseMessage leased = await PostAgentAsync(broker, "heartbeat", Heartbeat(broker, ids[0], Guid.NewGuid(), "Leased", LeaseIdHex));
			HttpResponseMessage idle = await PostAgentAsync(broker, "heartbeat", Heartbeat(broker, ids[1], Guid.NewGuid(), "Idle"));

			Assert.AreEqual("None", (await ReadJsonAsync(leased)).GetProperty("action").GetString());
			Assert.AreEqual("None", (await ReadJsonAsync(idle)).GetProperty("action").GetString());
			Assert.AreEqual(HelperState.Leased, book.Get(ids[0])?.State);
			Assert.AreEqual(LeaseIdHex, book.Get(ids[0])?.Lease?.Id.ToString());
			Assert.AreEqual(HelperState.Idle, book.Get(ids[1])?.State);
			Assert.IsNotNull(broker.Services.GetRequiredService<Reconciler>().LastInventory, "the heartbeat ran a tick");

			Guid bootId = book.Get(ids[0])!.BootId!.Value;
			HttpResponseMessage preempted = await PostAgentAsync(broker, "preempted", Heartbeat(broker, ids[0], bootId, "Preempted", LeaseIdHex));
			Assert.AreEqual(HttpStatusCode.OK, preempted.StatusCode);
			Assert.AreEqual(HelperState.Preempted, book.Get(ids[0])?.State);
		}

		[TestMethod]
		public async Task Developer_token_cannot_mint()
		{
			using Broker broker = new Broker();
			HttpClient developer = broker.Client(await broker.DeveloperTokenAsync());

			foreach (string route in s_adminOnlyRoutes)
			{
				await AssertEmpty401Async(await SendAsync(developer, route), route);
			}
		}

		[TestMethod]
		public async Task Sweep_needs_no_bearer_and_is_throttled()
		{
			using Broker broker = new Broker();
			HttpClient anonymous = broker.Client(null);
			FakeProvider provider = broker.Services.GetRequiredService<FakeProvider>();
			Reconciler reconciler = broker.Services.GetRequiredService<Reconciler>();

			HttpResponseMessage swept = await anonymous.PostAsync("/v1/admin/sweep", null);
			Assert.AreEqual(HttpStatusCode.OK, swept.StatusCode);
			Assert.IsNotNull(reconciler.LastInventory, "sweep ran a tick");
			int lists = provider.Calls.Count(x => x.Method == nameof(FakeProvider.ListAsync));

			broker.Time.Advance(TimeSpan.FromSeconds(1));
			Assert.AreEqual(HttpStatusCode.OK, (await anonymous.PostAsync("/v1/admin/sweep", null)).StatusCode);
			Assert.AreEqual(lists, provider.Calls.Count(x => x.Method == nameof(FakeProvider.ListAsync)), "a second sweep within the tick interval does not tick");

			foreach (string route in s_adminOnlyRoutes)
			{
				await AssertEmpty401Async(await SendAsync(anonymous, route), route);
			}
			// A stale scheduler job may still send the old sweep secret; any bearer is ignored here.
			Assert.AreEqual(HttpStatusCode.OK, (await broker.Client("dev-sweep").PostAsync("/v1/admin/sweep", null)).StatusCode);
			Assert.AreEqual(HttpStatusCode.OK, (await broker.Client(AdminSecret).PostAsync("/v1/admin/sweep", null)).StatusCode);
		}

		[TestMethod]
		public async Task Sweeps_tick_at_most_once_a_minute()
		{
			using Broker broker = new Broker();
			HttpClient anonymous = broker.Client(null);
			FakeProvider provider = broker.Services.GetRequiredService<FakeProvider>();
			Reconciler reconciler = broker.Services.GetRequiredService<Reconciler>();
			int Lists() => provider.Calls.Count(x => x.Method == nameof(FakeProvider.ListAsync));

			Assert.AreEqual(HttpStatusCode.OK, (await anonymous.PostAsync("/v1/admin/sweep", null)).StatusCode);
			Assert.AreEqual(1, Lists());

			// Past the tick interval but within a minute of the last sweep tick: no tick, still 200.
			broker.Time.Advance(TimeSpan.FromSeconds(59));
			Assert.AreEqual(HttpStatusCode.OK, (await anonymous.PostAsync("/v1/admin/sweep", null)).StatusCode);
			Assert.AreEqual(HttpStatusCode.OK, (await broker.Client(AdminSecret).PostAsync("/v1/admin/sweep", null)).StatusCode);
			Assert.AreEqual(1, Lists(), "a sweep within 60 s of the last sweep tick does not tick");

			// Request-driven ticks keep their own 10 s throttle.
			await reconciler.TickAsync(broker.Time.GetUtcNow(), CancellationToken.None);
			Assert.AreEqual(2, Lists(), "developer and heartbeat ticks are unaffected");

			broker.Time.Advance(TimeSpan.FromSeconds(11));
			Assert.AreEqual(HttpStatusCode.OK, (await anonymous.PostAsync("/v1/admin/sweep", null)).StatusCode);
			Assert.AreEqual(3, Lists(), "a sweep 60 s after the last sweep tick ticks");
		}

		[TestMethod]
		public async Task Mint_without_max_helpers_uses_install_limit()
		{
			using Broker broker = new Broker();
			int limit = broker.Services.GetRequiredService<Microsoft.Extensions.Options.IOptions<Commands.BrokerOptions>>().Value.Limits.MaxHelpers;

			JsonElement minted = await ReadJsonAsync(await PostJsonAsync(broker.Client(AdminSecret), "/v1/admin/tokens", """{"user":"carol"}"""));

			Principal principal = await broker.Services.GetRequiredService<TokenService>().ClassifyAsync(minted.GetProperty("token").GetString()!, CancellationToken.None);
			Assert.AreEqual(new TokenClaims("carol", 0, limit), principal.Claims);
			JsonElement explicitZero = await ReadJsonAsync(await PostJsonAsync(broker.Client(AdminSecret), "/v1/admin/tokens", """{"user":"dave","maxHelpers":0}"""));
			Assert.AreEqual(0, (await broker.Services.GetRequiredService<TokenService>().ClassifyAsync(explicitZero.GetProperty("token").GetString()!, CancellationToken.None)).Claims?.MaxHelpers);
		}

		[TestMethod]
		public async Task Mint_then_lease_then_revoke_then_401()
		{
			using Broker broker = new Broker();
			await broker.StartIdleHelperAsync();
			HttpClient admin = broker.Client(AdminSecret);

			JsonElement minted = await ReadJsonAsync(await PostJsonAsync(admin, "/v1/admin/tokens", """{"user":"bob","maxHelpers":2,"ttlHours":1}"""));
			string token = minted.GetProperty("token").GetString()!;
			Principal principal = await broker.Services.GetRequiredService<TokenService>().ClassifyAsync(token, CancellationToken.None);
			Assert.AreEqual(new TokenClaims("bob", 0, 2), principal.Claims);

			HttpClient bob = broker.Client(token);
			Assert.AreEqual(HttpStatusCode.OK, (await PostJsonAsync(bob, "/api/v2/compute/default", """{"protocol":2}""")).StatusCode);

			HttpResponseMessage revoked = await admin.PostAsync("/v1/admin/tokens/bob/revoke", null);
			Assert.AreEqual(HttpStatusCode.OK, revoked.StatusCode);
			await AssertEmpty401Async(await PostJsonAsync(bob, "/api/v2/compute/default", """{"protocol":2}"""), "revoked token");
		}

		[TestMethod]
		public async Task Mint_accepts_curl_form_content_type()
		{
			using Broker broker = new Broker();

			HttpResponseMessage response = await broker.Client(AdminSecret).PostAsync("/v1/admin/tokens",
				new StringContent("""{"user":"alice","maxHelpers":8}""", Encoding.UTF8, "application/x-www-form-urlencoded"));

			Assert.IsFalse(String.IsNullOrEmpty((await ReadJsonAsync(response)).GetProperty("token").GetString()));
		}

		[TestMethod]
		public async Task Mint_rejects_bad_input()
		{
			using Broker broker = new Broker();
			HttpClient admin = broker.Client(AdminSecret);

			foreach (string body in new[] { """{"maxHelpers":2}""", """{"user":"","maxHelpers":2}""", """{"user":"bob","maxHelpers":-1}""", """{"user":"bob","maxHelpers":2,"ttlHours":0}""", "not json" })
			{
				Assert.AreEqual(HttpStatusCode.BadRequest, (await PostJsonAsync(admin, "/v1/admin/tokens", body)).StatusCode, body);
			}
		}

		[TestMethod]
		public async Task Mint_rejects_unrevocable_user_and_overflowing_ttl()
		{
			using Broker broker = new Broker();
			HttpClient admin = broker.Client(AdminSecret);

			string[] bodies =
			{
				"""{"user":"a/b","maxHelpers":1}""",
				"""{"user":"a%2Fb","maxHelpers":1}""",
				"""{"user":"a b","maxHelpers":1}""",
				$$"""{"user":"{{new string('a', 65)}}","maxHelpers":1}""",
				"""{"user":"a","maxHelpers":1,"ttlHours":1e300}""",
				"""{"user":"a","maxHelpers":1,"ttlHours":1e8}""",
			};
			foreach (string body in bodies)
			{
				Assert.AreEqual(HttpStatusCode.BadRequest, (await PostJsonAsync(admin, "/v1/admin/tokens", body)).StatusCode, body);
			}
			Assert.AreEqual(HttpStatusCode.BadRequest, (await admin.PostAsync("/v1/admin/tokens/a%2Fb/revoke", null)).StatusCode);

			foreach (string body in new[] { """{"user":"first.last@example-corp_1","maxHelpers":1,"ttlHours":87600}""", $$"""{"user":"{{new string('a', 64)}}","maxHelpers":1}""" })
			{
				Assert.AreEqual(HttpStatusCode.OK, (await PostJsonAsync(admin, "/v1/admin/tokens", body)).StatusCode, body);
			}
			Assert.AreEqual(HttpStatusCode.OK, (await admin.PostAsync("/v1/admin/tokens/first.last@example-corp_1/revoke", null)).StatusCode);
		}

		[TestMethod]
		public async Task Status_reports_last_tick_and_no_last_sweep()
		{
			using Broker broker = new Broker();
			HttpClient admin = broker.Client(AdminSecret);

			JsonElement before = await ReadJsonAsync(await admin.GetAsync("/v1/admin/status"));
			Assert.IsFalse(before.TryGetProperty("lastTickAt", out _), "no tick yet");

			broker.Time.Advance(TimeSpan.FromMinutes(1));
			DateTimeOffset sweptAt = broker.Time.GetUtcNow();
			Assert.AreEqual(HttpStatusCode.OK, (await broker.Client(null).PostAsync("/v1/admin/sweep", null)).StatusCode);
			JsonElement swept = await ReadJsonAsync(await admin.GetAsync("/v1/admin/status"));
			Assert.AreEqual(sweptAt, swept.GetProperty("lastTickAt").GetDateTimeOffset());
			// A sweep time goes stale while heartbeat ticks win the throttle, which misleads; status shows only the last tick.
			Assert.IsFalse(swept.TryGetProperty("lastSweepAt", out _));

			await broker.StartIdleHelperAsync();
			JsonElement ticked = await ReadJsonAsync(await admin.GetAsync("/v1/admin/status"));
			Assert.AreEqual(broker.Time.GetUtcNow(), ticked.GetProperty("lastTickAt").GetDateTimeOffset());
		}

		[TestMethod]
		public async Task Status_omits_creation_time_of_member_without_instance()
		{
			using Broker broker = new Broker();
			FakeProvider provider = broker.Services.GetRequiredService<FakeProvider>();
			provider.SpotStockedOut = true;
			string id = await StartUnregisteredHelperAsync(broker);

			JsonElement creating = (await ReadJsonAsync(await broker.Client(AdminSecret).GetAsync("/v1/admin/status"))).GetProperty("helpers").EnumerateArray().Single();
			Assert.AreEqual(id, creating.GetProperty("instanceId").GetString());
			Assert.IsFalse(creating.TryGetProperty("created", out _), "the broker's first-seen time is not the VM's creation time");

			provider.SpotStockedOut = false;
			broker.Time.Advance(Reconciler.TickInterval);
			await broker.Services.GetRequiredService<Reconciler>().TickAsync(broker.Time.GetUtcNow(), CancellationToken.None);
			JsonElement created = (await ReadJsonAsync(await broker.Client(AdminSecret).GetAsync("/v1/admin/status"))).GetProperty("helpers").EnumerateArray().Single();
			Assert.AreEqual(broker.Time.GetUtcNow(), created.GetProperty("created").GetDateTimeOffset());
		}

		[TestMethod]
		public async Task Whoami_reports_resolved_ip()
		{
			using Broker broker = new Broker();

			JsonElement json = await ReadJsonAsync(await broker.Client(AdminSecret).GetAsync("/v1/admin/whoami"));

			Assert.AreEqual("198.51.100.7", json.GetProperty("clientIp").GetString());
			Assert.AreEqual("ForwardedFor", json.GetProperty("clientIpSource").GetString());
			Assert.AreEqual("198.51.100.7", json.GetProperty("headers").GetProperty("X-Forwarded-For").GetString());
		}

		[TestMethod]
		public async Task Status_lists_helpers_targets_and_demand()
		{
			using Broker broker = new Broker();
			string id = await broker.StartIdleHelperAsync();

			JsonElement json = await ReadJsonAsync(await broker.Client(AdminSecret).GetAsync("/v1/admin/status"));

			JsonElement helper = json.GetProperty("helpers").EnumerateArray().Single();
			Assert.AreEqual(id, helper.GetProperty("instanceId").GetString());
			Assert.AreEqual("Idle", helper.GetProperty("state").GetString());
			Assert.AreEqual(nameof(HelperStatus.Running), helper.GetProperty("status").GetString());
			Assert.IsFalse(helper.TryGetProperty("lease", out _), "lease keys stay on the broker");
			Assert.AreEqual(1, json.GetProperty("states").GetProperty("Idle").GetInt32());
			Assert.AreEqual(1, json.GetProperty("targets").GetProperty("spot").GetInt32());
			Assert.AreEqual(0, json.GetProperty("demand").GetProperty("demandCores").GetInt32());
		}
	
		[TestMethod]
		public async Task Status_counts_current_leases_per_user()
		{
			using Broker broker = new Broker();
			for (int i = 0; i < 4; i++)
			{
				await broker.StartIdleHelperAsync();
			}
			HttpClient alice = broker.Client(await broker.DeveloperTokenAsync("alice"));
			HttpClient bob = broker.Client(await broker.DeveloperTokenAsync("bob"));
			foreach (HttpClient client in new[] { alice, alice, bob })
			{
				Assert.AreEqual(HttpStatusCode.OK, (await PostJsonAsync(client, "/api/v2/compute/default", """{"protocol":2}""")).StatusCode);
			}
			// A lease rebuilt from a heartbeat after a broker restart has no known user.
			LeaseBook book = broker.Services.GetRequiredService<LeaseBook>();
			HelperRecord idle = book.Snapshot().Single(x => x.State == HelperState.Idle);
			book.ApplyHeartbeat(idle.InstanceId, idle.BootId!.Value, AgentState.Leased, new EpicGames.Horde.Agents.Leases.LeaseId(new EpicGames.Horde.BinaryId(new byte[EpicGames.Horde.BinaryId.NumBytes])), broker.Time.GetUtcNow());

			JsonElement json = await ReadJsonAsync(await broker.Client(AdminSecret).GetAsync("/v1/admin/status"));

			Dictionary<string, int> leases = json.GetProperty("leasesByUser").EnumerateObject().ToDictionary(x => x.Name, x => x.Value.GetInt32(), StringComparer.Ordinal);
			CollectionAssert.AreEquivalent(new[] { "alice", "bob", "(unknown)" }, leases.Keys.ToArray());
			Assert.AreEqual(2, leases["alice"]);
			Assert.AreEqual(1, leases["bob"]);
			Assert.AreEqual(1, leases["(unknown)"]);
			Assert.AreEqual(4, json.GetProperty("helpers").GetArrayLength(), "helpers list kept");
		}

		[TestMethod]
		public async Task Status_without_leases_has_empty_per_user_summary()
		{
			using Broker broker = new Broker();
			await broker.StartIdleHelperAsync();

			JsonElement json = await ReadJsonAsync(await broker.Client(AdminSecret).GetAsync("/v1/admin/status"));

			Assert.AreEqual(0, json.GetProperty("leasesByUser").EnumerateObject().Count());
		}
	}
}
