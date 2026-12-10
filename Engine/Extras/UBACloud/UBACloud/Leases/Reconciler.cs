// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Agents.Leases;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;
using UBACloud.Commands;
using UBACloud.Providers;

namespace UBACloud.Leases
{
	/// <summary>
	/// Brings the cloud in line with demand. There are no timers: requests and the scheduled sweep call <see cref="TickAsync"/>,
	/// which runs at most once per <see cref="TickInterval"/> and never concurrently. Group targets are raised, or lowered only
	/// to the instances already present; helpers are removed one by one through <see cref="IHelperProvider.DeleteAsync"/>.
	/// </summary>
	public sealed class Reconciler : IDisposable
	{
		/// <summary>
		/// Lifetime of a client firewall rule; renewed while the client holds a lease.
		/// </summary>
		public static readonly TimeSpan RuleTtl = TimeSpan.FromHours(2);

		/// <summary>
		/// Minimum time between two ticks, which is also how long the inventory is cached.
		/// </summary>
		public static readonly TimeSpan TickInterval = TimeSpan.FromSeconds(10);

		/// <summary>
		/// Minimum time between two ticks run by the sweep route, which anyone may call; the platform scheduler calls it every 2 minutes.
		/// </summary>
		public static readonly TimeSpan SweepInterval = TimeSpan.FromSeconds(60);

		/// <summary>
		/// Time without a heartbeat after which a helper is deleted.
		/// </summary>
		public static readonly TimeSpan SilenceLimit = TimeSpan.FromMinutes(3);

		/// <summary>
		/// How long no helper is started after <see cref="UnregisteredLimit"/> helpers in a row were deleted without ever registering.
		/// </summary>
		public static readonly TimeSpan ScaleUpPause = TimeSpan.FromMinutes(10);

		/// <summary>
		/// Helpers in a row deleted without ever registering that pause scale-up for <see cref="ScaleUpPause"/>.
		/// </summary>
		public const int UnregisteredLimit = 3;

		// Renewing only in the second half of a rule's life keeps firewall writes rare.
		static readonly TimeSpan s_ruleRenewBefore = RuleTtl / 2;

		readonly IHelperProvider _provider;
		readonly LeaseBook _book;
		readonly Sizer _sizer;
		readonly BrokerOptions _options;
		readonly ILogger<Reconciler> _logger;
		readonly DateTimeOffset _brokerStart;
		readonly SemaphoreSlim _tickLock = new SemaphoreSlim(1, 1);

		// Ticks run on this token, not the caller's: a caller that disconnects must not abort a tick that already holds off the next ones.
		readonly CancellationTokenSource _stopping = new CancellationTokenSource();

		// Serializes every firewall write: concurrent writes to one rule fail, and Azure picks a new rule's priority from the current list.
		readonly SemaphoreSlim _firewallLock = new SemaphoreSlim(1, 1);

		readonly object _rulesLock = new object();
		readonly Dictionary<LeaseId, (string InstanceId, string Cidr)> _leaseRules = new Dictionary<LeaseId, (string, string)>();
		readonly Dictionary<string, DateTimeOffset> _ruleUntil = new Dictionary<string, DateTimeOffset>(StringComparer.Ordinal);

		// Last tick each helper was seen busy; only touched under _tickLock.
		readonly Dictionary<string, DateTimeOffset> _lastBusy = new Dictionary<string, DateTimeOffset>(StringComparer.Ordinal);

		// UTC ticks, 0 for never; read by status without the tick lock.
		long _lastTickTicks;

		// Start of the last tick run by the sweep route; only throttles that route.
		long _lastSweepTicks;

		// Helpers deleted in a row without ever registering, and the end of the scale-up pause they caused.
		readonly object _churnLock = new object();
		int _unregisteredDeletes;
		DateTimeOffset _scaleUpPausedUntil;

		/// <summary>
		/// Creates the reconciler; idle and silence clocks never start before this moment.
		/// </summary>
		public Reconciler(IHelperProvider provider, LeaseBook book, Sizer sizer, IOptions<BrokerOptions> options, TimeProvider timeProvider, ILogger<Reconciler> logger)
		{
			_provider = provider;
			_book = book;
			_sizer = sizer;
			_options = options.Value;
			_logger = logger;
			_brokerStart = timeProvider.GetUtcNow();
		}

		/// <summary>
		/// Inventory listed by the last successful refresh.
		/// </summary>
		public HelperInventory? LastInventory { get; private set; }

		/// <summary>
		/// Sizing of the last tick that had an inventory.
		/// </summary>
		public SizeResult? LastSize { get; private set; }

		/// <summary>
		/// Start of the last tick that ran, whatever triggered it.
		/// </summary>
		public DateTimeOffset? LastTickAt => FromTicks(Volatile.Read(ref _lastTickTicks));

		/// <summary>
		/// Notes a successful helper registration: helpers can register, so a scale-up pause ends and the count toward the next starts over.
		/// </summary>
		public void RecordRegistration()
		{
			lock (_churnLock)
			{
				_unregisteredDeletes = 0;
				_scaleUpPausedUntil = DateTimeOffset.MinValue;
			}
		}

		/// <summary>
		/// Runs a tick for the sweep route, unless the last sweep tick started less than <see cref="SweepInterval"/> ago.
		/// </summary>
		public async Task SweepAsync(DateTimeOffset now, CancellationToken ct)
		{
			if (FromTicks(Volatile.Read(ref _lastSweepTicks)) is DateTimeOffset last && now - last < SweepInterval)
			{
				return;
			}
			if (await TickAsync(now, ct))
			{
				Volatile.Write(ref _lastSweepTicks, now.UtcTicks);
			}
		}

		/// <summary>
		/// Opens the helper firewall to <paramref name="cidr"/> for a new lease and tracks the rule like <see cref="TrackClientRule"/>.
		/// A tracked rule with at least half its life left is reused without a provider call. Provider failures propagate.
		/// </summary>
		public Task OpenClientRuleAsync(Lease lease, string cidr, DateTimeOffset now, CancellationToken ct)
			=> UnderFirewallLockAsync(async () =>
			{
				DateTimeOffset until;
				lock (_rulesLock)
				{
					_ruleUntil.TryGetValue(cidr, out until);
				}
				if (until - now < s_ruleRenewBefore)
				{
					until = now + RuleTtl;
					await _provider.AllowIpAsync(lease.InstanceId, cidr, until, ct);
				}
				TrackClientRule(lease, cidr, until);
			}, ct);

		/// <summary>
		/// Records the client rule opened for a lease, so ticks renew it until the lease ends.
		/// </summary>
		public void TrackClientRule(Lease lease, string cidr, DateTimeOffset until)
		{
			lock (_rulesLock)
			{
				_leaseRules[lease.Id] = (lease.InstanceId, cidr);
				if (!_ruleUntil.TryGetValue(cidr, out DateTimeOffset existing) || existing < until)
				{
					_ruleUntil[cidr] = until;
				}
			}
		}

		/// <summary>
		/// Runs one reconcile pass, unless one is running or the last started less than <see cref="TickInterval"/> ago;
		/// returns whether this call started one. Provider failures are logged and the pass continues.
		/// <paramref name="ct"/> only stops the wait: the pass itself runs until done or until the reconciler is disposed.
		/// </summary>
		public async Task<bool> TickAsync(DateTimeOffset now, CancellationToken ct)
		{
			if (!await _tickLock.WaitAsync(0, ct))
			{
				return false;
			}
			if (LastTickAt is DateTimeOffset last && now - last < TickInterval)
			{
				_tickLock.Release();
				return false;
			}
			Volatile.Write(ref _lastTickTicks, now.UtcTicks);
			await RunTickAsync(now, _stopping.Token).WaitAsync(ct);
			return true;
		}

		/// <summary>
		/// Cancels a running tick; the host disposes the reconciler when it stops.
		/// </summary>
		public void Dispose() => _stopping.Cancel();

		// Holds the tick lock taken by TickAsync and releases it when done.
		async Task RunTickAsync(DateTimeOffset now, CancellationToken ct)
		{
			try
			{
				HelperInventory? inventory = await TryAsync("list helpers", () => _provider.ListAsync(ct), ct);
				if (inventory != null)
				{
					LastInventory = inventory;
					// A failure here must not skip rule renewal and expiry below.
					await TryAsync("size and retire helpers", () => ReconcileAsync(inventory, now, ct), ct);
				}

				// A lease rebuilt from a heartbeat after a restart has a rule the broker cannot renew, since its client address is unknown;
				// keep every rule until it ends, but only for MaxLifetime after broker start, so a stale lease cannot keep rules open forever.
				bool allRulesTracked = await RenewRulesAsync(now, ct);
				if (allRulesTracked || now - _brokerStart >= TimeSpan.FromHours(_options.Limits.MaxLifetimeHours))
				{
					await TryAsync("revoke expired rules", () => UnderFirewallLockAsync(() => _provider.RevokeExpiredAsync(now, ct), ct), ct);
				}
			}
			finally
			{
				_tickLock.Release();
			}
		}

		async Task ReconcileAsync(HelperInventory inventory, DateTimeOffset now, CancellationToken ct)
		{
			_book.ApplyInventory(inventory, now);
			IReadOnlyList<HelperRecord> records = _book.Snapshot();
			SizeResult size = _sizer.Size(records.Where(x => x.InGroup).ToList(), inventory.SpotStockoutSignal, now);
			LastSize = size;

			await SetTargetsAsync(inventory, records, size, now, ct);
			HashSet<string> forced = MarkForRetirement(records, size, now);
			await DeleteRetiringAsync(forced, now, ct);
		}

		async Task SetTargetsAsync(HelperInventory inventory, IReadOnlyList<HelperRecord> records, SizeResult size, DateTimeOffset now, CancellationToken ct)
		{
			bool paused;
			lock (_churnLock)
			{
				paused = now < _scaleUpPausedUntil;
			}
			// A target below the instances present would let the group pick a victim, possibly a busy one. While scale-up is paused the
			// targets follow the instances present, which also cancels members the group has not created yet.
			int presentSpot = CountPresent(records, true);
			int presentOnDemand = CountPresent(records, false);
			int spot = paused ? presentSpot : Math.Max(size.SpotTarget, presentSpot);
			int onDemand = paused ? presentOnDemand : Math.Max(size.OnDemandTarget, presentOnDemand);
			if (spot != inventory.SpotTarget || onDemand != inventory.OnDemandTarget)
			{
				await TryAsync("set group targets", () => _provider.SetTargetAsync(spot, onDemand, ct), ct);
			}
		}

		static int CountPresent(IReadOnlyList<HelperRecord> records, bool spot)
			=> records.Count(x => x.InGroup && x.Spot == spot && x.State != HelperState.Gone && x.Status != HelperStatus.Deleting);

		// Marks helpers due for retirement; returns those to delete even while leased (untracked or silent).
		HashSet<string> MarkForRetirement(IReadOnlyList<HelperRecord> records, SizeResult size, DateTimeOffset now)
		{
			HashSet<string> forced = new HashSet<string>(StringComparer.Ordinal);
			foreach (string stale in _lastBusy.Keys.Where(id => !records.Any(x => x.InstanceId == id)).ToList())
			{
				_lastBusy.Remove(stale);
			}

			TimeSpan warm = TimeSpan.FromMinutes(_options.Limits.WarmMinutes);
			foreach (HelperRecord record in records.Where(x => x.State != HelperState.Gone && x.Status != HelperStatus.Deleting))
			{
				if (record.State != HelperState.Idle)
				{
					_lastBusy[record.InstanceId] = now;
				}

				DateTimeOffset clockStart = Max(record.Created, record.FirstSeen, _brokerStart);
				bool untracked = !record.InGroup;
				bool silent = now - Max(clockStart, record.LastHeartbeat ?? DateTimeOffset.MinValue) >= SilenceLimit;
				bool worn = record.LeaseCount >= _options.Limits.MaxLeasesPerHelper || now - record.Created >= TimeSpan.FromHours(_options.Limits.MaxLifetimeHours);
				bool idleTooLong = record.State == HelperState.Idle && now - Max(clockStart, _lastBusy.GetValueOrDefault(record.InstanceId, DateTimeOffset.MinValue)) >= warm;

				if (untracked || silent)
				{
					forced.Add(record.InstanceId);
				}
				if (untracked || silent || worn || idleTooLong)
				{
					_book.MarkRetiring(record.InstanceId);
				}
			}

			// A helper another tenant used cannot serve a waiting tenant; free its slot now rather than after the idle timeout.
			if (_options.CasPartition == CasPartition.User && size.WaitingSessions > 0)
			{
				HelperRecord? other = _book.Snapshot()
					.Where(x => x.IsAlive && x.InGroup && x.State == HelperState.Idle && x.TenantHex != null && !size.WaitingTenants.Contains(x.TenantHex))
					.OrderBy(x => x.Created)
					.ThenBy(x => x.InstanceId, StringComparer.Ordinal)
					.FirstOrDefault();
				if (other != null)
				{
					_book.MarkRetiring(other.InstanceId);
				}
			}
			return forced;
		}

		async Task DeleteRetiringAsync(HashSet<string> forced, DateTimeOffset now, CancellationToken ct)
		{
			IEnumerable<HelperRecord> due = _book.Snapshot()
				.Where(x => x.State != HelperState.Gone && x.Status != HelperStatus.Deleting)
				.Where(x => forced.Contains(x.InstanceId) || (x.Retiring && x.State != HelperState.Leased))
				.OrderBy(x => x.Spot)
				.ThenBy(x => x.Created)
				.ThenBy(x => x.InstanceId, StringComparer.Ordinal);
			foreach (HelperRecord record in due)
			{
				bool deleted = await TryAsync($"delete {record.InstanceId}", () => _provider.DeleteAsync(record.InstanceId, ct), ct);
				// A running group member that never registered points at a broken image. A member without an instance (stock-out) never booted.
				if (deleted && forced.Contains(record.InstanceId) && record.InGroup && record.BootId == null && record.Status == HelperStatus.Running)
				{
					RecordUnregisteredDelete(now);
				}
			}
		}

		// Without a pause, a broken image makes the broker replace each silent helper as soon as it deletes it, as long as demand lasts.
		void RecordUnregisteredDelete(DateTimeOffset now)
		{
			lock (_churnLock)
			{
				if (++_unregisteredDeletes < UnregisteredLimit)
				{
					return;
				}
				_unregisteredDeletes = 0;
				_scaleUpPausedUntil = now + ScaleUpPause;
			}
			_logger.LogWarning("Helpers are not registering: {Count} in a row were deleted without ever registering, so no helper is started for {PauseMinutes} minutes. Check the helper image and the helper's serial log.",
				UnregisteredLimit, ScaleUpPause.TotalMinutes);
		}

		// Renews the rules of live leases in the second half of their life; returns false when a live lease has no tracked rule.
		async Task<bool> RenewRulesAsync(DateTimeOffset now, CancellationToken ct)
		{
			HashSet<LeaseId> live = _book.Snapshot().Where(x => x.Lease != null).Select(x => x.Lease!.Id).ToHashSet();
			List<(string InstanceId, string Cidr)> due = new List<(string, string)>();
			bool allTracked;
			lock (_rulesLock)
			{
				allTracked = live.All(_leaseRules.ContainsKey);
				foreach (LeaseId ended in _leaseRules.Keys.Where(x => !live.Contains(x)).ToList())
				{
					_leaseRules.Remove(ended);
				}
				HashSet<string> held = _leaseRules.Values.Select(x => x.Cidr).ToHashSet(StringComparer.Ordinal);
				foreach (string unused in _ruleUntil.Keys.Where(x => !held.Contains(x)).ToList())
				{
					_ruleUntil.Remove(unused);
				}
				foreach (IGrouping<string, (string InstanceId, string Cidr)> rule in _leaseRules.Values.GroupBy(x => x.Cidr, StringComparer.Ordinal))
				{
					if (_ruleUntil[rule.Key] - now < s_ruleRenewBefore)
					{
						due.Add(rule.First());
					}
				}
			}

			foreach ((string instanceId, string cidr) in due)
			{
				DateTimeOffset until = now + RuleTtl;
				if (await TryAsync($"renew rule for {cidr}", () => UnderFirewallLockAsync(() => _provider.AllowIpAsync(instanceId, cidr, until, ct), ct), ct))
				{
					lock (_rulesLock)
					{
						if (_ruleUntil.ContainsKey(cidr))
						{
							_ruleUntil[cidr] = until;
						}
					}
				}
			}
			return allTracked;
		}

		async Task UnderFirewallLockAsync(Func<Task> call, CancellationToken ct)
		{
			await _firewallLock.WaitAsync(ct);
			try
			{
				await call();
			}
			finally
			{
				_firewallLock.Release();
			}
		}

		async Task<T?> TryAsync<T>(string action, Func<Task<T>> call, CancellationToken ct) where T : class
		{
			try
			{
				return await call();
			}
			catch (Exception ex) when (!(ex is OperationCanceledException && ct.IsCancellationRequested))
			{
				_logger.LogWarning(ex, "Reconcile: {Action} failed", action);
				return null;
			}
		}

		async Task<bool> TryAsync(string action, Func<Task> call, CancellationToken ct)
		{
			try
			{
				await call();
				return true;
			}
			catch (Exception ex) when (!(ex is OperationCanceledException && ct.IsCancellationRequested))
			{
				_logger.LogWarning(ex, "Reconcile: {Action} failed", action);
				return false;
			}
		}

		static DateTimeOffset Max(params DateTimeOffset[] values) => values.Max();

		static DateTimeOffset? FromTicks(long utcTicks) => utcTicks == 0 ? null : new DateTimeOffset(utcTicks, TimeSpan.Zero);
	}
}
