// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Leases
{
	[TestClass]
	public class SizerTests
	{
		const int Cores = 8;

		readonly ManualTimeProvider _time = new ManualTimeProvider();

		static HelperRecord Record(string id, bool spot = true, HelperState state = HelperState.Idle, HelperStatus status = HelperStatus.Running, bool retiring = false, string? tenantHex = null)
			=> new HelperRecord(new Helper(id, "203.0.113.1", spot, DateTimeOffset.UnixEpoch, status, true), DateTimeOffset.UnixEpoch, state, BootId: Guid.NewGuid(), TenantHex: tenantHex, ComputePort: 7000, Retiring: retiring, Cores: Cores);

		static Sizer NewSizer(int maxHelpers = 10, CasPartition partition = CasPartition.Shared, bool forceStockout = false)
			=> new Sizer(TestBroker.Options(Cores, partition, maxHelpers, forceSpotStockout: forceStockout));

		static readonly HelperRecord[] s_none = Array.Empty<HelperRecord>();

		[TestMethod]
		public void Demand_raises_spot_target()
		{
			Sizer sizer = NewSizer();
			Assert.AreEqual(0, sizer.Size(s_none, false, _time.GetUtcNow()).SpotTarget);

			sizer.RecordResourceNeeds("alice", 10, "s1", 24, _time.GetUtcNow());
			SizeResult result = sizer.Size(s_none, false, _time.GetUtcNow());
			Assert.AreEqual(3, result.SpotTarget);
			Assert.AreEqual(0, result.OnDemandTarget);

			Sizer waiting = NewSizer();
			waiting.Record503("alice", "r1", _time.GetUtcNow());
			waiting.Record503("alice", "r1", _time.GetUtcNow());
			waiting.Record503("bob", "r1", _time.GetUtcNow());
			Assert.AreEqual(2, waiting.Size(s_none, false, _time.GetUtcNow()).SpotTarget);
			_time.Advance(TimeSpan.FromSeconds(31));
			Assert.AreEqual(0, waiting.Size(s_none, false, _time.GetUtcNow()).SpotTarget);
		}

		[TestMethod]
		public void Stockout_over_90s_moves_shortfall_to_on_demand()
		{
			Sizer sizer = NewSizer();
			HelperRecord[] helpers = { Record("s1") };
			sizer.RecordResourceNeeds("alice", 10, "s1", 24, _time.GetUtcNow());

			SizeResult first = sizer.Size(helpers, true, _time.GetUtcNow());
			Assert.AreEqual(3, first.SpotTarget);
			Assert.AreEqual(0, first.OnDemandTarget);

			_time.Advance(TimeSpan.FromSeconds(91));
			SizeResult flipped = sizer.Size(helpers, true, _time.GetUtcNow());
			Assert.AreEqual(1, flipped.SpotTarget);
			Assert.AreEqual(2, flipped.OnDemandTarget);
			Assert.IsTrue(flipped.OnDemandFallback);
		}

		[TestMethod]
		public void Stockout_fallback_ignores_starting_spot_members()
		{
			// A stocked-out GCP MIG lists the spot members it cannot create as CREATING, forever.
			Sizer sizer = NewSizer();
			HelperRecord[] creating = Enumerable.Range(1, 4).Select(i => Record($"s{i}", state: HelperState.Starting, status: HelperStatus.Starting)).ToArray();
			DateTimeOffset start = _time.GetUtcNow();

			SizeResult result = null!;
			foreach (int seconds in new[] { 0, 50, 100 })
			{
				DateTimeOffset now = start + TimeSpan.FromSeconds(seconds);
				sizer.Record503("alice", "r1", now);
				sizer.Record503("bob", "r1", now);
				result = sizer.Size(creating, true, now);
			}

			Assert.IsTrue(result.OnDemandFallback);
			Assert.AreEqual(4, result.SpotTarget);
			Assert.AreEqual(2, result.OnDemandTarget);
		}

		[TestMethod]
		public void Forced_stockout_setting_acts_like_the_cloud_signal()
		{
			Sizer sizer = NewSizer(forceStockout: true);
			sizer.RecordResourceNeeds("alice", 10, "s1", 16, _time.GetUtcNow());
			sizer.Size(s_none, false, _time.GetUtcNow());
			_time.Advance(TimeSpan.FromSeconds(91));
			SizeResult result = sizer.Size(s_none, false, _time.GetUtcNow());
			Assert.AreEqual(0, result.SpotTarget);
			Assert.AreEqual(2, result.OnDemandTarget);
		}

		[TestMethod]
		public void Stockout_under_90s_does_not_flip()
		{
			Sizer sizer = NewSizer();
			sizer.RecordResourceNeeds("alice", 10, "s1", 16, _time.GetUtcNow());
			DateTimeOffset start = _time.GetUtcNow();

			sizer.Size(s_none, true, start);
			Assert.AreEqual(0, sizer.Size(s_none, true, start + TimeSpan.FromSeconds(90)).OnDemandTarget);

			sizer.Size(s_none, false, start + TimeSpan.FromSeconds(95));
			sizer.Size(s_none, true, start + TimeSpan.FromSeconds(100));
			SizeResult result = sizer.Size(s_none, true, start + TimeSpan.FromSeconds(115));
			Assert.AreEqual(2, result.SpotTarget);
			Assert.AreEqual(0, result.OnDemandTarget);
			Assert.IsFalse(result.OnDemandFallback);
		}

		[TestMethod]
		public void Recovery_stops_raising_on_demand()
		{
			Sizer sizer = NewSizer();
			sizer.RecordResourceNeeds("alice", 10, "s1", 24, _time.GetUtcNow());
			HelperRecord[] helpers = { Record("s1"), Record("d1", spot: false), Record("d2", spot: false) };
			sizer.Size(helpers, true, _time.GetUtcNow());
			_time.Advance(TimeSpan.FromSeconds(91));
			Assert.AreEqual(2, sizer.Size(helpers, true, _time.GetUtcNow()).OnDemandTarget);

			sizer.RecordResourceNeeds("alice", 10, "s1", 40, _time.GetUtcNow());
			SizeResult recovered = sizer.Size(helpers, false, _time.GetUtcNow());
			Assert.AreEqual(2, recovered.OnDemandTarget);
			Assert.AreEqual(3, recovered.SpotTarget);
			Assert.IsFalse(recovered.OnDemandFallback);
		}

		[TestMethod]
		public void Resource_needs_from_two_sessions_are_summed()
		{
			Sizer sizer = NewSizer();
			DateTimeOffset start = _time.GetUtcNow();
			sizer.RecordResourceNeeds("alice", 10, "s1", 16, start);
			sizer.RecordResourceNeeds("alice", 10, "s2", 8, start);
			Assert.AreEqual(3, sizer.Size(s_none, false, start).SpotTarget);
			Assert.AreEqual(24, sizer.Size(s_none, false, start).DemandCores);

			sizer.RecordResourceNeeds("alice", 10, "s1", 8, start + TimeSpan.FromSeconds(60));
			Assert.AreEqual(2, sizer.Size(s_none, false, start + TimeSpan.FromSeconds(60)).SpotTarget);

			Assert.AreEqual(1, sizer.Size(s_none, false, start + TimeSpan.FromSeconds(121)).SpotTarget);
			Assert.AreEqual(0, sizer.Size(s_none, false, start + TimeSpan.FromSeconds(181)).SpotTarget);
		}

		[TestMethod]
		public void User_partition_other_tenants_idle_helper_not_available()
		{
			HelperRecord[] helpers = { Record("h1", tenantHex: LeaseCrypto.TenantHexOf("alice")) };

			Sizer user = NewSizer(partition: CasPartition.User);
			user.Record503("bob", "r1", _time.GetUtcNow());
			SizeResult result = user.Size(helpers, false, _time.GetUtcNow());
			Assert.AreEqual(2, result.SpotTarget);
			CollectionAssert.AreEquivalent(new[] { LeaseCrypto.TenantHexOf("bob") }, result.WaitingTenants.ToArray());

			Sizer sameTenant = NewSizer(partition: CasPartition.User);
			sameTenant.Record503("alice", "r1", _time.GetUtcNow());
			Assert.AreEqual(1, sameTenant.Size(helpers, false, _time.GetUtcNow()).SpotTarget);

			Sizer fresh = NewSizer(partition: CasPartition.User);
			fresh.Record503("bob", "r1", _time.GetUtcNow());
			Assert.AreEqual(1, fresh.Size(new[] { Record("h2") }, false, _time.GetUtcNow()).SpotTarget);

			Sizer shared = NewSizer();
			shared.Record503("bob", "r1", _time.GetUtcNow());
			Assert.AreEqual(1, shared.Size(helpers, false, _time.GetUtcNow()).SpotTarget);
		}

		[TestMethod]
		public void Deleting_and_retiring_not_counted_alive()
		{
			Sizer sizer = NewSizer();
			HelperRecord[] helpers =
			{
				Record("s1"),
				Record("s2", status: HelperStatus.Starting, state: HelperState.Starting),
				Record("s3", status: HelperStatus.Deleting),
				Record("s4", retiring: true),
				Record("s5", state: HelperState.Gone),
				Record("d1", spot: false, status: HelperStatus.Deleting),
			};
			SizeResult result = sizer.Size(helpers, false, _time.GetUtcNow());
			Assert.AreEqual(2, result.SpotTarget);
			Assert.AreEqual(0, result.OnDemandTarget);
		}

		[TestMethod]
		public void Waiting_503_sessions_add_helpers_beyond_leased()
		{
			HelperRecord[] leased = Enumerable.Range(0, 3).Select(i => Record($"s{i}", state: HelperState.Leased)).ToArray();

			Sizer sizer = NewSizer(maxHelpers: 10);
			sizer.Record503("alice", "r1", _time.GetUtcNow());
			sizer.Record503("bob", "r1", _time.GetUtcNow());
			SizeResult result = sizer.Size(leased, false, _time.GetUtcNow());
			Assert.AreEqual(5, result.Desired);
			Assert.AreEqual(5, result.SpotTarget);

			Sizer capped = NewSizer(maxHelpers: 4);
			capped.Record503("alice", "r1", _time.GetUtcNow());
			capped.Record503("bob", "r1", _time.GetUtcNow());
			Assert.AreEqual(4, capped.Size(leased, false, _time.GetUtcNow()).SpotTarget);
		}

		[TestMethod]
		public void Resource_needs_add_to_leased()
		{
			HelperRecord[] helpers = { Record("s0", state: HelperState.Leased), Record("s1", state: HelperState.Leased) };
			Sizer sizer = NewSizer();
			sizer.RecordResourceNeeds("alice", 10, "s1", 12, _time.GetUtcNow());
			SizeResult result = sizer.Size(helpers, false, _time.GetUtcNow());
			Assert.AreEqual(4, result.Desired);
			Assert.AreEqual(4, result.SpotTarget);
		}

		[TestMethod]
		public void Huge_resource_needs_are_clamped_not_thrown()
		{
			Sizer sizer = NewSizer(maxHelpers: 10);
			sizer.RecordResourceNeeds("alice", 10, "s1", Int32.MaxValue, _time.GetUtcNow());
			sizer.RecordResourceNeeds("alice", 10, "s2", Int32.MaxValue, _time.GetUtcNow());

			SizeResult result = sizer.Size(s_none, false, _time.GetUtcNow());

			Assert.AreEqual(10, result.Desired);
			Assert.AreEqual(10, result.SpotTarget);
			Assert.AreEqual(10 * Cores, result.DemandCores);
		}

		[TestMethod]
		public void Single_max_resource_needs_does_not_wrap_to_zero()
		{
			Sizer sizer = NewSizer(maxHelpers: 8);
			sizer.RecordResourceNeeds("alice", 10, "s1", Int32.MaxValue, _time.GetUtcNow());
			sizer.Record503("alice", "r1", _time.GetUtcNow());
			sizer.Record503("bob", "r1", _time.GetUtcNow());

			SizeResult result = sizer.Size(s_none, false, _time.GetUtcNow());

			Assert.AreEqual(8, result.Desired);
			Assert.AreEqual(8, result.SpotTarget);
		}

		[TestMethod]
		public void Resource_needs_of_one_user_are_capped_at_that_users_max()
		{
			Sizer sizer = NewSizer(maxHelpers: 8);
			for (int i = 0; i < 8; i++)
			{
				sizer.RecordResourceNeeds("u", 0, $"s{i}", 32, _time.GetUtcNow());
			}
			Assert.AreEqual(0, sizer.Size(s_none, false, _time.GetUtcNow()).Desired);

			Sizer two = NewSizer(maxHelpers: 8);
			two.RecordResourceNeeds("u", 1, "s1", 32, _time.GetUtcNow());
			two.RecordResourceNeeds("u", 1, "s2", 32, _time.GetUtcNow());
			two.RecordResourceNeeds("v", 2, "s1", 32, _time.GetUtcNow());
			SizeResult result = two.Size(s_none, false, _time.GetUtcNow());
			Assert.AreEqual(3 * Cores, result.DemandCores);
			Assert.AreEqual(3, result.Desired);
		}

		[TestMethod]
		public void Resource_needs_keep_the_newest_16_sessions_per_user()
		{
			Sizer sizer = NewSizer(maxHelpers: 100);
			DateTimeOffset start = _time.GetUtcNow();
			sizer.RecordResourceNeeds("u", 100, "old", 80, start);
			for (int i = 1; i <= 16; i++)
			{
				sizer.RecordResourceNeeds("u", 100, $"s{i}", 1, start + TimeSpan.FromSeconds(i));
			}
			sizer.RecordResourceNeeds("v", 100, "s1", 1, start + TimeSpan.FromSeconds(17));

			Assert.AreEqual(17, sizer.Size(s_none, false, start + TimeSpan.FromSeconds(17)).DemandCores);
		}

		[TestMethod]
		public void Target_never_below_alive_or_above_max()
		{
			Sizer capped = NewSizer(maxHelpers: 4);
			capped.RecordResourceNeeds("alice", 10, "s1", 1000, _time.GetUtcNow());
			SizeResult result = capped.Size(new[] { Record("d1", spot: false) }, false, _time.GetUtcNow());
			Assert.AreEqual(3, result.SpotTarget);
			Assert.AreEqual(1, result.OnDemandTarget);

			Sizer idle = NewSizer(maxHelpers: 4);
			HelperRecord[] many = Enumerable.Range(0, 6).Select(i => Record($"s{i}")).ToArray();
			Assert.AreEqual(6, idle.Size(many, false, _time.GetUtcNow()).SpotTarget);

			HelperRecord[] leased = Enumerable.Range(0, 5).Select(i => Record($"s{i}", state: HelperState.Leased)).ToArray();
			Assert.AreEqual(5, idle.Size(leased, false, _time.GetUtcNow()).Desired);
		}
	}
}
