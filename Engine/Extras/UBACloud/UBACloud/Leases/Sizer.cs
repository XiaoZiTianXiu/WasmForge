// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Extensions.Options;
using UBACloud.Commands;
using UBACloud.Providers;

namespace UBACloud.Leases
{
	/// <summary>
	/// Group targets for one reconcile tick.
	/// </summary>
	/// <param name="SpotTarget">Target size of the spot group.</param>
	/// <param name="OnDemandTarget">Target size of the on-demand group.</param>
	/// <param name="Desired">Leased helpers plus those needed for extra demand, capped at the maximum but never below the leased count.</param>
	/// <param name="DemandCores">Extra cores wanted beyond the leased helpers: the larger of summed resource needs (each user's capped at the user's helper limit) and waiting sessions times cores per helper, capped at the install's cores.</param>
	/// <param name="WaitingSessions">Distinct sessions refused within the waiting window.</param>
	/// <param name="OnDemandFallback">True while spot has been stocked out longer than the fallback delay.</param>
	/// <param name="WaitingTenants">Tenant hex of every waiting session.</param>
	public sealed record SizeResult(int SpotTarget, int OnDemandTarget, int Desired, int DemandCores, int WaitingSessions, bool OnDemandFallback, IReadOnlySet<string> WaitingTenants);

	/// <summary>
	/// Tracks demand and turns it into group targets. Targets never fall below alive helpers; reductions happen only by deleting a specific instance.
	/// </summary>
	public sealed class Sizer
	{
		/// <summary>
		/// How long a session's last resource-needs value counts.
		/// </summary>
		public static readonly TimeSpan ResourceNeedsTtl = TimeSpan.FromMinutes(2);

		/// <summary>
		/// How long a refused session counts as waiting.
		/// </summary>
		public static readonly TimeSpan WaitingWindow = TimeSpan.FromSeconds(30);

		/// <summary>
		/// Spot stock-out duration after which the shortfall moves to on-demand.
		/// </summary>
		public static readonly TimeSpan StockoutFallbackDelay = TimeSpan.FromSeconds(90);

		/// <summary>
		/// Sessions per user whose resource needs count; a newer session evicts the oldest.
		/// </summary>
		public const int MaxSessionsPerUser = 16;

		readonly object _lock = new object();
		readonly BrokerOptions _options;
		readonly Dictionary<(string User, string SessionId), (int Cores, int MaxHelpers, DateTimeOffset At)> _resourceNeeds = new Dictionary<(string, string), (int, int, DateTimeOffset)>();
		readonly Dictionary<(string User, string RequestId), DateTimeOffset> _waiting = new Dictionary<(string, string), DateTimeOffset>();
		DateTimeOffset? _stockoutSince;

		/// <summary>
		/// Creates a sizer with no recorded demand.
		/// </summary>
		public Sizer(IOptions<BrokerOptions> options)
		{
			_options = options.Value;
		}

		/// <summary>
		/// Records the latest cores a user's session needs. Values of one user's sessions are summed and capped at
		/// <paramref name="maxHelpers"/> helpers, the user's limit; the users' totals are summed.
		/// </summary>
		public void RecordResourceNeeds(string user, int maxHelpers, string sessionId, int cores, DateTimeOffset now)
		{
			lock (_lock)
			{
				_resourceNeeds[(user, sessionId)] = (Math.Max(cores, 0), maxHelpers, now);
				foreach ((string, string) evicted in _resourceNeeds.Where(x => x.Key.User == user).OrderByDescending(x => x.Value.At).Skip(MaxSessionsPerUser).Select(x => x.Key).ToList())
				{
					_resourceNeeds.Remove(evicted);
				}
			}
		}

		/// <summary>
		/// Records that a session (user and request id) got no helper.
		/// </summary>
		public void Record503(string user, string requestId, DateTimeOffset now)
		{
			lock (_lock)
			{
				_waiting[(user, requestId)] = now;
			}
		}

		/// <summary>
		/// Computes group targets from recorded demand and the tracked helpers. Call once per reconcile tick: it also advances the stock-out clock.
		/// </summary>
		public SizeResult Size(IReadOnlyList<HelperRecord> helpers, bool spotStockoutSignal, DateTimeOffset now)
		{
			lock (_lock)
			{
				Prune(_resourceNeeds, x => now - x.At > ResourceNeedsTtl);
				Prune(_waiting, at => now - at > WaitingWindow);

				HashSet<string> waitingTenants = _waiting.Keys
					.Select(x => LeaseCrypto.TenantHexOf(LeaseCrypto.TenantKeyOf(_options.CasPartition, x.User)))
					.ToHashSet(StringComparer.Ordinal);

				int cph = Math.Max(_options.Limits.CoresPerHelper, 1);
				// Summed in long and clamped to the install's cores, so no client value can overflow or wrap the targets.
				long needs = _resourceNeeds
					.GroupBy(x => x.Key.User, StringComparer.Ordinal)
					.Sum(user => Math.Min(user.Sum(x => (long)x.Value.Cores), (long)user.MaxBy(x => x.Value.At).Value.MaxHelpers * cph));
				int demandCores = (int)Math.Min(Math.Max(needs, (long)_waiting.Count * cph), (long)_options.Limits.MaxHelpers * cph);
				int leased = helpers.Count(x => x.State == HelperState.Leased);
				int desired = Math.Max(Math.Min(_options.Limits.MaxHelpers, leased + (demandCores + cph - 1) / cph), leased);

				// An idle helper another tenant last used cannot serve the waiting tenants, so it must not hide demand.
				int unavailable = _options.CasPartition == CasPartition.User
					? helpers.Count(x => x.IsAlive && x.State == HelperState.Idle && x.TenantHex != null && !waitingTenants.Contains(x.TenantHex))
					: 0;
				int total = Math.Max(Math.Min(desired + unavailable, _options.Limits.MaxHelpers), leased);

				int aliveSpot = helpers.Count(x => x.IsAlive && x.Spot);
				int aliveOnDemand = helpers.Count(x => x.IsAlive && !x.Spot);

				if (spotStockoutSignal || _options.ForceSpotStockout)
				{
					_stockoutSince ??= now;
				}
				else
				{
					_stockoutSince = null;
				}
				bool fallback = _stockoutSince != null && now - _stockoutSince.Value > StockoutFallbackDelay;

				// A stocked-out GCP MIG lists the spot members it cannot create as starting, so in fallback only running spot covers demand.
				int runningSpot = helpers.Count(x => x.IsAlive && x.Spot && x.Status == HelperStatus.Running);
				int spot = fallback ? aliveSpot : Math.Max(aliveSpot, total - aliveOnDemand);
				int onDemand = fallback ? Math.Max(aliveOnDemand, total - runningSpot) : aliveOnDemand;
				return new SizeResult(spot, onDemand, desired, demandCores, _waiting.Count, fallback, waitingTenants);
			}
		}

		static void Prune<TKey, TValue>(Dictionary<TKey, TValue> entries, Func<TValue, bool> expired) where TKey : notnull
		{
			foreach (KeyValuePair<TKey, TValue> entry in entries.Where(x => expired(x.Value)).ToList())
			{
				entries.Remove(entry.Key);
			}
		}
	}
}
