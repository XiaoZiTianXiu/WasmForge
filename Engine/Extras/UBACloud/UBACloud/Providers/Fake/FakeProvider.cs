// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UBACloud.Agent;

namespace UBACloud.Providers.Fake
{
	/// <summary>
	/// One recorded provider call.
	/// </summary>
	/// <param name="Time">Clock time of the call.</param>
	/// <param name="Method">Name of the <see cref="IHelperProvider"/> method.</param>
	/// <param name="Detail">Arguments or result, never a secret.</param>
	public record FakeCall(DateTimeOffset Time, string Method, string Detail);

	/// <summary>
	/// In-memory provider for <c>Cloud=fake</c>: a spot and an on-demand group, a firewall rule list and a call log.
	/// </summary>
	public sealed class FakeProvider : IHelperProvider
	{
		sealed class Instance
		{
			public required string InstanceId { get; init; }
			public required string PublicIp { get; init; }
			public required bool Spot { get; init; }
			public required DateTimeOffset Created { get; set; }
			public bool Static { get; init; }

			// A member the group cannot create during a spot stock-out: no instance, address or creation time yet.
			public bool Creating { get; set; }
			public bool Deleting { get; set; }
			public bool DeletingListed { get; set; }
		}

		readonly TimeProvider _timeProvider;
		readonly object _lock = new object();
		readonly List<Instance> _instances = new List<Instance>();
		readonly Dictionary<string, DateTimeOffset> _rules = new Dictionary<string, DateTimeOffset>(StringComparer.Ordinal);
		readonly List<FakeCall> _calls = new List<FakeCall>();
		int _spotTarget;
		int _onDemandTarget;
		int _nextInstance;

		/// <summary>
		/// Creates the provider.
		/// </summary>
		public FakeProvider(TimeProvider timeProvider)
		{
			_timeProvider = timeProvider;
		}

		/// <summary>
		/// Time from creation until a helper reports Running.
		/// </summary>
		public TimeSpan BootDelay { get; set; }

		/// <summary>
		/// Registered helpers join the inventory permanently and group targets are ignored.
		/// </summary>
		public bool StaticHelpers { get; init; }

		/// <summary>
		/// Raises the stock-out signal. Like a GCP MIG, new spot members stay listed as starting, with no address or creation time,
		/// until the stock-out ends.
		/// </summary>
		public bool SpotStockedOut { get; set; }

		/// <summary>
		/// Makes <see cref="AllowIpAsync"/> throw.
		/// </summary>
		public bool ThrowOnAllowIp { get; set; }

		/// <summary>
		/// Snapshot of the firewall rules by CIDR with their expiry.
		/// </summary>
		public IReadOnlyDictionary<string, DateTimeOffset> Rules
		{
			get
			{
				lock (_lock)
				{
					return new Dictionary<string, DateTimeOffset>(_rules, StringComparer.Ordinal);
				}
			}
		}

		/// <summary>
		/// Snapshot of every call in order.
		/// </summary>
		public IReadOnlyList<FakeCall> Calls
		{
			get
			{
				lock (_lock)
				{
					return _calls.ToArray();
				}
			}
		}

		/// <inheritdoc/>
		public Task<HelperInventory> ListAsync(CancellationToken ct)
		{
			lock (_lock)
			{
				DateTimeOffset now = Record(nameof(ListAsync), "");

				// A deleted instance is listed as Deleting exactly once, then leaves its group.
				foreach (Instance removed in _instances.Where(i => i.DeletingListed).ToArray())
				{
					_instances.Remove(removed);
					if (removed.Spot)
					{
						_spotTarget--;
					}
					else
					{
						_onDemandTarget--;
					}
				}
				Fill(now);

				List<Helper> helpers = new List<Helper>(_instances.Count);
				foreach (Instance instance in _instances)
				{
					instance.DeletingListed = instance.Deleting;
					helpers.Add(new Helper(instance.InstanceId, instance.Creating ? String.Empty : instance.PublicIp, instance.Spot,
						instance.Creating ? DateTimeOffset.MinValue : instance.Created, StatusOf(instance, now), true));
				}
				return Task.FromResult(new HelperInventory(helpers, _spotTarget, _onDemandTarget, SpotStockedOut));
			}
		}

		/// <inheritdoc/>
		public Task SetTargetAsync(int spot, int onDemand, CancellationToken ct)
		{
			lock (_lock)
			{
				DateTimeOffset now = Record(nameof(SetTargetAsync), $"spot={spot} onDemand={onDemand}");
				if (!StaticHelpers)
				{
					_spotTarget = spot;
					_onDemandTarget = onDemand;
					Fill(now);
				}
			}
			return Task.CompletedTask;
		}

		/// <inheritdoc/>
		public Task DeleteAsync(string instanceId, CancellationToken ct)
		{
			lock (_lock)
			{
				Record(nameof(DeleteAsync), instanceId);
				Instance? instance = _instances.Find(i => i.InstanceId == instanceId);
				if (instance != null && !instance.Static)
				{
					instance.Deleting = true;
				}
			}
			return Task.CompletedTask;
		}

		/// <summary>
		/// Preempts a helper. Like a GCP managed instance group, the group recreates it under the same name, with a new creation time.
		/// </summary>
		public void Preempt(string instanceId)
		{
			lock (_lock)
			{
				DateTimeOffset now = Record(nameof(Preempt), instanceId);
				Instance? instance = _instances.Find(i => i.InstanceId == instanceId);
				if (instance != null)
				{
					instance.Created = now;
				}
			}
		}

		/// <inheritdoc/>
		public Task<string?> VerifyIdentityAsync(string token, CancellationToken ct)
		{
			lock (_lock)
			{
				string? instanceId = token.StartsWith(InstanceMetadata.FakeIdentityPrefix, StringComparison.Ordinal) && token.Length > InstanceMetadata.FakeIdentityPrefix.Length
					? token.Substring(InstanceMetadata.FakeIdentityPrefix.Length)
					: null;
				DateTimeOffset now = Record(nameof(VerifyIdentityAsync), instanceId ?? "<refused>");

				if (instanceId != null && StaticHelpers && !_instances.Exists(i => i.InstanceId == instanceId))
				{
					_instances.Add(new Instance { InstanceId = instanceId, PublicIp = "127.0.0.1", Spot = false, Created = now, Static = true });
				}
				return Task.FromResult(instanceId);
			}
		}

		/// <inheritdoc/>
		public Task AllowIpAsync(string instanceId, string cidr, DateTimeOffset until, CancellationToken ct)
		{
			lock (_lock)
			{
				Record(nameof(AllowIpAsync), $"{instanceId} {cidr} until={until.ToUnixTimeSeconds()}");
				if (ThrowOnAllowIp)
				{
					throw new InvalidOperationException("FakeProvider.ThrowOnAllowIp is set");
				}
				if (!_rules.TryGetValue(cidr, out DateTimeOffset existing) || existing < until)
				{
					_rules[cidr] = until;
				}
			}
			return Task.CompletedTask;
		}

		/// <inheritdoc/>
		public Task RevokeExpiredAsync(DateTimeOffset now, CancellationToken ct)
		{
			lock (_lock)
			{
				Record(nameof(RevokeExpiredAsync), $"now={now.ToUnixTimeSeconds()}");
				foreach (KeyValuePair<string, DateTimeOffset> rule in _rules.Where(r => r.Value < now).ToArray())
				{
					_rules.Remove(rule.Key);
				}
			}
			return Task.CompletedTask;
		}

		DateTimeOffset Record(string method, string detail)
		{
			DateTimeOffset now = _timeProvider.GetUtcNow();
			_calls.Add(new FakeCall(now, method, detail));
			return now;
		}

		// Groups never scale in on their own; the broker only shrinks them through DeleteAsync.
		void Fill(DateTimeOffset now)
		{
			if (!SpotStockedOut)
			{
				foreach (Instance instance in _instances.Where(i => i.Creating))
				{
					instance.Creating = false;
					instance.Created = now;
				}
			}
			Grow(true, _spotTarget, now);
			Grow(false, _onDemandTarget, now);
		}

		void Grow(bool spot, int target, DateTimeOffset now)
		{
			for (int count = _instances.Count(i => i.Spot == spot && !i.Static); count < target; count++)
			{
				int n = ++_nextInstance;
				_instances.Add(new Instance
				{
					InstanceId = $"fake-{(spot ? "spot" : "od")}-{n}",
					PublicIp = $"10.0.{n / 256 % 256}.{n % 256}",
					Spot = spot,
					Created = now,
					Creating = spot && SpotStockedOut,
				});
			}
		}

		HelperStatus StatusOf(Instance instance, DateTimeOffset now)
		{
			if (instance.Deleting)
			{
				return HelperStatus.Deleting;
			}
			if (instance.Creating)
			{
				return HelperStatus.Starting;
			}
			return instance.Static || now >= instance.Created + BootDelay ? HelperStatus.Running : HelperStatus.Starting;
		}
	}
}
