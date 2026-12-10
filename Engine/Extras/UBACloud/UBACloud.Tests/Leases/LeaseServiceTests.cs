// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Security.Cryptography;
using EpicGames.Horde.Common;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Moq;
using UBACloud.Commands;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Providers.Fake;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Leases
{
	[TestClass]
	public class LeaseServiceTests
	{
		const int Cores = 8;
		const string ClientIp = "198.51.100.7";

		sealed class Harness
		{
			public ManualTimeProvider Time { get; } = new ManualTimeProvider();
			public FakeProvider Provider { get; }
			public byte[] SigningKey { get; } = RandomNumberGenerator.GetBytes(32);
			public LeaseBook Book { get; private set; } = null!;
			public Sizer Sizer { get; private set; } = null!;
			public Reconciler Reconciler { get; private set; } = null!;
			public LeaseService Service { get; private set; } = null!;
			public Dictionary<string, (Guid Boot, byte[] Secret)> Agents { get; } = new Dictionary<string, (Guid, byte[])>(StringComparer.Ordinal);
			public List<LogEntry> Log { get; } = new List<LogEntry>();

			readonly bool _fakeCloud;

			public Harness(bool fakeCloud = false)
			{
				_fakeCloud = fakeCloud;
				Provider = new FakeProvider(Time);
				StartBroker();
			}

			public DateTimeOffset Now => Time.GetUtcNow();

			public void StartBroker()
			{
				Book = new LeaseBook(SigningKey, CasPartition.Shared, new ListLogger<LeaseBook>(Log));
				IOptions<BrokerOptions> options = TestBroker.Options(Cores, cloud: _fakeCloud ? "fake" : "gcp");
				Sizer = new Sizer(options);
				Reconciler = new Reconciler(Provider, Book, Sizer, options, Time, NullLogger<Reconciler>.Instance);
				Service = new LeaseService(Provider, Book, Sizer, Reconciler, options, SigningKey, Time, new ListLogger<LeaseService>(Log));
			}

			public async Task<string[]> StartHelpersAsync(int spot, int onDemand, int computePort = 7000, string? advertiseIp = null)
			{
				await Provider.SetTargetAsync(spot, onDemand, CancellationToken.None);
				await Reconciler.TickAsync(Now, CancellationToken.None);
				string[] ids = Book.Snapshot().Where(x => !Agents.ContainsKey(x.InstanceId)).Select(x => x.InstanceId).OrderBy(x => x, StringComparer.Ordinal).ToArray();
				foreach (string id in ids)
				{
					Assert.IsNotNull(await RegisterAsync(id, Guid.NewGuid(), computePort, advertiseIp));
				}
				return ids;
			}

			public async Task<RegisterResponse?> RegisterAsync(string instanceId, Guid boot, int computePort = 7000, string? advertiseIp = null)
			{
				RegisterResponse? response = await Service.RegisterAsync(new RegisterRequest($"fake:{instanceId}", boot, Cores, computePort, advertiseIp), Now, CancellationToken.None);
				if (response != null)
				{
					Agents[instanceId] = (boot, Convert.FromHexString(response.AgentSecretHex));
				}
				return response;
			}

			public HeartbeatRequest Heartbeat(string instanceId, string state, string? leaseId = null, DateTimeOffset? at = null)
			{
				(Guid boot, byte[] secret) = Agents[instanceId];
				long ts = (at ?? Now).ToUnixTimeSeconds();
				return new HeartbeatRequest(instanceId, boot, state, leaseId, ts, LeaseCrypto.HeartbeatMac(secret, instanceId, boot, state, leaseId, ts));
			}

			public Task<LeaseGrant?> AssignAsync(string user = "alice", int maxHelpers = 4, Condition? condition = null, string clientIp = ClientIp)
				=> Service.TryAssignAsync(new AssignContext(user, maxHelpers, "shared", $"{Guid.NewGuid()}-worker-0", 2, condition, IPAddress.Parse(clientIp)), Now, CancellationToken.None);

			public int CallCount(string method) => Provider.Calls.Count(x => x.Method == method);

			public LogEntry[] LeaseLines(string verb) => Log.Where(x => x.Level == LogLevel.Information && x.Message.StartsWith($"Lease {verb}", StringComparison.Ordinal)).ToArray();
		}

		[TestMethod]
		public async Task No_idle_helper_records_demand_and_returns_null()
		{
			Harness h = new Harness();
			Assert.IsNull(await h.AssignAsync());
			Assert.AreEqual(1, h.Reconciler.LastSize?.WaitingSessions);
			Assert.IsTrue(h.Provider.Calls.Any(x => x.Method == nameof(IHelperProvider.SetTargetAsync) && x.Detail == "spot=1 onDemand=0"));
		}

		[TestMethod]
		public async Task Grant_opens_firewall_for_client_ip()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync();

			Assert.IsNotNull(grant);
			Assert.AreEqual(ids[0], grant.Lease.InstanceId);
			Assert.AreEqual("alice", grant.Lease.User);
			Assert.AreEqual(LeaseCrypto.NonceLength, grant.Lease.Nonce.Length);
			Assert.IsTrue(h.Provider.Rules.TryGetValue($"{ClientIp}/32", out DateTimeOffset until));
			Assert.AreEqual(h.Now + Reconciler.RuleTtl, until);
			CollectionAssert.IsSubsetOf(new[] { "OSFamily=Linux", "WineEnabled=true", $"LogicalCores={Cores}", $"ComputeIp={grant.Ip}" }, grant.Properties.ToArray());

			// The rule is tracked: ticks renew it while the lease lives.
			int allows = h.CallCount(nameof(IHelperProvider.AllowIpAsync));
			for (int minute = 0; minute < 70; minute++)
			{
				h.Time.Advance(TimeSpan.FromMinutes(1));
				Assert.IsNotNull(await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Leased", grant.Lease.Id.ToString()), h.Now, CancellationToken.None));
			}
			Assert.IsTrue(h.CallCount(nameof(IHelperProvider.AllowIpAsync)) > allows);
		}

		[TestMethod]
		public async Task Second_lease_from_same_ip_does_not_call_allow_ip()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(2, 0);
			Assert.IsNotNull(await h.AssignAsync());
			h.Time.Advance(TimeSpan.FromSeconds(30));

			Assert.IsNotNull(await h.AssignAsync());

			Assert.AreEqual(1, h.CallCount(nameof(IHelperProvider.AllowIpAsync)));
		}

		[TestMethod]
		public async Task Lease_from_same_ip_in_second_half_of_rule_life_extends_rule()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(2, 0);
			Assert.IsNotNull(await h.AssignAsync());
			h.Time.Advance(Reconciler.RuleTtl / 2 + TimeSpan.FromMinutes(1));

			Assert.IsNotNull(await h.AssignAsync());

			Assert.AreEqual(2, h.CallCount(nameof(IHelperProvider.AllowIpAsync)));
			Assert.AreEqual(h.Now + Reconciler.RuleTtl, h.Provider.Rules[$"{ClientIp}/32"]);
		}

		[TestMethod]
		public async Task Ipv6_client_gets_128_rule()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 0);
			Assert.IsNotNull(await h.AssignAsync(clientIp: "2001:db8::7"));
			Assert.IsTrue(h.Provider.Rules.ContainsKey("2001:db8::7/128"));
		}

		[TestMethod]
		public async Task Ipv4_mapped_client_gets_32_rule()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 0);
			Assert.IsNotNull(await h.AssignAsync(clientIp: $"::ffff:{ClientIp}"));
			Assert.IsTrue(h.Provider.Rules.ContainsKey($"{ClientIp}/32"));
		}

		[TestMethod]
		public async Task User_at_cap_gets_null()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(2, 0);
			Assert.IsNotNull(await h.AssignAsync(maxHelpers: 1));
			Assert.IsNull(await h.AssignAsync(maxHelpers: 1));
			Assert.IsNotNull(await h.AssignAsync(user: "bob", maxHelpers: 1));
		}

		[TestMethod]
		public async Task Parallel_assigns_respect_user_cap()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(6, 0);
			LeaseGrant?[] grants = await Task.WhenAll(Enumerable.Range(0, 20).Select(_ => Task.Run(() => h.AssignAsync(maxHelpers: 2))));
			Assert.AreEqual(2, grants.Count(x => x != null));
		}

		[TestMethod]
		public async Task Condition_mismatch_gets_null()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 0);
			Assert.IsNull(await h.AssignAsync(condition: Condition.Parse("OSFamily == 'Windows'")));
			Assert.AreEqual(0, h.Sizer.Size(h.Book.Snapshot(), false, h.Now).WaitingSessions, "a request no helper can ever match raises no demand");
			Assert.IsNotNull(await h.AssignAsync(condition: Condition.Parse("(OSFamily == 'Windows' || WineEnabled == 'true') && LogicalCores >= 8")));
		}

		// A Linux HordeAgent with a Wine path advertises both compatibility families (CapabilitiesService.cs).
		[TestMethod]
		public async Task Helper_advertises_both_os_family_compatibilities_like_a_wine_horde_agent()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(3, 0);
			LeaseGrant? grant = await h.AssignAsync(condition: Condition.Parse("(OSFamily == 'Windows' || WineEnabled == 'true')"));

			Assert.IsNotNull(grant, "UBT's default condition");
			CollectionAssert.IsSubsetOf(new[] { "OSFamilyCompatibility=Linux", "OSFamilyCompatibility=Windows" }, grant.Properties.ToArray());
			Assert.IsNotNull(await h.AssignAsync(condition: Condition.Parse("OSFamilyCompatibility == 'Windows'")));
			Assert.IsNotNull(await h.AssignAsync(condition: Condition.Parse("OSFamilyCompatibility == 'Linux'")));
		}

		// Newer UBT (UBAHordeSession.GetRequirements) always ANDs the architecture onto its condition.
		const string ArchCondition = "((OSFamily == 'Windows' || WineEnabled == 'true')) && (OsArch == 'x64')";

		[TestMethod]
		public async Task Condition_requiring_x64_arch_leases_an_idle_helper()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync(condition: Condition.Parse(ArchCondition));

			Assert.IsNotNull(grant);
			CollectionAssert.Contains(grant.Properties.ToArray(), "OsArch=x64");
		}

		[TestMethod]
		public async Task Condition_requiring_x64_arch_leases_a_fake_cloud_helper()
		{
			Harness h = new Harness(fakeCloud: true);
			await h.StartHelpersAsync(1, 0, 7100, "192.0.2.50");
			Assert.IsNotNull(await h.AssignAsync(condition: Condition.Parse(ArchCondition)));
		}

		[TestMethod]
		public async Task Condition_requiring_x64_arch_with_no_idle_helper_records_demand()
		{
			Harness h = new Harness();
			Assert.IsNull(await h.AssignAsync(condition: Condition.Parse(ArchCondition)));
			Assert.AreEqual(1, h.Reconciler.LastSize?.WaitingSessions);
		}

		[TestMethod]
		public async Task Condition_requiring_arm64_arch_gets_null_and_no_demand()
		{
			Harness h = new Harness();
			Assert.IsNull(await h.AssignAsync(condition: Condition.Parse("((OSFamily == 'Windows' || WineEnabled == 'true')) && (OsArch == 'arm64')")));
			Assert.AreEqual(0, h.Reconciler.LastSize?.WaitingSessions);
			Assert.IsFalse(h.Provider.Calls.Any(x => x.Method == nameof(IHelperProvider.SetTargetAsync) && x.Detail != "spot=0 onDemand=0"), "no scale-up for an arch no helper has");

			await h.StartHelpersAsync(1, 0);
			Assert.IsNull(await h.AssignAsync(condition: Condition.Parse("OsArch == 'arm64'")));
		}

		[TestMethod]
		public async Task Pool_only_request_without_condition_is_granted()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 0);
			Assert.IsNotNull(await h.AssignAsync(condition: null));
		}

		[TestMethod]
		public async Task Spot_helper_preferred_over_on_demand()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 1);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);
			Assert.IsTrue(h.Book.Get(grant.Lease.InstanceId)!.Spot);
		}

		[TestMethod]
		public async Task AllowIp_failure_releases_claim_and_returns_null()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			h.Provider.ThrowOnAllowIp = true;
			Assert.IsNull(await h.AssignAsync());
			Assert.AreEqual(HelperState.Idle, h.Book.Get(ids[0])?.State);
			Assert.AreEqual(0, h.Book.CountLeasedBy("alice"));

			h.Provider.ThrowOnAllowIp = false;
			Assert.IsNotNull(await h.AssignAsync());
		}

		[TestMethod]
		public async Task Cancelled_assign_releases_claim()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			AssignContext ctx = new AssignContext("alice", 4, "shared", null, 2, null, IPAddress.Parse(ClientIp));
			await Assert.ThrowsAsync<OperationCanceledException>(() => h.Service.TryAssignAsync(ctx, h.Now, new CancellationToken(true)));
			Assert.AreEqual(HelperState.Idle, h.Book.Get(ids[0])?.State);
		}

		[TestMethod]
		public async Task Advertise_ip_ignored_outside_fake_cloud()
		{
			Harness cloud = new Harness(fakeCloud: false);
			string[] ids = await cloud.StartHelpersAsync(1, 0, 7100, "192.0.2.50");
			LeaseGrant? grant = await cloud.AssignAsync();
			Assert.IsNotNull(grant);
			Assert.AreEqual(cloud.Book.Get(ids[0])!.PublicIp, grant.Ip);
			Assert.AreEqual(7000, grant.Port);

			Harness fake = new Harness(fakeCloud: true);
			await fake.StartHelpersAsync(1, 0, 7100, "192.0.2.50");
			grant = await fake.AssignAsync();
			Assert.IsNotNull(grant);
			Assert.AreEqual("192.0.2.50", grant.Ip);
			Assert.AreEqual(7100, grant.Port);
		}

		[TestMethod]
		public async Task Helper_without_public_ip_not_granted_in_cloud_mode()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			h.Time.Advance(TimeSpan.FromMinutes(1));
			h.StartBroker();

			// Known only from its heartbeat, before any inventory; the address must come from the inventory.
			Assert.IsTrue(h.Book.ApplyHeartbeat(ids[0], h.Agents[ids[0]].Boot, AgentState.Idle, null, h.Now));
			Assert.AreEqual(String.Empty, h.Book.Get(ids[0])?.PublicIp);
			Assert.IsNull(await h.AssignAsync());
		}

		[TestMethod]
		public async Task Register_with_bad_identity_returns_null()
		{
			Harness h = new Harness();
			Assert.IsNull(await h.Service.RegisterAsync(new RegisterRequest("bogus", Guid.NewGuid(), Cores, 7000, null), h.Now, CancellationToken.None));
			Assert.IsNull(await h.Service.RegisterAsync(new RegisterRequest("fake:fake-spot-1", Guid.Empty, Cores, 7000, null), h.Now, CancellationToken.None));
		}

		[TestMethod]
		public async Task Register_when_identity_verification_throws_returns_null()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			provider.Setup(x => x.VerifyIdentityAsync(It.IsAny<string>(), It.IsAny<CancellationToken>())).ThrowsAsync(new InvalidOperationException("JWKS fetch failed"));
			Mock<ILogger<LeaseService>> logger = new Mock<ILogger<LeaseService>>();
			byte[] signingKey = RandomNumberGenerator.GetBytes(32);
			LeaseBook book = new LeaseBook(signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			IOptions<BrokerOptions> options = TestBroker.Options(Cores);
			Sizer sizer = new Sizer(options);
			Reconciler reconciler = new Reconciler(provider.Object, book, sizer, options, time, NullLogger<Reconciler>.Instance);
			LeaseService service = new LeaseService(provider.Object, book, sizer, reconciler, options, signingKey, time, logger.Object);

			Assert.IsNull(await service.RegisterAsync(new RegisterRequest("gcp-identity-jwt", Guid.NewGuid(), Cores, 7000, null), time.GetUtcNow(), CancellationToken.None));

			logger.Verify(x => x.Log(LogLevel.Warning, It.IsAny<EventId>(), It.IsAny<It.IsAnyType>(), It.IsAny<InvalidOperationException>(), It.IsAny<Func<It.IsAnyType, Exception?, string>>()), Times.Once());
		}

		[TestMethod]
		public async Task Register_returns_derived_secret_and_settings()
		{
			Harness h = new Harness();
			await h.Provider.SetTargetAsync(1, 0, CancellationToken.None);
			await h.Reconciler.TickAsync(h.Now, CancellationToken.None);
			Guid boot = Guid.NewGuid();
			RegisterResponse? response = await h.RegisterAsync("fake-spot-1", boot);

			Assert.IsNotNull(response);
			Assert.AreEqual("fake-spot-1", response.InstanceId);
			Assert.AreEqual(Convert.ToHexStringLower(LeaseCrypto.DeriveAgentSecret(h.SigningKey, "fake-spot-1", boot)), response.AgentSecretHex);
			Assert.AreEqual(LeaseService.HeartbeatSeconds, response.HeartbeatSeconds);
			Assert.AreEqual(10, response.WarmMinutes);
			Assert.AreEqual(HelperState.Idle, h.Book.Get("fake-spot-1")?.State);
		}

		[TestMethod]
		public async Task Second_register_with_new_boot_id_while_heartbeating_is_rejected()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			Assert.IsNotNull(await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Idle"), h.Now, CancellationToken.None));

			h.Time.Advance(TimeSpan.FromMinutes(2));
			Assert.IsNull(await h.RegisterAsync(ids[0], Guid.NewGuid()));
			Assert.IsNotNull(await h.RegisterAsync(ids[0], h.Agents[ids[0]].Boot), "the same boot may register again");

			h.Time.Advance(TimeSpan.FromMinutes(1) + TimeSpan.FromSeconds(1));
			Assert.IsNotNull(await h.RegisterAsync(ids[0], Guid.NewGuid()));
		}

		[TestMethod]
		public async Task New_boot_after_preemption_registers_at_once()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			Assert.IsTrue(await h.Service.PreemptedAsync(h.Heartbeat(ids[0], "Preempted"), h.Now, CancellationToken.None));

			// The group recreates the instance under the same name; its new boot registers well within BootFreshness of the report.
			h.Time.Advance(TimeSpan.FromMinutes(1));
			Assert.IsNotNull(await h.RegisterAsync(ids[0], Guid.NewGuid()));
			Assert.AreEqual(HelperState.Idle, h.Book.Get(ids[0])?.State);

			// Once the record is no longer preempted, another new boot is held back as before.
			Assert.IsNull(await h.RegisterAsync(ids[0], Guid.NewGuid()));
		}

		[TestMethod]
		public async Task Registration_resets_the_count_of_helpers_that_never_registered()
		{
			Harness h = new Harness();
			// One session waits the whole time; helpers that do not heartbeat are deleted after the silence limit.
			async Task RunUntilDeletedAsync(int deletes, TimeSpan limit)
			{
				DateTimeOffset end = h.Now + limit;
				while (h.CallCount(nameof(IHelperProvider.DeleteAsync)) < deletes && h.Now < end)
				{
					h.Time.Advance(Reconciler.TickInterval);
					h.Sizer.Record503("alice", "r1", h.Now);
					await h.Reconciler.TickAsync(h.Now, CancellationToken.None);
				}
				Assert.AreEqual(deletes, h.CallCount(nameof(IHelperProvider.DeleteAsync)), $"{deletes} deletes within {limit}");
			}

			await RunUntilDeletedAsync(2, TimeSpan.FromMinutes(10));
			HelperRecord? next = null;
			while (next == null)
			{
				h.Time.Advance(Reconciler.TickInterval);
				h.Sizer.Record503("alice", "r1", h.Now);
				await h.Reconciler.TickAsync(h.Now, CancellationToken.None);
				next = h.Book.Snapshot().FirstOrDefault(x => x.State == HelperState.Starting && x.Status == HelperStatus.Running);
			}
			Assert.IsNotNull(await h.RegisterAsync(next.InstanceId, Guid.NewGuid()));

			// The registered helper goes silent too; then two more never register. Without the reset the third would pause scale-up.
			await RunUntilDeletedAsync(5, TimeSpan.FromMinutes(12));
		}

		[TestMethod]
		public async Task Register_after_broker_start_refused_for_old_instance_until_window()
		{
			Harness h = new Harness();
			await h.Provider.SetTargetAsync(1, 0, CancellationToken.None);
			h.Time.Advance(TimeSpan.FromMinutes(10));
			h.StartBroker();
			await h.Reconciler.TickAsync(h.Now, CancellationToken.None);

			Assert.IsNull(await h.RegisterAsync("fake-spot-1", Guid.NewGuid()));

			// A helper created after the broker started is not held back.
			await h.Provider.SetTargetAsync(2, 0, CancellationToken.None);
			h.Time.Advance(TimeSpan.FromSeconds(10));
			await h.Reconciler.TickAsync(h.Now, CancellationToken.None);
			Assert.IsNotNull(await h.RegisterAsync("fake-spot-2", Guid.NewGuid()));

			h.Time.Advance(TimeSpan.FromMinutes(3));
			Assert.IsNotNull(await h.RegisterAsync("fake-spot-1", Guid.NewGuid()));
		}

		[TestMethod]
		public async Task Register_of_new_instance_right_after_broker_start_refreshes_inventory_and_succeeds()
		{
			Harness h = new Harness();
			await h.Provider.SetTargetAsync(1, 0, CancellationToken.None);
			Assert.IsNull(h.Book.Get("fake-spot-1"), "no tick has listed the instance yet");

			Assert.IsNotNull(await h.RegisterAsync("fake-spot-1", Guid.NewGuid()));
			Assert.AreEqual(HelperState.Idle, h.Book.Get("fake-spot-1")?.State);

			Assert.IsNull(await h.RegisterAsync("not-in-inventory", Guid.NewGuid()));
			Assert.IsNull(h.Book.Get("not-in-inventory"));
		}

		[TestMethod]
		public async Task Registered_helper_is_running_and_leasable_without_tick()
		{
			Harness h = new Harness();
			h.Provider.BootDelay = TimeSpan.FromMinutes(1);
			await h.Provider.SetTargetAsync(1, 0, CancellationToken.None);
			await h.Reconciler.TickAsync(h.Now, CancellationToken.None);
			Assert.AreEqual(HelperStatus.Starting, h.Book.Get("fake-spot-1")?.Status);

			Assert.IsNotNull(await h.RegisterAsync("fake-spot-1", Guid.NewGuid()));

			Assert.AreEqual(HelperStatus.Running, h.Book.Get("fake-spot-1")?.Status);
			Assert.IsNotNull(await h.AssignAsync());
		}

		[TestMethod]
		public async Task Heartbeat_with_wrong_mac_is_rejected()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			HeartbeatRequest valid = h.Heartbeat(ids[0], "Idle");

			Assert.AreEqual("None", (await h.Service.HeartbeatAsync(valid, h.Now, CancellationToken.None))?.Action);
			Assert.IsNull(await h.Service.HeartbeatAsync(valid with { Mac = new string('0', 64) }, h.Now, CancellationToken.None));
			Assert.IsNull(await h.Service.HeartbeatAsync(valid with { State = "Leased" }, h.Now, CancellationToken.None));
			Assert.IsNull(await h.Service.HeartbeatAsync(valid with { BootId = Guid.NewGuid() }, h.Now, CancellationToken.None));
			Assert.IsNull(await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Idle", at: h.Now - TimeSpan.FromMinutes(6)), h.Now, CancellationToken.None), "outside the skew window");
			Assert.IsNull(await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Bogus"), h.Now, CancellationToken.None));
			Assert.IsNull(await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Leased", "not-a-lease"), h.Now, CancellationToken.None));
		}

		[TestMethod]
		public async Task Heartbeat_tells_retiring_helper_to_retire()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			h.Book.MarkRetiring(ids[0]);
			Assert.AreEqual("Retire", (await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Idle"), h.Now, CancellationToken.None))?.Action);
		}

		[TestMethod]
		public async Task Preempted_releases_lease()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);

			Assert.IsFalse(await h.Service.PreemptedAsync(h.Heartbeat(ids[0], "Preempted", grant.Lease.Id.ToString()) with { Mac = new string('0', 64) }, h.Now, CancellationToken.None));
			Assert.AreEqual(HelperState.Leased, h.Book.Get(ids[0])?.State);

			Assert.IsTrue(await h.Service.PreemptedAsync(h.Heartbeat(ids[0], "Preempted", grant.Lease.Id.ToString()), h.Now, CancellationToken.None));
			Assert.AreEqual(HelperState.Preempted, h.Book.Get(ids[0])?.State);
			Assert.IsNull(h.Book.Get(ids[0])?.Lease);
			Assert.AreEqual(0, h.Book.CountLeasedBy("alice"));
		}
	
		static void AssertEndLine(LogEntry line, LeaseGrant grant, string reason)
		{
			Assert.AreEqual(reason, line.Field("Reason"), line.Message);
			Assert.AreEqual("alice", line.Field("User"), line.Message);
			Assert.AreEqual(grant.Lease.InstanceId, line.Field("InstanceId"), line.Message);
			Assert.AreEqual(grant.Lease.Id.ToString(), line.Field("LeaseId"), line.Message);
			Assert.AreEqual("spot", line.Field("Capacity"), line.Message);
		}

		[TestMethod]
		public async Task Grant_logs_user_client_helper_lease_and_capacity_but_no_key()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(0, 1);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);

			LogEntry line = h.LeaseLines("granted").Single();
			Assert.AreEqual("alice", line.Field("User"), line.Message);
			Assert.AreEqual(ClientIp, line.Field("ClientIp"), line.Message);
			Assert.AreEqual(grant.Lease.InstanceId, line.Field("InstanceId"), line.Message);
			Assert.AreEqual(grant.Lease.Id.ToString(), line.Field("LeaseId"), line.Message);
			Assert.AreEqual("on-demand", line.Field("Capacity"), line.Message);
			string all = String.Join("\n", h.Log.Select(x => x.Message + " " + String.Join(" ", x.Fields.Values)));
			StringAssert.DoesNotMatch(all, new System.Text.RegularExpressions.Regex(Convert.ToHexString(grant.Lease.Key), System.Text.RegularExpressions.RegexOptions.IgnoreCase));
			StringAssert.DoesNotMatch(all, new System.Text.RegularExpressions.Regex(Convert.ToHexString(grant.Lease.Nonce), System.Text.RegularExpressions.RegexOptions.IgnoreCase));
		}

		[TestMethod]
		public async Task Refused_assign_logs_no_grant()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 0);
			h.Provider.ThrowOnAllowIp = true;
			Assert.IsNull(await h.AssignAsync());
			Assert.AreEqual(0, h.LeaseLines("granted").Length);
		}

		[TestMethod]
		public async Task Lease_released_by_idle_heartbeat_after_attach_logs_released()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);
			await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Leased", grant.Lease.Id.ToString()), h.Now, CancellationToken.None);
			Assert.AreEqual(0, h.LeaseLines("ended").Length);

			await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Idle"), h.Now, CancellationToken.None);

			AssertEndLine(h.LeaseLines("ended").Single(), grant, "released");
		}

		[TestMethod]
		public async Task Lease_never_attached_logs_expired_after_attach_window()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);
			await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Idle"), h.Now, CancellationToken.None);
			Assert.AreEqual(0, h.LeaseLines("ended").Length);

			h.Time.Advance(LeaseBook.AttachWindow + TimeSpan.FromSeconds(1));
			await h.Service.HeartbeatAsync(h.Heartbeat(ids[0], "Idle"), h.Now, CancellationToken.None);

			AssertEndLine(h.LeaseLines("ended").Single(), grant, "expired");
		}

		[TestMethod]
		public async Task Preempted_lease_logs_preempted()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);

			await h.Service.PreemptedAsync(h.Heartbeat(ids[0], "Preempted", grant.Lease.Id.ToString()), h.Now, CancellationToken.None);

			AssertEndLine(h.LeaseLines("ended").Single(), grant, "preempted");
		}

		[TestMethod]
		public async Task Lease_of_helper_gone_from_inventory_logs_gone()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);

			h.Book.ApplyInventory(new HelperInventory(Array.Empty<Helper>(), 0, 0, false), h.Now);

			AssertEndLine(h.LeaseLines("ended").Single(), grant, "gone");
		}

		[TestMethod]
		public async Task Lease_of_rebooted_helper_logs_rebooted()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			LeaseGrant? grant = await h.AssignAsync();
			Assert.IsNotNull(grant);

			h.Book.ApplyRegistration(ids[0], Guid.NewGuid(), Cores, LeaseService.ComputePort, null, h.Now);

			AssertEndLine(h.LeaseLines("ended").Single(), grant, "rebooted");
		}
	}
}
