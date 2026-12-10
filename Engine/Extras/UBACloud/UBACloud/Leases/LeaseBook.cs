// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using EpicGames.Horde;
using EpicGames.Horde.Agents.Leases;
using Microsoft.Extensions.Logging;
using UBACloud.Providers;

namespace UBACloud.Leases
{
	/// <summary>
	/// How helper compile caches are partitioned between developers.
	/// </summary>
	public enum CasPartition
	{
		/// <summary>
		/// One cache shared by every developer.
		/// </summary>
		Shared,

		/// <summary>
		/// One cache per token subject.
		/// </summary>
		User,
	}

	/// <summary>
	/// Broker-side state of a helper.
	/// </summary>
	public enum HelperState
	{
		/// <summary>
		/// Seen in the inventory, not yet heard from.
		/// </summary>
		Starting,

		/// <summary>
		/// Registered and free.
		/// </summary>
		Idle,

		/// <summary>
		/// Holding a lease.
		/// </summary>
		Leased,

		/// <summary>
		/// The cloud announced preemption.
		/// </summary>
		Preempted,

		/// <summary>
		/// No longer in the inventory.
		/// </summary>
		Gone,
	}

	/// <summary>
	/// State reported by a helper agent in a heartbeat.
	/// </summary>
	public enum AgentState
	{
		/// <summary>
		/// No lease attached.
		/// </summary>
		Idle,

		/// <summary>
		/// Running a lease.
		/// </summary>
		Leased,

		/// <summary>
		/// Shutting down at the broker's request.
		/// </summary>
		Retiring,

		/// <summary>
		/// The cloud announced preemption.
		/// </summary>
		Preempted,
	}

	/// <summary>
	/// One lease handed to UBT.
	/// </summary>
	public sealed record Lease(LeaseId Id, string InstanceId, string User, byte[] Nonce, byte[] Key, DateTimeOffset AttachBy, DateTimeOffset Created, string TenantHex)
	{
		/// <summary>
		/// True once a heartbeat reported this lease attached; a later heartbeat without a lease then ends it at once.
		/// </summary>
		public bool Attached { get; init; }
	}

	/// <summary>
	/// Snapshot of one helper as tracked by the broker: <c>Instance</c> is the provider's last listing, the other fields come from the agent and the leases.
	/// </summary>
	public sealed record HelperRecord(Helper Instance, DateTimeOffset FirstSeen, HelperState State = HelperState.Starting, Lease? Lease = null, DateTimeOffset? LastHeartbeat = null,
		Guid? BootId = null, int LeaseCount = 0, string? TenantHex = null, int ComputePort = 0, string? AdvertiseIp = null, bool Retiring = false, int Cores = 0)
	{
		/// <inheritdoc cref="Helper.InstanceId"/>
		public string InstanceId => Instance.InstanceId;

		/// <inheritdoc cref="Helper.PublicIp"/>
		public string PublicIp => Instance.PublicIp;

		/// <inheritdoc cref="Helper.Spot"/>
		public bool Spot => Instance.Spot;

		/// <summary>
		/// Creation time reported by the cloud, or <c>FirstSeen</c> while it is unknown: used raw, an unknown time would make the helper look worn out at once.
		/// </summary>
		public DateTimeOffset Created => CreatedKnown ? Instance.Created : FirstSeen;

		/// <summary>
		/// False while the cloud reports no creation time, e.g. for a group member that has no instance yet.
		/// </summary>
		public bool CreatedKnown => Instance.Created != DateTimeOffset.MinValue;

		/// <inheritdoc cref="Helper.Status"/>
		public HelperStatus Status => Instance.Status;

		/// <inheritdoc cref="Helper.InGroup"/>
		public bool InGroup => Instance.InGroup;

		/// <summary>
		/// True when the helper counts toward the group size.
		/// </summary>
		public bool IsAlive => Status != HelperStatus.Deleting && State != HelperState.Gone && !Retiring;

		/// <summary>
		/// "spot" or "on-demand", as the lease log lines name the helper's capacity.
		/// </summary>
		public string Capacity => Spot ? "spot" : "on-demand";
	}

	/// <summary>
	/// In-memory map of helpers and their leases. Every mutation runs under one lock, so concurrent assigns never claim the same helper.
	/// </summary>
	public sealed class LeaseBook
	{
		/// <summary>
		/// Time UBT has to attach after a lease is created.
		/// </summary>
		public static readonly TimeSpan AttachWindow = TimeSpan.FromMinutes(5);

		// Tenant of a lease rebuilt from a heartbeat; matches no real tenant, so a CasPartition=User book never reuses the helper.
		const string UnknownTenant = "";

		readonly object _lock = new object();
		readonly Dictionary<string, HelperRecord> _helpers = new Dictionary<string, HelperRecord>(StringComparer.Ordinal);
		readonly byte[] _signingKey;
		readonly CasPartition _casPartition;
		readonly ILogger _logger;

		/// <summary>
		/// Creates an empty book; the signing key derives each helper's agent secret. The logger gets one line per ended lease.
		/// </summary>
		public LeaseBook(ReadOnlySpan<byte> signingKey, CasPartition casPartition, ILogger<LeaseBook> logger)
		{
			_signingKey = signingKey.ToArray();
			_casPartition = casPartition;
			_logger = logger;
		}

		/// <summary>
		/// Current record of a helper, or null when unknown.
		/// </summary>
		public HelperRecord? Get(string instanceId)
		{
			lock (_lock)
			{
				return _helpers.GetValueOrDefault(instanceId);
			}
		}

		/// <summary>
		/// Records of every tracked helper, including those marked <see cref="HelperState.Gone"/>.
		/// </summary>
		public IReadOnlyList<HelperRecord> Snapshot()
		{
			lock (_lock)
			{
				return _helpers.Values.ToList();
			}
		}

		/// <summary>
		/// Merges a cloud inventory: new instances start as <see cref="HelperState.Starting"/>, cloud fields are refreshed,
		/// missing instances become <see cref="HelperState.Gone"/> and are dropped when still missing on the next call.
		/// An unknown creation time (<see cref="DateTimeOffset.MinValue"/>) reads as the time the helper was first seen (<see cref="HelperRecord.Created"/>).
		/// </summary>
		public void ApplyInventory(HelperInventory inventory, DateTimeOffset now)
		{
			lock (_lock)
			{
				HashSet<string> listed = new HashSet<string>(StringComparer.Ordinal);
				foreach (Helper helper in inventory.Helpers)
				{
					listed.Add(helper.InstanceId);
					HelperRecord record = _helpers.GetValueOrDefault(helper.InstanceId) ?? NewRecord(helper.InstanceId, now);
					if (record.State == HelperState.Gone)
					{
						record = record with { State = HelperState.Starting };
					}
					_helpers[helper.InstanceId] = record with { Instance = helper };
				}

				foreach (HelperRecord record in _helpers.Values.Where(x => !listed.Contains(x.InstanceId)).ToList())
				{
					if (record.State == HelperState.Gone)
					{
						_helpers.Remove(record.InstanceId);
					}
					else
					{
						_helpers[record.InstanceId] = record with { State = HelperState.Gone, Lease = null };
						LogEnded(record, _helpers[record.InstanceId], "gone");
					}
				}
			}
		}

		/// <summary>
		/// Records a verified registration: the helper is idle and running, and a new boot id drops any lease of the previous boot.
		/// Returns false for a helper marked <see cref="HelperState.Gone"/>.
		/// </summary>
		public bool ApplyRegistration(string instanceId, Guid bootId, int cores, int computePort, string? advertiseIp, DateTimeOffset now)
		{
			lock (_lock)
			{
				HelperRecord previous = _helpers.GetValueOrDefault(instanceId) ?? NewRecord(instanceId, now);
				if (previous.State == HelperState.Gone)
				{
					return false;
				}
				HelperRecord record = AdoptBoot(previous, bootId);
				if (record.State == HelperState.Starting)
				{
					record = record with { State = HelperState.Idle };
				}
				// A running agent proves the instance is up before the next inventory says so.
				if (record.Status == HelperStatus.Starting)
				{
					record = record with { Instance = record.Instance with { Status = HelperStatus.Running } };
				}
				_helpers[instanceId] = record with { Cores = cores, ComputePort = computePort, AdvertiseIp = advertiseIp };
				LogEnded(previous, record, "rebooted");
				return true;
			}
		}

		/// <summary>
		/// Applies an authenticated heartbeat. A leased helper reporting no lease drops it at once when a heartbeat already reported it
		/// attached, otherwise keeps it until <see cref="Lease.AttachBy"/>; a reported lease id other than the tracked one replaces it. Returns false for a helper marked <see cref="HelperState.Gone"/>.
		/// </summary>
		public bool ApplyHeartbeat(string instanceId, Guid bootId, AgentState state, LeaseId? leaseId, DateTimeOffset now)
		{
			lock (_lock)
			{
				HelperRecord previous = _helpers.GetValueOrDefault(instanceId) ?? NewRecord(instanceId, now, HelperStatus.Running);
				if (previous.State == HelperState.Gone)
				{
					return false;
				}
				HelperRecord record = AdoptBoot(previous, bootId) with { LastHeartbeat = now };
				// Why the lease would end below; a lease AdoptBoot already dropped ended with the previous boot.
				string reason = "rebooted";
				if (record.Lease != null)
				{
					reason = state == AgentState.Preempted ? "preempted" : leaseId != null ? "replaced" : record.Lease.Attached ? "released" : "expired";
				}

				if (state == AgentState.Preempted)
				{
					record = record with { State = HelperState.Preempted, Lease = null };
				}
				else if (record.State != HelperState.Preempted)
				{
					if (state == AgentState.Retiring)
					{
						record = record with { Retiring = true };
					}
					if (leaseId is LeaseId reported)
					{
						if (record.Lease?.Id != reported)
						{
							record = record with
							{
								State = HelperState.Leased,
								Lease = new Lease(reported, instanceId, String.Empty, Array.Empty<byte>(), Array.Empty<byte>(), now, now, UnknownTenant) { Attached = true },
								LeaseCount = record.LeaseCount + 1,
								TenantHex = UnknownTenant,
							};
						}
						else if (!record.Lease.Attached)
						{
							record = record with { Lease = record.Lease with { Attached = true } };
						}
					}
					// Before the attach is seen, an idle report may predate UBT's connection, so the lease waits for AttachBy.
					else if (record.Lease == null || record.Lease.Attached || now > record.Lease.AttachBy)
					{
						record = record with { State = HelperState.Idle, Lease = null };
					}
				}
				_helpers[instanceId] = record;
				LogEnded(previous, record, reason);
				return true;
			}
		}

		/// <summary>
		/// Claims an idle helper for <paramref name="user"/>. With <see cref="CasPartition.User"/> only a fresh helper or one last used by the same tenant is claimed.
		/// </summary>
		public bool TryClaim(string instanceId, string user, string tenantKey, byte protocol, DateTimeOffset now, out Lease lease)
		{
			lease = null!;
			string tenantHex = LeaseCrypto.TenantHexOf(tenantKey);
			lock (_lock)
			{
				if (!_helpers.TryGetValue(instanceId, out HelperRecord? record)
					|| record.State != HelperState.Idle || record.Retiring || record.Status != HelperStatus.Running || record.BootId is not Guid bootId)
				{
					return false;
				}
				if (_casPartition == CasPartition.User && record.TenantHex != null && record.TenantHex != tenantHex)
				{
					return false;
				}

				byte[] secret = LeaseCrypto.DeriveAgentSecret(_signingKey, instanceId, bootId);
				LeaseId leaseId = new LeaseId(new BinaryId(RandomNumberGenerator.GetBytes(BinaryId.NumBytes)));
				DateTimeOffset attachBy = now + AttachWindow;
				byte[] nonce = LeaseCrypto.MakeNonce(secret, leaseId, attachBy, LeaseCrypto.ClampProtocol(protocol), tenantKey);
				byte[] key = LeaseCrypto.DeriveKey(secret, nonce);
				CryptographicOperations.ZeroMemory(secret);

				lease = new Lease(leaseId, instanceId, user, nonce, key, attachBy, now, tenantHex);
				_helpers[instanceId] = record with { State = HelperState.Leased, Lease = lease, LeaseCount = record.LeaseCount + 1, TenantHex = tenantHex };
				return true;
			}
		}

		/// <summary>
		/// Returns a leased helper to idle when <paramref name="leaseId"/> is still its current lease. Logs no ended lease:
		/// it undoes a claim that was never handed out.
		/// </summary>
		public bool Release(string instanceId, LeaseId leaseId)
		{
			lock (_lock)
			{
				if (!_helpers.TryGetValue(instanceId, out HelperRecord? record) || record.Lease?.Id != leaseId)
				{
					return false;
				}
				_helpers[instanceId] = record with { State = HelperState.Idle, Lease = null };
				return true;
			}
		}

		/// <summary>
		/// Marks a helper the broker is deleting; it is no longer claimable or alive.
		/// </summary>
		public void MarkRetiring(string instanceId)
		{
			lock (_lock)
			{
				if (_helpers.TryGetValue(instanceId, out HelperRecord? record))
				{
					_helpers[instanceId] = record with { Retiring = true };
				}
			}
		}

		/// <summary>
		/// Number of leases currently held by <paramref name="user"/>.
		/// </summary>
		public int CountLeasedBy(string user)
		{
			lock (_lock)
			{
				return _helpers.Values.Count(x => x.State == HelperState.Leased && x.Lease?.User == user);
			}
		}

		// Never the nonce or key: the log is for the owner's view of who used the broker and when.
		void LogEnded(HelperRecord before, HelperRecord after, string reason)
		{
			if (before.Lease is Lease ended && after.Lease?.Id != ended.Id)
			{
				_logger.LogInformation("Lease ended ({Reason}) for {User}: {LeaseId} on {InstanceId} ({Capacity})", reason, ended.User, ended.Id, ended.InstanceId, before.Capacity);
			}
		}

		// A lease nonce is bound to the boot's agent secret, so a new boot cannot serve it. A new boot after preemption is the
		// instance the group recreated under the same name (GCP MIGs do), so it is no longer preempted.
		static HelperRecord AdoptBoot(HelperRecord record, Guid bootId)
		{
			if (record.BootId == bootId)
			{
				return record;
			}
			HelperRecord adopted = record with { BootId = bootId };
			return adopted.Lease == null && adopted.State != HelperState.Preempted ? adopted : adopted with { State = HelperState.Idle, Lease = null };
		}

		static HelperRecord NewRecord(string instanceId, DateTimeOffset now, HelperStatus status = HelperStatus.Starting)
			=> new HelperRecord(new Helper(instanceId, String.Empty, false, now, status, true), now);
	}
}
