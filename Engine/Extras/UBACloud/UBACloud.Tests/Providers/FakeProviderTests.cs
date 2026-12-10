// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Providers;
using UBACloud.Providers.Fake;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Providers
{
	[TestClass]
	public class FakeProviderTests
	{
		readonly ManualTimeProvider _time = new ManualTimeProvider();

		FakeProvider CreateProvider() => new FakeProvider(_time) { BootDelay = TimeSpan.FromSeconds(30) };

		[TestMethod]
		public async Task SetTarget_then_advance_creates_starting_then_running_helpers()
		{
			FakeProvider provider = CreateProvider();

			await provider.SetTargetAsync(2, 1, CancellationToken.None);
			HelperInventory starting = await provider.ListAsync(CancellationToken.None);

			Assert.AreEqual(2, starting.SpotTarget);
			Assert.AreEqual(1, starting.OnDemandTarget);
			Assert.HasCount(3, starting.Helpers);
			Assert.AreEqual(2, starting.Helpers.Count(h => h.Spot));
			Assert.IsTrue(starting.Helpers.All(h => h.Status == HelperStatus.Starting && h.InGroup && h.Created == _time.GetUtcNow()));
			Assert.AreEqual(3, starting.Helpers.Select(h => h.InstanceId).Distinct().Count());

			_time.Advance(TimeSpan.FromSeconds(30));
			HelperInventory running = await provider.ListAsync(CancellationToken.None);

			Assert.HasCount(3, running.Helpers);
			Assert.IsTrue(running.Helpers.All(h => h.Status == HelperStatus.Running));
		}

		[TestMethod]
		public async Task Delete_shows_deleting_then_removes()
		{
			FakeProvider provider = CreateProvider();
			await provider.SetTargetAsync(2, 0, CancellationToken.None);
			string victim = (await provider.ListAsync(CancellationToken.None)).Helpers[0].InstanceId;

			await provider.DeleteAsync(victim, CancellationToken.None);
			HelperInventory deleting = await provider.ListAsync(CancellationToken.None);

			Assert.AreEqual(HelperStatus.Deleting, deleting.Helpers.Single(h => h.InstanceId == victim).Status);
			Assert.AreEqual(2, deleting.SpotTarget);

			HelperInventory removed = await provider.ListAsync(CancellationToken.None);

			Assert.IsFalse(removed.Helpers.Any(h => h.InstanceId == victim));
			Assert.HasCount(1, removed.Helpers);
			Assert.AreEqual(1, removed.SpotTarget);
		}

		[TestMethod]
		public async Task StockedOut_spot_members_stay_creating_without_instance()
		{
			FakeProvider provider = CreateProvider();
			provider.SpotStockedOut = true;

			await provider.SetTargetAsync(2, 1, CancellationToken.None);
			_time.Advance(TimeSpan.FromMinutes(5));
			HelperInventory inventory = await provider.ListAsync(CancellationToken.None);

			// Like a GCP MIG: members it cannot create stay listed as CREATING, with no instance, address or creation time.
			Assert.IsTrue(inventory.SpotStockoutSignal);
			Assert.AreEqual(2, inventory.SpotTarget);
			Helper[] spot = inventory.Helpers.Where(h => h.Spot).ToArray();
			Assert.HasCount(2, spot);
			Assert.IsTrue(spot.All(h => h.Status == HelperStatus.Starting && h.Created == DateTimeOffset.MinValue && h.PublicIp.Length == 0 && h.InGroup));
			Assert.AreEqual(HelperStatus.Running, inventory.Helpers.Single(h => !h.Spot).Status);
		}

		[TestMethod]
		public async Task Spot_fills_up_after_stockout_ends()
		{
			FakeProvider provider = CreateProvider();
			provider.SpotStockedOut = true;
			await provider.SetTargetAsync(2, 0, CancellationToken.None);
			_time.Advance(TimeSpan.FromMinutes(5));

			provider.SpotStockedOut = false;
			HelperInventory inventory = await provider.ListAsync(CancellationToken.None);

			Assert.IsFalse(inventory.SpotStockoutSignal);
			Assert.AreEqual(2, inventory.Helpers.Count(h => h.Spot));
			Assert.IsTrue(inventory.Helpers.All(h => h.Created == _time.GetUtcNow() && h.PublicIp.Length > 0 && h.Status == HelperStatus.Starting));

			_time.Advance(TimeSpan.FromSeconds(30));
			HelperInventory running = await provider.ListAsync(CancellationToken.None);
			Assert.IsTrue(running.Helpers.All(h => h.Status == HelperStatus.Running));
		}

		[TestMethod]
		public async Task Preempted_spot_is_recreated_under_same_name()
		{
			FakeProvider provider = CreateProvider();
			await provider.SetTargetAsync(1, 0, CancellationToken.None);
			_time.Advance(TimeSpan.FromMinutes(1));
			Helper before = (await provider.ListAsync(CancellationToken.None)).Helpers.Single();
			Assert.AreEqual(HelperStatus.Running, before.Status);

			provider.Preempt(before.InstanceId);
			HelperInventory recreating = await provider.ListAsync(CancellationToken.None);

			Assert.AreEqual(1, recreating.SpotTarget);
			Helper after = recreating.Helpers.Single();
			Assert.AreEqual(before.InstanceId, after.InstanceId);
			Assert.AreEqual(HelperStatus.Starting, after.Status);
			Assert.AreEqual(_time.GetUtcNow(), after.Created);

			_time.Advance(TimeSpan.FromSeconds(30));
			Assert.AreEqual(HelperStatus.Running, (await provider.ListAsync(CancellationToken.None)).Helpers.Single().Status);
		}

		[TestMethod]
		public async Task Static_helper_registers_and_is_never_deleted()
		{
			FakeProvider provider = new FakeProvider(_time) { StaticHelpers = true };

			string? instanceId = await provider.VerifyIdentityAsync("fake:h1", CancellationToken.None);
			await provider.SetTargetAsync(5, 5, CancellationToken.None);
			await provider.DeleteAsync("h1", CancellationToken.None);
			_time.Advance(TimeSpan.FromHours(1));
			await provider.ListAsync(CancellationToken.None);
			HelperInventory inventory = await provider.ListAsync(CancellationToken.None);

			Assert.AreEqual("h1", instanceId);
			Helper helper = inventory.Helpers.Single();
			Assert.AreEqual("h1", helper.InstanceId);
			Assert.AreEqual(HelperStatus.Running, helper.Status);
			Assert.IsTrue(helper.InGroup);
		}

		[TestMethod]
		public async Task Static_helper_registering_twice_is_listed_once()
		{
			FakeProvider provider = new FakeProvider(_time) { StaticHelpers = true };

			await provider.VerifyIdentityAsync("fake:h1", CancellationToken.None);
			await provider.VerifyIdentityAsync("fake:h1", CancellationToken.None);

			Assert.HasCount(1, (await provider.ListAsync(CancellationToken.None)).Helpers);
		}

		[TestMethod]
		[DataRow("h1")]
		[DataRow("fake:")]
		[DataRow("")]
		[DataRow("gcp:h1")]
		public async Task Identity_without_fake_prefix_is_refused(string token)
		{
			FakeProvider provider = CreateProvider();

			Assert.IsNull(await provider.VerifyIdentityAsync(token, CancellationToken.None));
		}

		[TestMethod]
		public async Task AllowIp_repeat_extends_single_rule_and_revoke_removes_expired()
		{
			FakeProvider provider = CreateProvider();
			DateTimeOffset now = _time.GetUtcNow();

			await provider.AllowIpAsync("h1", "203.0.113.5/32", now.AddHours(1), CancellationToken.None);
			await provider.AllowIpAsync("h2", "203.0.113.5/32", now.AddHours(2), CancellationToken.None);
			await provider.AllowIpAsync("h1", "203.0.113.6/32", now.AddMinutes(30), CancellationToken.None);

			Assert.HasCount(2, provider.Rules);
			Assert.AreEqual(now.AddHours(2), provider.Rules["203.0.113.5/32"]);

			await provider.RevokeExpiredAsync(now.AddMinutes(31), CancellationToken.None);

			Assert.HasCount(1, provider.Rules);
			Assert.IsTrue(provider.Rules.ContainsKey("203.0.113.5/32"));
		}

		[TestMethod]
		public async Task AllowIp_repeat_with_earlier_until_keeps_later_one()
		{
			FakeProvider provider = CreateProvider();
			DateTimeOffset now = _time.GetUtcNow();

			await provider.AllowIpAsync("h1", "203.0.113.5/32", now.AddHours(2), CancellationToken.None);
			await provider.AllowIpAsync("h1", "203.0.113.5/32", now.AddHours(1), CancellationToken.None);

			Assert.AreEqual(now.AddHours(2), provider.Rules["203.0.113.5/32"]);
		}

		[TestMethod]
		public async Task ThrowOnAllowIp_throws_and_adds_no_rule()
		{
			FakeProvider provider = CreateProvider();
			provider.ThrowOnAllowIp = true;

			await Assert.ThrowsExactlyAsync<InvalidOperationException>(
				() => provider.AllowIpAsync("h1", "203.0.113.5/32", _time.GetUtcNow().AddHours(1), CancellationToken.None));
			Assert.IsEmpty(provider.Rules);
		}

		[TestMethod]
		public async Task Calls_are_logged_with_timestamps()
		{
			FakeProvider provider = CreateProvider();

			await provider.SetTargetAsync(1, 0, CancellationToken.None);
			_time.Advance(TimeSpan.FromSeconds(10));
			await provider.ListAsync(CancellationToken.None);

			Assert.HasCount(2, provider.Calls);
			Assert.AreEqual(nameof(FakeProvider.SetTargetAsync), provider.Calls[0].Method);
			Assert.AreEqual(_time.GetUtcNow().AddSeconds(-10), provider.Calls[0].Time);
			Assert.AreEqual(nameof(FakeProvider.ListAsync), provider.Calls[1].Method);
			Assert.AreEqual(_time.GetUtcNow(), provider.Calls[1].Time);
		}
	}
}
