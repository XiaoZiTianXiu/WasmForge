// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde;
using EpicGames.Horde.Agents.Leases;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Leases
{
	[TestClass]
	public class LeaseBookTests
	{
		static readonly byte[] s_signingKey = Convert.FromHexString("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");

		readonly ManualTimeProvider _time = new ManualTimeProvider();

		static Helper RunningHelper(string id, bool spot = true)
			=> new Helper(id, "203.0.113.1", spot, new DateTimeOffset(2025, 12, 31, 0, 0, 0, TimeSpan.Zero), HelperStatus.Running, true);

		static HelperInventory Inventory(params Helper[] helpers) => new HelperInventory(helpers, 0, 0, false);

		static LeaseId NewLeaseId() => new LeaseId(new BinaryId(System.Security.Cryptography.RandomNumberGenerator.GetBytes(BinaryId.NumBytes)));

		LeaseBook IdleBook(CasPartition partition, params string[] ids)
		{
			LeaseBook book = new LeaseBook(s_signingKey, partition, NullLogger<LeaseBook>.Instance);
			book.ApplyInventory(Inventory(ids.Select(id => RunningHelper(id)).ToArray()), _time.GetUtcNow());
			foreach (string id in ids)
			{
				Assert.IsTrue(book.ApplyHeartbeat(id, Guid.NewGuid(), AgentState.Idle, null, _time.GetUtcNow()));
			}
			return book;
		}

		[TestMethod]
		public void Parallel_claims_never_double_assign()
		{
			LeaseBook book = IdleBook(CasPartition.Shared, "h1", "h2", "h3");
			string[] ids = { "h1", "h2", "h3" };
			const int Threads = 200;
			Lease?[] results = new Lease?[Threads];
			using Barrier start = new Barrier(Threads);

			Thread[] threads = Enumerable.Range(0, Threads).Select(i => new Thread(() =>
			{
				start.SignalAndWait();
				foreach (string id in ids)
				{
					if (book.TryClaim(id, $"user{i}", "shared", 2, _time.GetUtcNow(), out Lease lease))
					{
						results[i] = lease;
						return;
					}
				}
			})).ToArray();
			foreach (Thread thread in threads)
			{
				thread.Start();
			}
			foreach (Thread thread in threads)
			{
				thread.Join();
			}

			Lease[] granted = results.Where(x => x != null).Select(x => x!).ToArray();
			Assert.HasCount(3, granted);
			Assert.HasCount(3, granted.Select(x => x.InstanceId).Distinct().ToArray());
			Assert.HasCount(3, granted.Select(x => x.Id).Distinct().ToArray());
			foreach (Lease lease in granted)
			{
				HelperRecord record = book.Get(lease.InstanceId)!;
				Assert.AreEqual(HelperState.Leased, record.State);
				Assert.AreEqual(lease.Id, record.Lease!.Id);
				Assert.AreEqual(1, record.LeaseCount);
			}
		}

		[TestMethod]
		public void Claimed_nonce_parses_with_agent_secret()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.User, NullLogger<LeaseBook>.Instance);
			Guid bootId = Guid.NewGuid();
			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());

			Assert.IsTrue(book.TryClaim("h1", "alice", "alice", 7, _time.GetUtcNow(), out Lease lease));

			byte[] secret = LeaseCrypto.DeriveAgentSecret(s_signingKey, "h1", bootId);
			Assert.IsTrue(LeaseCrypto.TryParseNonce(secret, lease.Nonce, lease.AttachBy, out LeaseId parsedId, out byte protocol, out string tenantHex));
			Assert.AreEqual(lease.Id, parsedId);
			Assert.AreEqual((byte)2, protocol);
			Assert.AreEqual(LeaseCrypto.TenantHexOf("alice"), tenantHex);
			Assert.AreEqual(tenantHex, lease.TenantHex);
			CollectionAssert.AreEqual(LeaseCrypto.DeriveKey(secret, lease.Nonce), lease.Key);
			Assert.AreEqual(_time.GetUtcNow() + TimeSpan.FromMinutes(5), lease.AttachBy);
			Assert.AreEqual("alice", lease.User);
		}

		[TestMethod]
		public void Heartbeats_rebuild_idle_and_leased_after_restart()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			book.ApplyInventory(Inventory(RunningHelper("h1"), RunningHelper("h2")), _time.GetUtcNow());
			LeaseId running = NewLeaseId();

			Assert.IsTrue(book.ApplyHeartbeat("h1", Guid.NewGuid(), AgentState.Idle, null, _time.GetUtcNow()));
			Assert.IsTrue(book.ApplyHeartbeat("h2", Guid.NewGuid(), AgentState.Leased, running, _time.GetUtcNow()));
			Assert.IsTrue(book.ApplyHeartbeat("h3", Guid.NewGuid(), AgentState.Idle, null, _time.GetUtcNow()));

			Assert.AreEqual(HelperState.Idle, book.Get("h1")!.State);
			Assert.AreEqual(HelperState.Leased, book.Get("h2")!.State);
			Assert.AreEqual(running, book.Get("h2")!.Lease!.Id);
			Assert.AreEqual(HelperState.Idle, book.Get("h3")!.State);
			Assert.IsFalse(book.TryClaim("h2", "bob", "shared", 2, _time.GetUtcNow(), out _));
			Assert.IsTrue(book.TryClaim("h1", "bob", "shared", 2, _time.GetUtcNow(), out _));
		}

		[TestMethod]
		public void Idle_heartbeat_before_attach_keeps_lease_until_attach_by()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Guid bootId = Guid.NewGuid();
			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());
			Assert.IsTrue(book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out Lease lease));

			_time.Advance(TimeSpan.FromMinutes(5));
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());
			Assert.AreEqual(lease.Id, book.Get("h1")!.Lease?.Id);

			_time.Advance(TimeSpan.FromSeconds(1));
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());
			Assert.AreEqual(HelperState.Idle, book.Get("h1")!.State);
			Assert.IsNull(book.Get("h1")!.Lease);
		}

		[TestMethod]
		public void Idle_heartbeat_after_attach_seen_releases_immediately()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Guid bootId = Guid.NewGuid();
			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());
			Assert.IsTrue(book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out Lease lease));

			_time.Advance(TimeSpan.FromSeconds(1));
			book.ApplyHeartbeat("h1", bootId, AgentState.Leased, lease.Id, _time.GetUtcNow());
			Assert.AreEqual(HelperState.Leased, book.Get("h1")!.State);

			_time.Advance(TimeSpan.FromSeconds(1));
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());
			Assert.AreEqual(HelperState.Idle, book.Get("h1")!.State);
			Assert.IsNull(book.Get("h1")!.Lease);
			Assert.IsTrue(book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out _));
		}

		[TestMethod]
		public void Idle_heartbeat_after_rebuilt_lease_releases_immediately()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Guid bootId = Guid.NewGuid();
			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			book.ApplyHeartbeat("h1", bootId, AgentState.Leased, NewLeaseId(), _time.GetUtcNow());

			_time.Advance(TimeSpan.FromSeconds(1));
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());
			Assert.AreEqual(HelperState.Idle, book.Get("h1")!.State);
			Assert.IsNull(book.Get("h1")!.Lease);
		}

		[TestMethod]
		public void Heartbeat_with_lease_id_after_attach_by_keeps_lease_and_different_id_wins()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Guid bootId = Guid.NewGuid();
			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			book.ApplyHeartbeat("h1", bootId, AgentState.Idle, null, _time.GetUtcNow());
			book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out Lease lease);

			_time.Advance(TimeSpan.FromMinutes(10));
			book.ApplyHeartbeat("h1", bootId, AgentState.Leased, lease.Id, _time.GetUtcNow());
			Assert.AreEqual(lease.Id, book.Get("h1")!.Lease?.Id);

			LeaseId other = NewLeaseId();
			book.ApplyHeartbeat("h1", bootId, AgentState.Leased, other, _time.GetUtcNow());
			Assert.AreEqual(HelperState.Leased, book.Get("h1")!.State);
			Assert.AreEqual(other, book.Get("h1")!.Lease?.Id);
		}

		[TestMethod]
		public void Registration_sets_idle_and_new_boot_drops_lease()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			Guid firstBoot = Guid.NewGuid();
			Assert.IsTrue(book.ApplyRegistration("h1", firstBoot, 16, 7000, "10.0.0.5", _time.GetUtcNow()));

			HelperRecord record = book.Get("h1")!;
			Assert.AreEqual(HelperState.Idle, record.State);
			Assert.AreEqual(firstBoot, record.BootId);
			Assert.AreEqual(16, record.Cores);
			Assert.AreEqual(7000, record.ComputePort);
			Assert.AreEqual("10.0.0.5", record.AdvertiseIp);

			Assert.IsTrue(book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out _));
			book.ApplyRegistration("h1", Guid.NewGuid(), 16, 7000, null, _time.GetUtcNow());
			Assert.AreEqual(HelperState.Idle, book.Get("h1")!.State);
			Assert.IsNull(book.Get("h1")!.Lease);
		}

		[TestMethod]
		public void Missing_from_inventory_becomes_gone()
		{
			LeaseBook book = IdleBook(CasPartition.Shared, "h1", "h2");
			book.TryClaim("h2", "alice", "shared", 2, _time.GetUtcNow(), out _);

			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			HelperRecord gone = book.Get("h2")!;
			Assert.AreEqual(HelperState.Gone, gone.State);
			Assert.IsNull(gone.Lease);
			Assert.IsFalse(gone.IsAlive);
			Assert.IsFalse(book.ApplyHeartbeat("h2", gone.BootId!.Value, AgentState.Idle, null, _time.GetUtcNow()));
			Assert.AreEqual(0, book.CountLeasedBy("alice"));
			Assert.HasCount(2, book.Snapshot());

			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			Assert.IsNull(book.Get("h2"));
			Assert.AreEqual("h1", book.Snapshot().Single().InstanceId);
		}

		[TestMethod]
		public void Inventory_adds_starting_and_sets_first_seen()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			DateTimeOffset first = _time.GetUtcNow();
			book.ApplyInventory(Inventory(RunningHelper("h1") with { Status = HelperStatus.Starting }), first);
			_time.Advance(TimeSpan.FromSeconds(30));
			book.ApplyInventory(Inventory(RunningHelper("h1") with { PublicIp = "203.0.113.9" }), _time.GetUtcNow());

			HelperRecord record = book.Get("h1")!;
			Assert.AreEqual(HelperState.Starting, record.State);
			Assert.AreEqual(HelperStatus.Running, record.Status);
			Assert.AreEqual(first, record.FirstSeen);
			Assert.AreEqual(RunningHelper("h1") with { PublicIp = "203.0.113.9" }, record.Instance);
			Assert.AreEqual("203.0.113.9", record.PublicIp);
			Assert.IsTrue(record.IsAlive);
			Assert.IsFalse(book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out _));
		}

		[TestMethod]
		public void Unknown_creation_time_is_stored_as_first_seen()
		{
			LeaseBook book = new LeaseBook(s_signingKey, CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Helper unknown = RunningHelper("h1") with { Created = DateTimeOffset.MinValue, Status = HelperStatus.Starting };
			DateTimeOffset first = _time.GetUtcNow();
			book.ApplyInventory(Inventory(unknown), first);
			_time.Advance(TimeSpan.FromSeconds(30));
			book.ApplyInventory(Inventory(unknown), _time.GetUtcNow());
			Assert.AreEqual(first, book.Get("h1")!.Created);

			book.ApplyInventory(Inventory(RunningHelper("h1")), _time.GetUtcNow());
			Assert.AreEqual(RunningHelper("h1").Created, book.Get("h1")!.Created);
		}

		[TestMethod]
		public void Preempted_helper_recreated_with_same_name_becomes_claimable()
		{
			LeaseBook book = IdleBook(CasPartition.Shared, "h1", "h2");
			Assert.IsTrue(book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out _));
			foreach (string id in new[] { "h1", "h2" })
			{
				Assert.IsTrue(book.ApplyHeartbeat(id, book.Get(id)!.BootId!.Value, AgentState.Preempted, null, _time.GetUtcNow()));
				Assert.AreEqual(HelperState.Preempted, book.Get(id)!.State);
			}

			// h1's new boot registers; h2's new boot only heartbeats, as after a broker restart.
			Guid h1Boot = Guid.NewGuid();
			Assert.IsTrue(book.ApplyRegistration("h1", h1Boot, 16, 7000, null, _time.GetUtcNow()));
			Assert.IsTrue(book.ApplyHeartbeat("h1", h1Boot, AgentState.Idle, null, _time.GetUtcNow()));
			Assert.IsTrue(book.ApplyHeartbeat("h2", Guid.NewGuid(), AgentState.Idle, null, _time.GetUtcNow()));

			foreach (string id in new[] { "h1", "h2" })
			{
				Assert.AreEqual(HelperState.Idle, book.Get(id)!.State, id);
				Assert.IsTrue(book.TryClaim(id, "bob", "shared", 2, _time.GetUtcNow(), out _), id);
			}
		}

		[TestMethod]
		public void Different_tenant_never_claims_used_helper()
		{
			LeaseBook book = IdleBook(CasPartition.User, "h1", "h2");
			Assert.IsTrue(book.TryClaim("h1", "alice", "alice", 2, _time.GetUtcNow(), out Lease lease));
			Assert.IsTrue(book.Release("h1", lease.Id));
			Assert.AreEqual(LeaseCrypto.TenantHexOf("alice"), book.Get("h1")!.TenantHex);

			Assert.IsFalse(book.TryClaim("h1", "bob", "bob", 2, _time.GetUtcNow(), out _));
			Assert.IsTrue(book.TryClaim("h2", "bob", "bob", 2, _time.GetUtcNow(), out _));
			Assert.IsTrue(book.TryClaim("h1", "alice", "alice", 2, _time.GetUtcNow(), out _));
		}

		[TestMethod]
		public void Shared_partition_reuses_helper_across_users()
		{
			LeaseBook book = IdleBook(CasPartition.Shared, "h1");
			Assert.IsTrue(book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out Lease lease));
			Assert.IsTrue(book.Release("h1", lease.Id));
			Assert.IsTrue(book.TryClaim("h1", "bob", "shared", 2, _time.GetUtcNow(), out _));
			Assert.AreEqual(2, book.Get("h1")!.LeaseCount);
		}

		[TestMethod]
		public void Release_with_stale_lease_id_is_ignored()
		{
			LeaseBook book = IdleBook(CasPartition.Shared, "h1");
			book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out _);
			Assert.IsFalse(book.Release("h1", NewLeaseId()));
			Assert.AreEqual(HelperState.Leased, book.Get("h1")!.State);
		}

		[TestMethod]
		public void CountLeasedBy_counts_only_that_user()
		{
			LeaseBook book = IdleBook(CasPartition.Shared, "h1", "h2", "h3");
			book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out _);
			book.TryClaim("h2", "alice", "shared", 2, _time.GetUtcNow(), out _);
			book.TryClaim("h3", "bob", "shared", 2, _time.GetUtcNow(), out _);
			Assert.AreEqual(2, book.CountLeasedBy("alice"));
			Assert.AreEqual(1, book.CountLeasedBy("bob"));
		}

		[TestMethod]
		public void Preempted_retiring_and_deleting_helpers_are_not_claimable()
		{
			LeaseBook book = IdleBook(CasPartition.Shared, "h1", "h2", "h3", "h4");
			book.TryClaim("h1", "alice", "shared", 2, _time.GetUtcNow(), out _);
			book.ApplyHeartbeat("h1", book.Get("h1")!.BootId!.Value, AgentState.Preempted, null, _time.GetUtcNow());
			Assert.AreEqual(HelperState.Preempted, book.Get("h1")!.State);
			Assert.IsNull(book.Get("h1")!.Lease);

			book.MarkRetiring("h2");
			Assert.IsTrue(book.Get("h2")!.Retiring);
			Assert.IsFalse(book.Get("h2")!.IsAlive);

			book.ApplyHeartbeat("h3", book.Get("h3")!.BootId!.Value, AgentState.Retiring, null, _time.GetUtcNow());
			book.ApplyInventory(Inventory(RunningHelper("h1"), RunningHelper("h2"), RunningHelper("h3"), RunningHelper("h4") with { Status = HelperStatus.Deleting }), _time.GetUtcNow());

			Assert.IsFalse(book.TryClaim("h1", "bob", "shared", 2, _time.GetUtcNow(), out _));
			Assert.IsFalse(book.TryClaim("h2", "bob", "shared", 2, _time.GetUtcNow(), out _));
			Assert.IsFalse(book.TryClaim("h3", "bob", "shared", 2, _time.GetUtcNow(), out _));
			Assert.IsFalse(book.TryClaim("h4", "bob", "shared", 2, _time.GetUtcNow(), out _));
			Assert.IsFalse(book.TryClaim("missing", "bob", "shared", 2, _time.GetUtcNow(), out _));
		}
	}
}
