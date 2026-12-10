// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using EpicGames.Horde.Agents.Leases;
using EpicGames.Horde.Common;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;
using UBACloud.Commands;
using UBACloud.Providers;

namespace UBACloud.Leases
{
	/// <summary>
	/// One assign request as seen by the lease logic.
	/// </summary>
	public sealed record AssignContext(string User, int MaxHelpers, string TenantKey, string? RequestId, int Protocol, Condition? Condition, IPAddress ClientIp);

	/// <summary>
	/// A granted lease.
	/// </summary>
	public sealed record LeaseGrant(Lease Lease, IReadOnlyList<string> Properties)
	{
		/// <summary>
		/// Address UBT connects to.
		/// </summary>
		public string Ip { get; init; } = String.Empty;

		/// <summary>
		/// Port UBT connects to.
		/// </summary>
		public int Port { get; init; }
	}

	/// <summary>
	/// Assigns helpers to requests and handles agent registration, heartbeats and preemption notices.
	/// </summary>
	public sealed class LeaseService
	{
		/// <summary>
		/// Port of the helper's setup channel outside the fake cloud.
		/// </summary>
		public const int ComputePort = 7000;

		/// <summary>
		/// Seconds between agent heartbeats, returned on registration.
		/// </summary>
		public const int HeartbeatSeconds = 15;

		/// <summary>
		/// A registration with a new boot id is refused while the previous boot heartbeated this recently (unless it reported preemption),
		/// and, for this long after broker start, for instances older than this.
		/// </summary>
		public static readonly TimeSpan BootFreshness = TimeSpan.FromMinutes(3);

		/// <summary>
		/// Allowed difference between agent and broker clocks.
		/// </summary>
		public static readonly TimeSpan MaxClockSkew = TimeSpan.FromMinutes(5);


		readonly IHelperProvider _provider;
		readonly LeaseBook _book;
		readonly Sizer _sizer;
		readonly Reconciler _reconciler;
		readonly BrokerOptions _options;
		readonly bool _fakeCloud;
		readonly byte[] _signingKey;
		readonly ILogger<LeaseService> _logger;
		readonly DateTimeOffset _brokerStart;
		readonly object _claimLock = new object();

		/// <summary>
		/// Creates the service; the registration window for old instances starts now.
		/// </summary>
		public LeaseService(IHelperProvider provider, LeaseBook book, Sizer sizer, Reconciler reconciler, IOptions<BrokerOptions> options, ReadOnlySpan<byte> signingKey, TimeProvider timeProvider, ILogger<LeaseService> logger)
		{
			_provider = provider;
			_book = book;
			_sizer = sizer;
			_reconciler = reconciler;
			_options = options.Value;
			_fakeCloud = _options.Cloud == "fake";
			_signingKey = signingKey.ToArray();
			_logger = logger;
			_brokerStart = timeProvider.GetUtcNow();
		}

		/// <summary>
		/// Leases an idle helper matching the request's condition (spot first, oldest first) and opens the helper firewall
		/// to the client address. Returns null when the user is at its cap, no helper matches, or the firewall call fails.
		/// </summary>
		public async Task<LeaseGrant?> TryAssignAsync(AssignContext ctx, DateTimeOffset now, CancellationToken ct)
		{
			byte protocol = LeaseCrypto.ClampProtocol(ctx.Protocol);
			IReadOnlyList<HelperRecord> candidates = _book.Snapshot()
				.Where(x => x.State == HelperState.Idle && !x.Retiring && x.Status == HelperStatus.Running && (_fakeCloud || x.PublicIp.Length > 0))
				.OrderBy(x => x.Spot ? 0 : 1)
				.ThenBy(x => x.Created)
				.ToList();

			Lease? lease = null;
			HelperRecord? helper = null;
			lock (_claimLock)
			{
				if (_book.CountLeasedBy(ctx.User) >= ctx.MaxHelpers)
				{
					return null;
				}
				foreach (HelperRecord candidate in candidates)
				{
					if (Matches(ctx.Condition, PropertiesOf(candidate)) && _book.TryClaim(candidate.InstanceId, ctx.User, ctx.TenantKey, protocol, now, out Lease claimed))
					{
						lease = claimed;
						helper = candidate;
						break;
					}
				}
			}

			if (lease == null || helper == null)
			{
				// A condition no helper of this install can satisfy must not scale the groups.
				if (Matches(ctx.Condition, PropertiesOf(_options.Limits.CoresPerHelper, String.Empty)))
				{
					_sizer.Record503(ctx.User, ctx.RequestId ?? String.Empty, now);
				}
				await _reconciler.TickAsync(now, ct);
				return null;
			}

			try
			{
				await _reconciler.OpenClientRuleAsync(lease, ClientCidr(ctx.ClientIp), now, ct);
			}
			catch (Exception ex)
			{
				_book.Release(lease.InstanceId, lease.Id);
				if (ex is OperationCanceledException)
				{
					throw;
				}
				_logger.LogWarning(ex, "Opening the firewall of {InstanceId} for a client failed; lease {LeaseId} released", lease.InstanceId, lease.Id);
				return null;
			}

			HelperRecord leased = _book.Get(lease.InstanceId) ?? helper;
			_logger.LogInformation("Lease granted to {User} from {ClientIp}: {LeaseId} on {InstanceId} ({Capacity})", lease.User, ctx.ClientIp, lease.Id, lease.InstanceId, leased.Capacity);
			(string ip, int port) = AddressOf(leased);
			return new LeaseGrant(lease, PropertiesOf(leased.Cores, ip)) { Ip = ip, Port = port };
		}

		/// <summary>
		/// Verifies a helper's identity document and returns its agent secret, or null when the document is invalid,
		/// the helper is gone or not in the provider inventory, or a new boot id arrives too early (see <see cref="BootFreshness"/>).
		/// </summary>
		public async Task<RegisterResponse?> RegisterAsync(RegisterRequest request, DateTimeOffset now, CancellationToken ct)
		{
			if (request.BootId == Guid.Empty)
			{
				return null;
			}
			string? instanceId;
			try
			{
				instanceId = await _provider.VerifyIdentityAsync(request.IdentityToken, ct);
			}
			catch (Exception ex) when (ex is not OperationCanceledException)
			{
				// A key fetch or inventory call failed; the agent retries, so this is a refusal, not a server error.
				_logger.LogWarning(ex, "Verifying a helper's identity failed");
				return null;
			}
			if (instanceId == null)
			{
				return null;
			}

			HelperRecord? record = _book.Get(instanceId) ?? await RefreshAndGetAsync(instanceId, now, ct);
			if (record == null)
			{
				return null;
			}
			// A preempted record means the previous boot itself reported that it is going away, so a new boot is the instance the group
			// recreated and is not held back; its preemption report must not count as a recent heartbeat. Comparing the instance's creation
			// time with the last heartbeat was rejected: the inventory may be minutes old at registration, a restarted (not recreated)
			// instance keeps its creation time, and that time comes from the cloud's clock, not the broker's.
			if (record.BootId != request.BootId && record.State != HelperState.Preempted)
			{
				if (record.LastHeartbeat is DateTimeOffset heard && now - heard < BootFreshness)
				{
					return null;
				}
				// After a restart the broker has not yet heard from boots that predate it; give them time to heartbeat first.
				if (now - _brokerStart < BootFreshness && record.Created < _brokerStart - BootFreshness)
				{
					return null;
				}
			}

			if (!_book.ApplyRegistration(instanceId, request.BootId, request.Cores, request.ComputePort, request.AdvertiseIp, now))
			{
				return null;
			}
			_reconciler.RecordRegistration();
			byte[] secret = LeaseCrypto.DeriveAgentSecret(_signingKey, instanceId, request.BootId);
			string secretHex = Convert.ToHexStringLower(secret);
			CryptographicOperations.ZeroMemory(secret);
			return new RegisterResponse(secretHex, instanceId, HeartbeatSeconds, _options.Limits.WarmMinutes);
		}

		/// <summary>
		/// Applies an authenticated heartbeat and runs a reconcile tick. Returns null when the MAC, clock or fields are invalid.
		/// </summary>
		public async Task<HeartbeatResponse?> HeartbeatAsync(HeartbeatRequest request, DateTimeOffset now, CancellationToken ct)
		{
			if (!TryAuthenticate(request, now, out AgentState state, out LeaseId? leaseId))
			{
				return null;
			}
			bool known = _book.ApplyHeartbeat(request.InstanceId, request.BootId, state, leaseId, now);
			await _reconciler.TickAsync(now, ct);
			bool retire = !known || _book.Get(request.InstanceId)?.Retiring == true;
			return new HeartbeatResponse(retire ? HeartbeatResponse.ActionRetire : HeartbeatResponse.ActionNone);
		}

		/// <summary>
		/// Applies an authenticated preemption notice: the helper's lease is dropped. Returns false when authentication fails.
		/// </summary>
		public async Task<bool> PreemptedAsync(HeartbeatRequest request, DateTimeOffset now, CancellationToken ct)
		{
			if (!TryAuthenticate(request, now, out _, out LeaseId? leaseId))
			{
				return false;
			}
			_book.ApplyHeartbeat(request.InstanceId, request.BootId, AgentState.Preempted, leaseId, now);
			await _reconciler.TickAsync(now, ct);
			return true;
		}

		// A helper may register before the next reconcile tick lists it (fresh broker, static fake helpers).
		async Task<HelperRecord?> RefreshAndGetAsync(string instanceId, DateTimeOffset now, CancellationToken ct)
		{
			HelperInventory inventory;
			try
			{
				inventory = await _provider.ListAsync(ct);
			}
			catch (Exception ex) when (ex is not OperationCanceledException)
			{
				_logger.LogWarning(ex, "Listing helpers for the registration of {InstanceId} failed", instanceId);
				return null;
			}
			_book.ApplyInventory(inventory, now);
			return _book.Get(instanceId);
		}

		bool TryAuthenticate(HeartbeatRequest request, DateTimeOffset now, out AgentState state, out LeaseId? leaseId)
		{
			state = default;
			leaseId = null;
			if (request.BootId == Guid.Empty || !Enum.TryParse(request.State, false, out state) || !Enum.IsDefined(state) || request.State != state.ToString())
			{
				return false;
			}
			if (request.LeaseId != null)
			{
				if (!LeaseId.TryParse(request.LeaseId, out LeaseId parsed))
				{
					return false;
				}
				leaseId = parsed;
			}
			if (Math.Abs(now.ToUnixTimeSeconds() - request.Ts) > (long)MaxClockSkew.TotalSeconds)
			{
				return false;
			}

			byte[] secret = LeaseCrypto.DeriveAgentSecret(_signingKey, request.InstanceId, request.BootId);
			string expected = LeaseCrypto.HeartbeatMac(secret, request.InstanceId, request.BootId, request.State, request.LeaseId, request.Ts);
			CryptographicOperations.ZeroMemory(secret);
			return CryptographicOperations.FixedTimeEquals(Encoding.ASCII.GetBytes(expected), Encoding.ASCII.GetBytes(request.Mac ?? String.Empty));
		}

		(string Ip, int Port) AddressOf(HelperRecord helper)
		{
			if (_fakeCloud)
			{
				return (String.IsNullOrEmpty(helper.AdvertiseIp) ? helper.PublicIp : helper.AdvertiseIp, helper.ComputePort > 0 ? helper.ComputePort : ComputePort);
			}
			return (helper.PublicIp, ComputePort);
		}

		IReadOnlyList<string> PropertiesOf(HelperRecord helper) => PropertiesOf(helper.Cores, AddressOf(helper).Ip);

		// As a Linux HordeAgent with Wine advertises (HordeAgent CapabilitiesService); Matches gives a repeated key all its values.
		// Helper images are x64 on every cloud; newer UBT requires OsArch in its lease condition.
		static IReadOnlyList<string> PropertiesOf(int cores, string ip)
			=> new[] { "OSFamily=Linux", "OSFamilyCompatibility=Linux", "OSFamilyCompatibility=Windows", "WineEnabled=true", "OsArch=x64", $"LogicalCores={cores}", $"ComputeIp={ip}" };

		// Pool is ignored: every helper of the install belongs to the one pool.
		static bool Matches(Condition? condition, IReadOnlyList<string> properties)
		{
			if (condition == null)
			{
				return true;
			}
			ILookup<string, string> values = properties.Select(x => x.Split('=', 2)).ToLookup(x => x[0], x => x[1], StringComparer.OrdinalIgnoreCase);
			return condition.Evaluate(name => values[name]);
		}

		string ClientCidr(IPAddress address)
		{
			if (address.IsIPv4MappedToIPv6)
			{
				address = address.MapToIPv4();
			}
			if (address.AddressFamily == AddressFamily.InterNetworkV6)
			{
				_logger.LogWarning("Client {ClientIp} connected over IPv6; helpers are reachable over IPv4 only", address);
				return $"{address}/128";
			}
			return $"{address}/32";
		}
	}
}
