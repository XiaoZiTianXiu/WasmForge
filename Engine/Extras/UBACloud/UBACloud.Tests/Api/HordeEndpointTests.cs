// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Text;
using System.Text.Json;
using EpicGames.Horde;
using EpicGames.Horde.Compute;
using EpicGames.Horde.Compute.Clients;
using EpicGames.Horde.Server;
using Microsoft.AspNetCore.Mvc.Testing;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Commands;
using UBACloud.Leases;
using UBACloud.Providers.Fake;
using UBACloud.Tests.Support;
using UBACloud.Tokens;

namespace UBACloud.Tests.Api
{
	[TestClass]
	public class HordeEndpointTests
	{
		const string ClientAddress = "198.51.100.7";

		const string UbtRequest = """
			{"protocol":2,"requirements":{"properties":[],"resources":{},"exclusive":true},"requestId":"6f1c2a9e-0000-4000-8000-000000000001-worker-0",
			 "connection":{"ports":{"UbaPort":7001},"inactivityTimeoutMs":90000},"useUbaCache":false}
			""";

		const string CppRequest = """
			{"requirements":{"condition":"(OSFamily == 'Windows' || WineEnabled == 'true') && LogicalCores >= 4","exclusive":true},
			 "connection":{"modePreference":"direct","encryption":"aes","ports":{"UbaPort":7001,"UbaProxyPort":7002}}}
			""";

		static readonly JsonSerializerOptions s_horde = CreateHordeOptions();

		static JsonSerializerOptions CreateHordeOptions()
		{
			JsonSerializerOptions options = new JsonSerializerOptions();
			HordeHttpRequest.ConfigureJsonSerializer(options);
			return options;
		}

		internal sealed class Broker : IDisposable
		{
			readonly BrokerFactory _root;
			readonly WebApplicationFactory<Commands.BrokerOptions> _factory;

			public Broker(bool fakeCloud = true)
			{
				_root = new BrokerFactory(new Dictionary<string, string?>
				{
					["UBACloud:Cloud"] = "fake",
					["UBACloud:Install"] = "t8",
					["UBACloud:ClientIpSource"] = "ForwardedFor",
				});
				_factory = _root.WithWebHostBuilder(web => web.ConfigureServices(services =>
				{
					services.AddSingleton<TimeProvider>(Time);
					if (!fakeCloud)
					{
						// Fake helpers, served like cloud helpers: public IP and the fixed compute port.
						services.PostConfigure<BrokerOptions>(options => options.Cloud = "gcp");
					}
				}));
			}

			public ManualTimeProvider Time { get; } = new ManualTimeProvider();

			public IServiceProvider Services => _factory.Services;

			public HttpClient Client(string? bearer)
			{
				HttpClient client = _factory.CreateClient();
				if (bearer != null)
				{
					client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", bearer);
				}
				client.DefaultRequestHeaders.Add("X-Forwarded-For", ClientAddress);
				return client;
			}

			public Task<string> DeveloperTokenAsync(string user = "alice", int maxHelpers = 4)
				=> Services.GetRequiredService<TokenService>().MintForUserAsync(user, maxHelpers, null, CancellationToken.None);

			public async Task<string> StartIdleHelperAsync(int computePort = 7000, string? advertiseIp = null)
			{
				Time.Advance(Reconciler.TickInterval + TimeSpan.FromSeconds(1));
				FakeProvider provider = Services.GetRequiredService<FakeProvider>();
				LeaseBook book = Services.GetRequiredService<LeaseBook>();
				HashSet<string> known = book.Snapshot().Select(x => x.InstanceId).ToHashSet(StringComparer.Ordinal);
				await provider.SetTargetAsync(known.Count + 1, 0, CancellationToken.None);
				await Services.GetRequiredService<Reconciler>().TickAsync(Time.GetUtcNow(), CancellationToken.None);
				string id = book.Snapshot().Select(x => x.InstanceId).Single(x => !known.Contains(x));
				RegisterResponse? registered = await Services.GetRequiredService<LeaseService>()
					.RegisterAsync(new RegisterRequest($"fake:{id}", Guid.NewGuid(), 32, computePort, advertiseIp), Time.GetUtcNow(), CancellationToken.None);
				Assert.IsNotNull(registered);
				return id;
			}

			public void Dispose()
			{
				_factory.Dispose();
				_root.Dispose();
			}
		}

		static Task<HttpResponseMessage> PostJsonAsync(HttpClient client, string path, string json)
			=> client.PostAsync(path, new StringContent(json, Encoding.UTF8, "application/json"));

		static async Task<AssignComputeResponse> ReadAssignAsync(HttpResponseMessage response)
		{
			Assert.AreEqual(HttpStatusCode.OK, response.StatusCode, await response.Content.ReadAsStringAsync());
			AssignComputeResponse? assign = await response.Content.ReadFromJsonAsync<AssignComputeResponse>(s_horde);
			Assert.IsNotNull(assign);
			return assign;
		}

		[TestMethod]
		public async Task Server_info_and_cluster_succeed()
		{
			using Broker broker = new Broker();
			HttpClient client = broker.Client(await broker.DeveloperTokenAsync());

			HttpResponseMessage info = await client.GetAsync("/api/v1/server/info");
			string infoJson = await info.Content.ReadAsStringAsync();
			HttpResponseMessage cluster = await PostJsonAsync(client, "/api/v2/compute/_cluster", """{"requirements":{"exclusive":true}}""");

			Assert.AreEqual(HttpStatusCode.OK, info.StatusCode);
			GetServerInfoResponse? parsed = JsonSerializer.Deserialize<GetServerInfoResponse>(infoJson, s_horde);
			Assert.IsNotNull(parsed);
			Assert.AreEqual(HordeApiVersion.Latest, parsed.ApiVersion);
			StringAssert.StartsWith(parsed.ServerVersion, "ubacloud-");
			using JsonDocument infoDocument = JsonDocument.Parse(infoJson);
			Assert.AreEqual(JsonValueKind.Number, infoDocument.RootElement.GetProperty("apiVersion").ValueKind);

			Assert.AreEqual(HttpStatusCode.OK, cluster.StatusCode);
			GetClusterResponse? clusterResponse = await cluster.Content.ReadFromJsonAsync<GetClusterResponse>(s_horde);
			Assert.AreEqual(new ClusterId("default"), clusterResponse?.ClusterId);

			HttpClient admin = broker.Client("dev-admin");
			Assert.AreEqual(HttpStatusCode.OK, (await admin.GetAsync("/api/v1/server/info")).StatusCode);
		}

		[TestMethod]
		public async Task Assign_is_503_until_helper_idle_then_full_response()
		{
			using Broker broker = new Broker(fakeCloud: false);
			HttpClient client = broker.Client(await broker.DeveloperTokenAsync());

			HttpResponseMessage busy = await PostJsonAsync(client, "/api/v2/compute/default", UbtRequest);
			Assert.AreEqual(HttpStatusCode.ServiceUnavailable, busy.StatusCode);

			string id = await broker.StartIdleHelperAsync();
			HttpResponseMessage granted = await PostJsonAsync(client, "/api/v2/compute/default", UbtRequest);
			string json = await granted.Content.ReadAsStringAsync();
			AssignComputeResponse assign = await ReadAssignAsync(granted);

			LeaseBook book = broker.Services.GetRequiredService<LeaseBook>();
			HelperRecord helper = book.Get(id)!;
			Lease lease = helper.Lease!;
			Assert.AreEqual(helper.PublicIp, assign.Ip);
			Assert.AreEqual(LeaseService.ComputePort, assign.Port);
			Assert.AreEqual(ConnectionMode.Direct, assign.ConnectionMode);
			Assert.AreEqual(Encryption.Aes, assign.Encryption);
			Assert.AreEqual(Convert.ToHexStringLower(lease.Nonce), assign.Nonce);
			Assert.AreEqual(128, assign.Nonce.Length);
			Assert.AreEqual(Convert.ToHexStringLower(lease.Key), assign.Key);
			Assert.AreEqual(64, assign.Key.Length);
			Assert.AreEqual("", assign.Certificate);
			Assert.AreEqual(new ClusterId("default"), assign.ClusterId);
			Assert.AreEqual(lease.Id, assign.LeaseId);
			Assert.AreEqual(2, assign.Protocol);
			StringAssert.StartsWith(assign.AgentVersion, "ubacloud-");
			CollectionAssert.Contains(assign.Properties.ToArray(), "OSFamily=Linux");
			Assert.AreEqual(7001, assign.Ports["UbaPort"].Port);
			Assert.AreEqual(7001, assign.Ports["UbaPort"].AgentPort);
			Assert.AreEqual(7002, assign.Ports["UbaProxyPort"].Port);
			Assert.AreEqual(LeaseService.ComputePort, assign.Ports[ConnectionMetadataPort.ComputeId].Port);

			using JsonDocument document = JsonDocument.Parse(json);
			Assert.AreEqual(id.ToLowerInvariant(), document.RootElement.GetProperty("agentId").GetString());
			Assert.IsTrue(broker.Services.GetRequiredService<FakeProvider>().Rules.ContainsKey($"{ClientAddress}/32"));
		}

		[TestMethod]
		public async Task Assign_uses_registered_port_and_ip_only_in_fake_cloud()
		{
			using Broker fake = new Broker(fakeCloud: true);
			await fake.StartIdleHelperAsync(7100, "127.0.0.5");
			AssignComputeResponse fakeAssign = await ReadAssignAsync(await PostJsonAsync(fake.Client(await fake.DeveloperTokenAsync()), "/api/v2/compute/default", UbtRequest));

			using Broker cloud = new Broker(fakeCloud: false);
			string id = await cloud.StartIdleHelperAsync(7100, "127.0.0.5");
			AssignComputeResponse cloudAssign = await ReadAssignAsync(await PostJsonAsync(cloud.Client(await cloud.DeveloperTokenAsync()), "/api/v2/compute/default", UbtRequest));

			Assert.AreEqual("127.0.0.5", fakeAssign.Ip);
			Assert.AreEqual(7100, fakeAssign.Port);
			Assert.AreEqual(7100, fakeAssign.Ports[ConnectionMetadataPort.ComputeId].Port);
			Assert.AreEqual(cloud.Services.GetRequiredService<LeaseBook>().Get(id)!.PublicIp, cloudAssign.Ip);
			Assert.AreEqual(7000, cloudAssign.Port);
		}

		[TestMethod]
		public async Task Cpp_shaped_request_protocol_0_gets_both_uba_ports()
		{
			using Broker broker = new Broker();
			await broker.StartIdleHelperAsync();

			AssignComputeResponse assign = await ReadAssignAsync(await PostJsonAsync(broker.Client(await broker.DeveloperTokenAsync()), "/api/v2/compute/default", CppRequest));

			Assert.AreEqual(0, assign.Protocol);
			Assert.AreEqual(7001, assign.Ports["UbaPort"].AgentPort);
			Assert.AreEqual(7002, assign.Ports["UbaProxyPort"].AgentPort);
			Assert.AreEqual(Encryption.Aes, assign.Encryption);
			Assert.AreEqual(64, assign.Key.Length);
		}

		[TestMethod]
		public async Task Assign_clamps_protocol_and_rejects_bad_condition()
		{
			using Broker broker = new Broker();
			await broker.StartIdleHelperAsync();
			HttpClient client = broker.Client(await broker.DeveloperTokenAsync());

			HttpResponseMessage badCondition = await PostJsonAsync(client, "/api/v2/compute/default", """{"protocol":2,"requirements":{"condition":"OSFamily == "}}""");
			HttpResponseMessage badJson = await PostJsonAsync(client, "/api/v2/compute/default", "{not json");
			AssignComputeResponse future = await ReadAssignAsync(await PostJsonAsync(client, "/api/v2/compute/default", """{"protocol":9}"""));

			Assert.AreEqual(HttpStatusCode.BadRequest, badCondition.StatusCode);
			Assert.AreEqual(HttpStatusCode.BadRequest, badJson.StatusCode);
			Assert.AreEqual(2, future.Protocol);
		}

		[TestMethod]
		public async Task Response_protocol_equals_nonce_protocol()
		{
			using Broker broker = new Broker();
			string id = await broker.StartIdleHelperAsync();
			HttpClient client = broker.Client(await broker.DeveloperTokenAsync());

			AssignComputeResponse assign = await ReadAssignAsync(await PostJsonAsync(client, "/api/v2/compute/default", """{"protocol":9}"""));

			Guid bootId = broker.Services.GetRequiredService<LeaseBook>().Get(id)!.BootId!.Value;
			byte[] secret = LeaseCrypto.DeriveAgentSecret(broker.Services.GetRequiredService<TokenService>().SigningKey, id, bootId);
			Assert.IsTrue(LeaseCrypto.TryParseNonce(secret, Convert.FromHexString(assign.Nonce), broker.Time.GetUtcNow(), out _, out byte protocol, out _));
			Assert.AreEqual(assign.Protocol, protocol);
			Assert.AreEqual((int)ComputeProtocol.Latest, assign.Protocol);
		}

		[TestMethod]
		public async Task Unknown_cluster_is_404()
		{
			using Broker broker = new Broker();
			await broker.StartIdleHelperAsync();
			HttpClient client = broker.Client(await broker.DeveloperTokenAsync());

			HttpResponseMessage assign = await PostJsonAsync(client, "/api/v2/compute/other", UbtRequest);
			HttpResponseMessage needs = await PostJsonAsync(client, "/api/v2/compute/other/resource-needs", """{"sessionId":"s","pool":"ubacloud","resourceNeeds":{"LogicalCores":64}}""");

			Assert.AreEqual(HttpStatusCode.NotFound, assign.StatusCode);
			Assert.AreEqual(HttpStatusCode.NotFound, needs.StatusCode);
			Assert.AreEqual(HelperState.Idle, broker.Services.GetRequiredService<LeaseBook>().Snapshot().Single().State);
		}

		[TestMethod]
		public async Task Uba_cache_answers_no_cache()
		{
			using Broker broker = new Broker();
			HttpClient http = broker.Client(await broker.DeveloperTokenAsync());

			HttpResponseMessage response = await PostJsonAsync(http, "/api/v2/compute/default/uba-cache", "{}");

			Assert.AreEqual(HttpStatusCode.OK, response.StatusCode);
			using JsonDocument document = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
			Assert.AreEqual(String.Empty, document.RootElement.GetProperty("cacheEndpoint").GetString());
			Assert.AreEqual(String.Empty, document.RootElement.GetProperty("cacheSessionKey").GetString());
			Assert.IsFalse(document.RootElement.GetProperty("writeAccess").GetBoolean());

			using ServerComputeClient client = new ServerComputeClient(http, NullLogger.Instance);
			UbaConfig config = await client.AllocateUbaCacheServerAsync(new ClusterId("default"));
			Assert.AreEqual(String.Empty, config.CacheEndpoint);
		}

		[TestMethod]
		public async Task Resource_needs_recorded()
		{
			using Broker broker = new Broker();

			HttpResponseMessage response = await PostJsonAsync(broker.Client(await broker.DeveloperTokenAsync()), "/api/v2/compute/default/resource-needs",
				"""{"sessionId":"session-1","pool":"ubacloud","resourceNeeds":{"LogicalCores":64}}""");

			Assert.AreEqual(HttpStatusCode.OK, response.StatusCode);
			using JsonDocument document = JsonDocument.Parse(await response.Content.ReadAsStringAsync());
			Assert.AreEqual("Resource needs set", document.RootElement.GetProperty("message").GetString());
			Assert.AreEqual(64, broker.Services.GetRequiredService<Reconciler>().LastSize?.DemandCores);
		}

		[TestMethod]
		public async Task Resource_needs_without_session_or_needs_is_400()
		{
			using Broker broker = new Broker();
			HttpClient client = broker.Client(await broker.DeveloperTokenAsync());

			foreach (string body in new[]
			{
				"""{"sessionId":null,"pool":"ubacloud","resourceNeeds":{"LogicalCores":64}}""",
				"""{"sessionId":"","pool":"ubacloud","resourceNeeds":{"LogicalCores":64}}""",
				"""{"pool":"ubacloud","resourceNeeds":{"LogicalCores":64}}""",
				"""{"sessionId":"session-1","pool":"ubacloud","resourceNeeds":null}""",
			})
			{
				Assert.AreEqual(HttpStatusCode.BadRequest, (await PostJsonAsync(client, "/api/v2/compute/default/resource-needs", body)).StatusCode, body);
			}
			Assert.IsNull(broker.Services.GetRequiredService<Reconciler>().LastSize);
		}

		[TestMethod]
		public async Task Resource_needs_above_the_limits_are_clamped()
		{
			using Broker broker = new Broker();

			// UBT asks for its MaxCores (default 576) minus the cores it holds, often more than the install or the user may have.
			HttpResponseMessage capped = await PostJsonAsync(broker.Client(await broker.DeveloperTokenAsync("alice", 4)), "/api/v2/compute/default/resource-needs",
				"""{"sessionId":"session-1","pool":"ubacloud","resourceNeeds":{"LogicalCores":576}}""");
			Assert.AreEqual(HttpStatusCode.OK, capped.StatusCode);
			Assert.AreEqual(4 * 32, broker.Services.GetRequiredService<Reconciler>().LastSize?.DemandCores);

			broker.Time.Advance(Reconciler.TickInterval);
			HttpResponseMessage huge = await PostJsonAsync(broker.Client(await broker.DeveloperTokenAsync("bob", 100)), "/api/v2/compute/default/resource-needs",
				"""{"sessionId":"session-2","pool":"ubacloud","resourceNeeds":{"LogicalCores":2147483647}}""");
			Assert.AreEqual(HttpStatusCode.OK, huge.StatusCode);
			Assert.AreEqual(8 * 32, broker.Services.GetRequiredService<Reconciler>().LastSize?.DemandCores);
		}

		[TestMethod]
		public async Task Resource_needs_requires_developer_token()
		{
			using Broker broker = new Broker();

			HttpResponseMessage response = await PostJsonAsync(broker.Client("dev-admin"), "/api/v2/compute/default/resource-needs",
				"""{"sessionId":"session-1","pool":"ubacloud","resourceNeeds":{"LogicalCores":64}}""");

			Assert.AreEqual(HttpStatusCode.Unauthorized, response.StatusCode);
			Assert.AreEqual("", await response.Content.ReadAsStringAsync());
			Assert.IsNull(broker.Services.GetRequiredService<Reconciler>().LastSize);
		}

		[TestMethod]
		public async Task Admin_secret_cannot_lease()
		{
			using Broker broker = new Broker();
			await broker.StartIdleHelperAsync();

			HttpResponseMessage admin = await PostJsonAsync(broker.Client("dev-admin"), "/api/v2/compute/default", UbtRequest);

			Assert.AreEqual(HttpStatusCode.Unauthorized, admin.StatusCode);
			Assert.AreEqual("", await admin.Content.ReadAsStringAsync());
			Assert.AreEqual(HelperState.Idle, broker.Services.GetRequiredService<LeaseBook>().Snapshot().Single().State);
		}

		[TestMethod]
		public async Task Unresolved_client_ip_is_503()
		{
			using Broker broker = new Broker();
			await broker.StartIdleHelperAsync();
			HttpClient client = broker.Client(await broker.DeveloperTokenAsync());
			client.DefaultRequestHeaders.Remove("X-Forwarded-For");

			HttpResponseMessage response = await PostJsonAsync(client, "/api/v2/compute/default", UbtRequest);

			Assert.AreEqual(HttpStatusCode.ServiceUnavailable, response.StatusCode);
			Assert.AreEqual(HelperState.Idle, broker.Services.GetRequiredService<LeaseBook>().Snapshot().Single().State);
		}
	}
}
