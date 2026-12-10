// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Security.Cryptography;
using EpicGames.Horde;
using EpicGames.Horde.Agents.Leases;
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
	public class ReconcilerTests
	{
		const int Cores = 8;
		const string ClientCidr = "198.51.100.7/32";

		sealed class ListLogger : ILogger<Reconciler>
		{
			public List<(LogLevel Level, string Message, Exception? Error)> Entries { get; } = new List<(LogLevel, string, Exception?)>();

			public IDisposable? BeginScope<TState>(TState state) where TState : notnull => null;

			public bool IsEnabled(LogLevel logLevel) => true;

			public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
			{
				lock (Entries)
				{
					Entries.Add((logLevel, formatter(state, exception), exception));
				}
			}
		}

		sealed class Harness
		{
			public ManualTimeProvider Time { get; } = new ManualTimeProvider();
			public FakeProvider Provider { get; }
			public LeaseBook Book { get; }
			public Sizer Sizer { get; }
			public Reconciler Reconciler { get; }
			public ListLogger Logger { get; } = new ListLogger();

			readonly Dictionary<string, Guid> _boots = new Dictionary<string, Guid>(StringComparer.Ordinal);

			public Harness(CasPartition partition = CasPartition.Shared, int maxHelpers = 10, int maxLeasesPerHelper = 100, int maxLifetimeHours = 12, int warmMinutes = 10)
			{
				Provider = new FakeProvider(Time);
				Book = new LeaseBook(new byte[32], partition, NullLogger<LeaseBook>.Instance);
				IOptions<BrokerOptions> options = TestBroker.Options(Cores, partition, maxHelpers, maxLeasesPerHelper, maxLifetimeHours, warmMinutes);
				Sizer = new Sizer(options);
				Reconciler = new Reconciler(Provider, Book, Sizer, options, Time, Logger);
			}

			public DateTimeOffset Now => Time.GetUtcNow();

			public Task TickAsync() => Reconciler.TickAsync(Now, CancellationToken.None);

			// Starts helpers in the fake groups, ingests them, and registers each as idle.
			public async Task<string[]> StartHelpersAsync(int spot, int onDemand)
			{
				await Provider.SetTargetAsync(spot, onDemand, CancellationToken.None);
				await TickAsync();
				HeartbeatAll();
				return Book.Snapshot().Select(x => x.InstanceId).OrderBy(x => x, StringComparer.Ordinal).ToArray();
			}

			public void HeartbeatAll(params string[] silent)
			{
				foreach (HelperRecord record in Book.Snapshot().Where(x => x.State != HelperState.Gone && x.Status == HelperStatus.Running && !silent.Contains(x.InstanceId)))
				{
					if (!_boots.TryGetValue(record.InstanceId, out Guid boot))
					{
						boot = Guid.NewGuid();
						_boots[record.InstanceId] = boot;
						Book.ApplyRegistration(record.InstanceId, boot, Cores, 7000, null, Now);
					}
					LeaseId? leaseId = record.Lease?.Id;
					Book.ApplyHeartbeat(record.InstanceId, boot, leaseId == null ? AgentState.Idle : AgentState.Leased, leaseId, Now);
				}
			}

			// The current boot announces preemption; the group recreates the instance under the same name, and its next registration is a new boot.
			public void Preempt(string instanceId)
			{
				Assert.IsTrue(Book.ApplyHeartbeat(instanceId, _boots[instanceId], AgentState.Preempted, null, Now));
				_boots.Remove(instanceId);
				Provider.Preempt(instanceId);
			}

			// One heartbeat of the helper's current boot, as the agent would send it.
			public void Report(string instanceId, AgentState state, LeaseId? leaseId)
				=> Assert.IsTrue(Book.ApplyHeartbeat(instanceId, _boots[instanceId], state, leaseId, Now));

			public Lease Claim(string instanceId, string user = "alice")
			{
				Assert.IsTrue(Book.TryClaim(instanceId, user, user, 2, Now, out Lease lease));
				return lease;
			}

			// Advances in steps; every step heartbeats the helpers (except the silent ones) and ticks.
			public async Task RunAsync(TimeSpan total, TimeSpan step, params string[] silent)
			{
				for (TimeSpan elapsed = TimeSpan.Zero; elapsed < total; elapsed += step)
				{
					Time.Advance(step);
					HeartbeatAll(silent);
					await TickAsync();
				}
			}

			public IReadOnlyList<FakeCall> CallsOf(string method) => Provider.Calls.Where(x => x.Method == method).ToList();

			public IReadOnlyList<string> Deleted => CallsOf(nameof(IHelperProvider.DeleteAsync)).Select(x => x.Detail).ToList();
		}

		[TestMethod]
		public async Task Retries_every_5s_from_four_sessions_make_one_group_call_per_10s()
		{
			Harness h = new Harness();
			h.Provider.BootDelay = TimeSpan.FromMinutes(5);
			DateTimeOffset start = h.Now;

			// Four sessions start 1.25 s apart and each retries every 5 s; every refusal ticks inline.
			List<(TimeSpan At, int Session)> retries = new List<(TimeSpan, int)>();
			for (int session = 0; session < 4; session++)
			{
				for (TimeSpan at = TimeSpan.FromSeconds(1.25 * session); at < TimeSpan.FromSeconds(60); at += TimeSpan.FromSeconds(5))
				{
					retries.Add((at, session));
				}
			}
			foreach ((TimeSpan at, int session) in retries.OrderBy(x => x.At))
			{
				h.Time.Advance(start + at - h.Now);
				h.Sizer.Record503($"user{session}", $"request{session}", h.Now);
				await h.TickAsync();
			}

			IReadOnlyList<FakeCall> setTargets = h.CallsOf(nameof(IHelperProvider.SetTargetAsync));
			Assert.IsTrue(setTargets.Count >= 1);
			Assert.AreEqual("spot=4 onDemand=0", setTargets[^1].Detail);
			foreach (string method in new[] { nameof(IHelperProvider.SetTargetAsync), nameof(IHelperProvider.ListAsync) })
			{
				IReadOnlyList<FakeCall> calls = h.CallsOf(method);
				for (int i = 1; i < calls.Count; i++)
				{
					Assert.IsTrue(calls[i].Time - calls[i - 1].Time >= TimeSpan.FromSeconds(10), $"{method} called twice within 10 s");
				}
			}
			Assert.AreEqual(4, h.Reconciler.LastSize?.SpotTarget);
			Assert.AreEqual(4, h.Reconciler.LastInventory?.SpotTarget);
		}

		[TestMethod]
		public async Task Idle_10_minutes_deletes_that_instance()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(2, 0);
			h.Claim(ids[0]);

			await h.RunAsync(TimeSpan.FromMinutes(9.5), TimeSpan.FromSeconds(30));
			Assert.AreEqual(0, h.Deleted.Count);

			await h.RunAsync(TimeSpan.FromMinutes(1), TimeSpan.FromSeconds(30));
			CollectionAssert.AreEqual(new[] { ids[1] }, h.Deleted.ToArray());
		}

		[TestMethod]
		public async Task Deleted_instance_still_listed_as_deleting_does_not_raise_target()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(2, 0);
			h.Claim(ids[0]);

			await h.RunAsync(TimeSpan.FromMinutes(10.5), TimeSpan.FromSeconds(30));
			CollectionAssert.AreEqual(new[] { ids[1] }, h.Deleted.ToArray());
			DateTimeOffset deletedAt = h.CallsOf(nameof(IHelperProvider.DeleteAsync))[0].Time;

			await h.RunAsync(TimeSpan.FromMinutes(5), TimeSpan.FromSeconds(10));
			Assert.IsFalse(h.CallsOf(nameof(IHelperProvider.SetTargetAsync)).Any(x => x.Time >= deletedAt && !x.Detail.StartsWith("spot=1 ", StringComparison.Ordinal)));
			HelperInventory inventory = await h.Provider.ListAsync(CancellationToken.None);
			Assert.AreEqual(1, inventory.Helpers.Count);
			Assert.AreEqual(ids[0], inventory.Helpers[0].InstanceId);

			// Real clouds shrink the group when the delete is issued, while still listing the instance as deleting.
			ManualTimeProvider time = new ManualTimeProvider();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			Helper[] helpers =
			{
				new Helper("kept", "203.0.113.1", true, time.GetUtcNow(), HelperStatus.Running, true),
				new Helper("going", "203.0.113.2", true, time.GetUtcNow(), HelperStatus.Deleting, true),
			};
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).ReturnsAsync(new HelperInventory(helpers, 1, 0, false));
			Reconciler reconciler = new Reconciler(provider.Object, new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance), new Sizer(TestBroker.Options(Cores)),
				TestBroker.Options(Cores), time, new ListLogger());
			await reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);
			provider.Verify(x => x.SetTargetAsync(It.IsAny<int>(), It.IsAny<int>(), It.IsAny<CancellationToken>()), Times.Never());
		}

		[TestMethod]
		public async Task Tick_right_after_restart_deletes_nothing()
		{
			Harness before = new Harness();
			await before.StartHelpersAsync(2, 1);
			before.Time.Advance(TimeSpan.FromHours(1));

			// A new broker on the same cloud: helpers created an hour ago, never heard from by this broker.
			LeaseBook book = new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Sizer sizer = new Sizer(TestBroker.Options(Cores));
			Reconciler restarted = new Reconciler(before.Provider, book, sizer, TestBroker.Options(Cores), before.Time, before.Logger);
			before.Time.Advance(TimeSpan.FromSeconds(1));
			await restarted.TickAsync(before.Now, CancellationToken.None);
			before.Time.Advance(TimeSpan.FromMinutes(2.5));
			await restarted.TickAsync(before.Now, CancellationToken.None);

			Assert.AreEqual(0, before.Deleted.Count);
		}

		[TestMethod]
		public async Task On_demand_idle_retired_before_spot()
		{
			Harness h = new Harness();
			await h.StartHelpersAsync(2, 1);
			string[] spots = h.Book.Snapshot().Where(x => x.Spot).Select(x => x.InstanceId).Order(StringComparer.Ordinal).ToArray();
			string onDemand = h.Book.Snapshot().Single(x => !x.Spot).InstanceId;

			await h.RunAsync(TimeSpan.FromMinutes(11), TimeSpan.FromSeconds(30));

			CollectionAssert.AreEqual(new[] { onDemand, spots[0], spots[1] }, h.Deleted.ToArray());
		}

		[TestMethod]
		public async Task Silent_helper_deleted_after_3_minutes()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(2, 0);

			await h.RunAsync(TimeSpan.FromMinutes(2.5), TimeSpan.FromSeconds(30), ids[1]);
			Assert.AreEqual(0, h.Deleted.Count);

			await h.RunAsync(TimeSpan.FromMinutes(1), TimeSpan.FromSeconds(30), ids[1]);
			CollectionAssert.AreEqual(new[] { ids[1] }, h.Deleted.ToArray());
		}

		[TestMethod]
		public async Task Creating_members_without_instance_are_deleted_after_silence_limit()
		{
			Harness h = new Harness();
			h.Provider.SpotStockedOut = true;
			await h.Provider.SetTargetAsync(4, 0, CancellationToken.None);
			await h.TickAsync();
			string[] creating = h.Book.Snapshot().Select(x => x.InstanceId).ToArray();
			Assert.HasCount(4, creating);

			await h.RunAsync(TimeSpan.FromMinutes(2.5), TimeSpan.FromSeconds(30));
			Assert.AreEqual(0, h.Deleted.Count);

			await h.RunAsync(TimeSpan.FromMinutes(1), TimeSpan.FromSeconds(30));
			CollectionAssert.AreEquivalent(creating, h.Deleted.ToArray());
		}

		[TestMethod]
		public async Task Scale_up_pauses_after_three_helpers_never_register()
		{
			Harness h = new Harness();
			// A broken helper image: every helper boots, its agent never registers, and one session keeps waiting.
			async Task WaitAsync(Func<bool> until, TimeSpan limit)
			{
				DateTimeOffset end = h.Now + limit;
				while (!until() && h.Now < end)
				{
					h.Time.Advance(Reconciler.TickInterval);
					h.Sizer.Record503("alice", "r1", h.Now);
					await h.TickAsync();
				}
			}
			IReadOnlyList<FakeCall> Raises() => h.CallsOf(nameof(IHelperProvider.SetTargetAsync)).Where(x => x.Detail != "spot=0 onDemand=0").ToList();
			int Warnings() => h.Logger.Entries.Count(x => x.Level == LogLevel.Warning && x.Message.Contains("not registering", StringComparison.Ordinal));

			await WaitAsync(() => h.Deleted.Count == 3, TimeSpan.FromMinutes(15));
			Assert.AreEqual(3, h.Deleted.Count);
			DateTimeOffset paused = h.Now;
			Assert.AreEqual(1, Warnings());

			await WaitAsync(() => false, Reconciler.ScaleUpPause - TimeSpan.FromSeconds(20));
			Assert.AreEqual(0, Raises().Count(x => x.Time > paused), "no helper is started while paused");
			Assert.AreEqual(3, h.Deleted.Count);
			Assert.AreEqual(1, Warnings(), "one warning per pause");

			await WaitAsync(() => Raises().Any(x => x.Time > paused), TimeSpan.FromMinutes(1));
			Assert.IsTrue(Raises().Any(x => x.Time > paused), "scale-up resumes after the pause");
		}

		[TestMethod]
		public async Task Creating_members_deleted_during_stockout_do_not_pause_scale_up()
		{
			Harness h = new Harness();
			h.Provider.SpotStockedOut = true;
			await h.Provider.SetTargetAsync(4, 0, CancellationToken.None);
			await h.TickAsync();

			await h.RunAsync(TimeSpan.FromMinutes(3.5), TimeSpan.FromSeconds(30));
			Assert.AreEqual(4, h.Deleted.Count);
			Assert.IsFalse(h.Logger.Entries.Any(x => x.Message.Contains("not registering", StringComparison.Ordinal)), "members that never got an instance are a stock-out, not a broken image");
		}

		[TestMethod]
		public async Task Stockout_with_creating_spot_members_raises_on_demand()
		{
			Harness h = new Harness();
			h.Provider.SpotStockedOut = true;

			for (int step = 0; step <= 10; step++)
			{
				h.Sizer.Record503("alice", "r1", h.Now);
				h.Sizer.Record503("bob", "r1", h.Now);
				await h.TickAsync();
				h.Time.Advance(TimeSpan.FromSeconds(10));
			}

			Assert.IsTrue(h.Reconciler.LastSize!.OnDemandFallback);
			Assert.AreEqual(2, h.Reconciler.LastSize.OnDemandTarget);
			HelperInventory inventory = await h.Provider.ListAsync(CancellationToken.None);
			Assert.AreEqual(2, inventory.Helpers.Count(x => !x.Spot));
		}

		[TestMethod]
		public async Task Helper_with_unknown_creation_time_is_not_retired_as_worn()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			Helper unknown = new Helper("vm-1", "203.0.113.9", false, DateTimeOffset.MinValue, HelperStatus.Starting, true);
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).ReturnsAsync(new HelperInventory(new[] { unknown }, 0, 1, false));
			Reconciler reconciler = new Reconciler(provider.Object, new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance), new Sizer(TestBroker.Options(Cores)),
				TestBroker.Options(Cores), time, new ListLogger());

			await reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);

			provider.Verify(x => x.DeleteAsync(It.IsAny<string>(), It.IsAny<CancellationToken>()), Times.Never());
		}

		[TestMethod]
		public async Task Recreated_preempted_helper_is_idle_retired()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			h.Claim(ids[0]);
			h.Provider.BootDelay = TimeSpan.FromMinutes(1);

			h.Preempt(ids[0]);
			await h.RunAsync(TimeSpan.FromMinutes(2), TimeSpan.FromSeconds(30));
			Assert.AreEqual(HelperState.Idle, h.Book.Get(ids[0])!.State);
			Assert.AreEqual(0, h.Deleted.Count);

			await h.RunAsync(TimeSpan.FromMinutes(10), TimeSpan.FromSeconds(30));
			CollectionAssert.AreEqual(new[] { ids[0] }, h.Deleted.ToArray());
		}

		[TestMethod]
		public async Task Untracked_tagged_instance_deleted()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			Helper stray = new Helper("stray-1", "203.0.113.9", true, time.GetUtcNow() - TimeSpan.FromHours(1), HelperStatus.Running, false);
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).ReturnsAsync(new HelperInventory(new[] { stray }, 0, 0, false));
			Reconciler reconciler = new Reconciler(provider.Object, new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance), new Sizer(TestBroker.Options(Cores)),
				TestBroker.Options(Cores), time, new ListLogger());

			await reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);

			provider.Verify(x => x.DeleteAsync("stray-1", It.IsAny<CancellationToken>()), Times.Once());
			provider.Verify(x => x.SetTargetAsync(It.IsAny<int>(), It.IsAny<int>(), It.IsAny<CancellationToken>()), Times.Never());
		}

		[TestMethod]
		public async Task Recycle_after_max_leases_and_lifetime()
		{
			Harness h = new Harness(maxLeasesPerHelper: 2, maxLifetimeHours: 1, warmMinutes: 120);
			string[] ids = await h.StartHelpersAsync(3, 0);

			// ids[0] serves two leases; ids[1] stays leased past its lifetime; ids[2] idles past its lifetime, short of the idle timeout.
			for (int i = 0; i < 2; i++)
			{
				Lease lease = h.Claim(ids[0]);
				h.Book.Release(ids[0], lease.Id);
			}
			Lease held = h.Claim(ids[1]);
			await h.RunAsync(TimeSpan.FromSeconds(10), TimeSpan.FromSeconds(10));
			CollectionAssert.AreEqual(new[] { ids[0] }, h.Deleted.ToArray());

			await h.RunAsync(TimeSpan.FromMinutes(59.5), TimeSpan.FromSeconds(30));
			Assert.IsFalse(h.Deleted.Contains(ids[2]));
			await h.RunAsync(TimeSpan.FromMinutes(1), TimeSpan.FromSeconds(30));
			Assert.IsTrue(h.Deleted.Contains(ids[2]), "idle helper past its lifetime is recycled");
			Assert.IsFalse(h.Deleted.Contains(ids[1]), "a leased helper is not deleted");

			h.Book.Release(ids[1], held.Id);
			Assert.IsFalse(h.Book.TryClaim(ids[1], "bob", "bob", 2, h.Now, out _), "a helper due for recycling takes no new lease");
			await h.RunAsync(TimeSpan.FromSeconds(10), TimeSpan.FromSeconds(10));
			Assert.IsTrue(h.Deleted.Contains(ids[1]), "recycled once its lease ends");
		}

		[TestMethod]
		public async Task User_partition_new_tenant_gets_helper_without_waiting_for_idle_retire()
		{
			Harness h = new Harness(CasPartition.User, maxHelpers: 1);
			string[] ids = await h.StartHelpersAsync(1, 0);
			Lease lease = h.Claim(ids[0], "alice");
			h.Book.Release(ids[0], lease.Id);
			await h.RunAsync(TimeSpan.FromMinutes(1), TimeSpan.FromSeconds(10));
			Assert.AreEqual(0, h.Deleted.Count);

			Assert.IsFalse(h.Book.TryClaim(ids[0], "bob", "bob", 2, h.Now, out _));
			h.Sizer.Record503("bob", "r1", h.Now);
			await h.RunAsync(TimeSpan.FromSeconds(10), TimeSpan.FromSeconds(10));
			CollectionAssert.AreEqual(new[] { ids[0] }, h.Deleted.ToArray());

			for (int i = 0; i < 6; i++)
			{
				h.Sizer.Record503("bob", "r1", h.Now);
				await h.RunAsync(TimeSpan.FromSeconds(10), TimeSpan.FromSeconds(10));
			}
			HelperRecord fresh = h.Book.Snapshot().Single(x => x.InstanceId != ids[0] && x.State == HelperState.Idle);
			Assert.IsTrue(h.Book.TryClaim(fresh.InstanceId, "bob", "bob", 2, h.Now, out _));
		}

		[TestMethod]
		public async Task Rule_extended_while_lease_active()
		{
			Harness h = new Harness();
			string[] ids = await h.StartHelpersAsync(1, 0);
			Lease lease = h.Claim(ids[0]);
			DateTimeOffset until = h.Now + Reconciler.RuleTtl;
			await h.Provider.AllowIpAsync(ids[0], ClientCidr, until, CancellationToken.None);
			h.Reconciler.TrackClientRule(lease, ClientCidr, until);

			await h.RunAsync(TimeSpan.FromHours(3), TimeSpan.FromMinutes(5));
			Assert.IsTrue(h.Provider.Rules.TryGetValue(ClientCidr, out DateTimeOffset extended));
			Assert.IsTrue(extended > h.Now + TimeSpan.FromMinutes(30));
			int extensions = h.CallsOf(nameof(IHelperProvider.AllowIpAsync)).Count;
			Assert.IsTrue(extensions <= 6, $"rules are extended in batches, not every tick ({extensions} calls)");

			h.Book.Release(ids[0], lease.Id);
			await h.RunAsync(Reconciler.RuleTtl + TimeSpan.FromMinutes(5), TimeSpan.FromMinutes(5));
			Assert.IsFalse(h.Provider.Rules.ContainsKey(ClientCidr));
		}

		[TestMethod]
		public async Task Expired_rules_revoked()
		{
			Harness h = new Harness();
			await h.Provider.AllowIpAsync("fake-spot-1", ClientCidr, h.Now + TimeSpan.FromMinutes(1), CancellationToken.None);
			await h.TickAsync();
			Assert.IsTrue(h.Provider.Rules.ContainsKey(ClientCidr));

			h.Time.Advance(TimeSpan.FromMinutes(1) + TimeSpan.FromSeconds(10));
			await h.TickAsync();
			Assert.IsFalse(h.Provider.Rules.ContainsKey(ClientCidr));
		}

		// A fresh harness is a restarted broker: the rule of a grant made before the restart exists, but only a heartbeat brings back the lease.
		static async Task<(Harness Harness, string InstanceId)> RecoverLeaseAfterRestartAsync(int maxLifetimeHours = 12)
		{
			Harness h = new Harness(maxLifetimeHours: maxLifetimeHours);
			string[] ids = await h.StartHelpersAsync(1, 0);
			await h.Provider.AllowIpAsync(ids[0], ClientCidr, h.Now + TimeSpan.FromMinutes(30), CancellationToken.None);
			h.Report(ids[0], AgentState.Leased, new LeaseId(new BinaryId(RandomNumberGenerator.GetBytes(BinaryId.NumBytes))));
			Assert.AreEqual(String.Empty, h.Book.Get(ids[0])?.Lease?.User);
			return (h, ids[0]);
		}

		[TestMethod]
		public async Task Recovered_lease_blocks_rule_revocation_until_it_ends()
		{
			(Harness h, string id) = await RecoverLeaseAfterRestartAsync();

			await h.RunAsync(TimeSpan.FromHours(3), TimeSpan.FromMinutes(5));
			Assert.IsTrue(h.Provider.Rules.ContainsKey(ClientCidr), "the rule outlives its expiry while the recovered lease is live");

			h.Report(id, AgentState.Idle, null);
			h.Time.Advance(Reconciler.TickInterval);
			await h.TickAsync();
			Assert.IsFalse(h.Provider.Rules.ContainsKey(ClientCidr));
		}

		[TestMethod]
		public async Task Recovered_lease_blocks_rule_revocation_only_within_max_lifetime_of_broker_start()
		{
			(Harness h, _) = await RecoverLeaseAfterRestartAsync(2);

			await h.RunAsync(TimeSpan.FromHours(2) - TimeSpan.FromMinutes(5), TimeSpan.FromMinutes(5));
			Assert.IsTrue(h.Provider.Rules.ContainsKey(ClientCidr));

			await h.RunAsync(TimeSpan.FromMinutes(5), TimeSpan.FromMinutes(5));
			Assert.IsFalse(h.Provider.Rules.ContainsKey(ClientCidr), "a helper reporting a stale lease forever cannot keep rules open");
		}

		[TestMethod]
		public async Task Provider_exception_is_logged_not_thrown()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).ThrowsAsync(new InvalidOperationException("list failed"));
			provider.Setup(x => x.RevokeExpiredAsync(It.IsAny<DateTimeOffset>(), It.IsAny<CancellationToken>())).ThrowsAsync(new InvalidOperationException("revoke failed"));
			ListLogger logger = new ListLogger();
			Reconciler reconciler = new Reconciler(provider.Object, new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance), new Sizer(TestBroker.Options(Cores)),
				TestBroker.Options(Cores), time, logger);

			await reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);

			provider.Verify(x => x.RevokeExpiredAsync(It.IsAny<DateTimeOffset>(), It.IsAny<CancellationToken>()), Times.Once());
			Assert.AreEqual(2, logger.Entries.Count(x => x.Level >= LogLevel.Warning && x.Error is InvalidOperationException));
		}

		[TestMethod]
		public async Task Sizing_failure_still_revokes_expired_rules()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			// A malformed listing makes ingesting the inventory throw, as an overflowing sizer once did.
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).ReturnsAsync(new HelperInventory(new Helper[] { null! }, 0, 0, false));
			ListLogger logger = new ListLogger();
			Reconciler reconciler = new Reconciler(provider.Object, new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance), new Sizer(TestBroker.Options(Cores)),
				TestBroker.Options(Cores), time, logger);

			await reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);

			provider.Verify(x => x.RevokeExpiredAsync(It.IsAny<DateTimeOffset>(), It.IsAny<CancellationToken>()), Times.Once());
			Assert.AreEqual(1, logger.Entries.Count(x => x.Level >= LogLevel.Warning && x.Error is NullReferenceException));
		}

		[TestMethod]
		[Timeout(30000, CooperativeCancellation = true)]
		public async Task Renewal_and_grant_never_call_allow_ip_concurrently()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			DateTimeOffset now = time.GetUtcNow();
			TaskCompletionSource gate = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
			int inFlight = 0;
			int maxInFlight = 0;
			HelperInventory inventory = new HelperInventory(new[]
			{
				new Helper("h1", "10.0.0.1", true, now, HelperStatus.Running, true),
				new Helper("h2", "10.0.0.2", true, now, HelperStatus.Running, true),
			}, 2, 0, false);
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).ReturnsAsync(inventory);
			provider.Setup(x => x.AllowIpAsync(It.IsAny<string>(), It.IsAny<string>(), It.IsAny<DateTimeOffset>(), It.IsAny<CancellationToken>())).Returns(async () =>
			{
				int current = Interlocked.Increment(ref inFlight);
				lock (gate)
				{
					maxInFlight = Math.Max(maxInFlight, current);
				}
				await gate.Task;
				Interlocked.Decrement(ref inFlight);
			});
			LeaseBook book = new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Sizer sizer = new Sizer(TestBroker.Options(Cores));
			Reconciler reconciler = new Reconciler(provider.Object, book, sizer, TestBroker.Options(Cores), time, new ListLogger());
			LeaseService service = new LeaseService(provider.Object, book, sizer, reconciler, TestBroker.Options(Cores), new byte[32], time, NullLogger<LeaseService>.Instance);
			book.ApplyInventory(inventory, now);
			book.ApplyRegistration("h1", Guid.NewGuid(), Cores, 7000, null, now);
			book.ApplyRegistration("h2", Guid.NewGuid(), Cores, 7000, null, now);
			Assert.IsTrue(book.TryClaim("h1", "alice", "shared", 2, now, out Lease lease));
			// Less than half the rule's life left, so the tick renews it.
			reconciler.TrackClientRule(lease, ClientCidr, now + TimeSpan.FromMinutes(30));

			Task tick = reconciler.TickAsync(now, CancellationToken.None);
			while (Volatile.Read(ref inFlight) == 0)
			{
				await Task.Delay(10);
			}
			Task<LeaseGrant?> grant = service.TryAssignAsync(new AssignContext("bob", 4, "shared", null, 2, null, IPAddress.Parse("203.0.113.9")), now, CancellationToken.None);
			await Task.WhenAny(grant, Task.Delay(500));
			gate.SetResult();
			await tick;
			Assert.IsNotNull(await grant);

			Assert.AreEqual(1, maxInFlight);
			provider.Verify(x => x.AllowIpAsync(It.IsAny<string>(), It.IsAny<string>(), It.IsAny<DateTimeOffset>(), It.IsAny<CancellationToken>()), Times.Exactly(2));
		}

		[TestMethod]
		public async Task Caller_cancellation_does_not_abort_the_tick()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			TaskCompletionSource<HelperInventory> gate = new TaskCompletionSource<HelperInventory>();
			TaskCompletionSource listing = new TaskCompletionSource();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).Returns<CancellationToken>(ct =>
			{
				listing.TrySetResult();
				return gate.Task.WaitAsync(ct);
			});
			Reconciler reconciler = new Reconciler(provider.Object, new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance), new Sizer(TestBroker.Options(Cores)),
				TestBroker.Options(Cores), time, new ListLogger());

			// A sweep caller that disconnects mid-tick.
			using CancellationTokenSource aborted = new CancellationTokenSource();
			Task first = reconciler.TickAsync(time.GetUtcNow(), aborted.Token);
			await listing.Task.WaitAsync(TimeSpan.FromSeconds(5));
			aborted.Cancel();
			await Assert.ThrowsExactlyAsync<TaskCanceledException>(() => first.WaitAsync(TimeSpan.FromSeconds(5)), "the caller stops waiting");
			gate.SetResult(new HelperInventory(Array.Empty<Helper>(), 0, 0, false));

			// The tick finishes on its own and the next one after the interval runs.
			for (int i = 0; i < 500 && reconciler.LastInventory == null; i++)
			{
				await Task.Delay(10);
			}
			Assert.IsNotNull(reconciler.LastInventory, "the provider work completed");
			time.Advance(Reconciler.TickInterval);
			await reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);
			provider.Verify(x => x.ListAsync(It.IsAny<CancellationToken>()), Times.Exactly(2), "the aborted tick does not block the next one");
		}

		[TestMethod]
		public async Task Concurrent_ticks_do_not_overlap()
		{
			ManualTimeProvider time = new ManualTimeProvider();
			TaskCompletionSource<HelperInventory> gate = new TaskCompletionSource<HelperInventory>();
			Mock<IHelperProvider> provider = new Mock<IHelperProvider>();
			provider.Setup(x => x.ListAsync(It.IsAny<CancellationToken>())).Returns(gate.Task);
			Reconciler reconciler = new Reconciler(provider.Object, new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance), new Sizer(TestBroker.Options(Cores)),
				TestBroker.Options(Cores), time, new ListLogger());

			Task first = reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);
			time.Advance(TimeSpan.FromSeconds(30));
			Task second = reconciler.TickAsync(time.GetUtcNow(), CancellationToken.None);
			await second.WaitAsync(TimeSpan.FromSeconds(5));
			gate.SetResult(new HelperInventory(Array.Empty<Helper>(), 0, 0, false));
			await first;

			provider.Verify(x => x.ListAsync(It.IsAny<CancellationToken>()), Times.Once());
		}
	}
}
