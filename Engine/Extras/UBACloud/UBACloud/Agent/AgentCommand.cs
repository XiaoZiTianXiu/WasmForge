// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Http.Json;
using System.Security.Cryptography;
using System.Text.Json;
using Microsoft.Extensions.Logging;
using UBACloud.Leases;

namespace UBACloud.Agent
{
	/// <summary>
	/// Compute listener as seen by the agent loop.
	/// </summary>
	public interface IAgentListener
	{
		/// <summary>Lease attached right now (24 hex chars), or null.</summary>
		string? LeaseId { get; }

		/// <summary>True once the listener closed itself for good (a failed reset); the helper must be retired.</summary>
		bool Retired { get; }

		/// <summary>
		/// Called after each successful registration with the agent secret of this boot; nonces are validated with it.
		/// May be called again after a re-registration. Never called once <see cref="Close"/> ran.
		/// </summary>
		void Open(ReadOnlySpan<byte> agentSecret);

		/// <summary>Stops accepting nonces and closes the listening socket; an attached lease keeps running.</summary>
		void Close();
	}

	/// <summary>
	/// The <c>agent</c> subcommand loop: registration, heartbeats, preemption polling and the dead-man switch.
	/// </summary>
	public sealed class AgentCommand
	{
		/// <summary>Time between heartbeats.</summary>
		public static readonly TimeSpan HeartbeatInterval = TimeSpan.FromSeconds(15);

		/// <summary>Longest time between a lease attaching or ending and the heartbeat that reports it.</summary>
		public static readonly TimeSpan LeaseCheckInterval = TimeSpan.FromSeconds(1);

		/// <summary>Time between preemption polls.</summary>
		public static readonly TimeSpan PreemptionPollInterval = TimeSpan.FromSeconds(5);

		/// <summary>Time without a successful heartbeat after which an idle helper closes its listener.</summary>
		public static readonly TimeSpan DeadManLimit = TimeSpan.FromMinutes(30);

		/// <summary>First wait after a refused registration; doubles up to <see cref="RegisterBackoffMax"/>.</summary>
		public static readonly TimeSpan RegisterBackoffInitial = TimeSpan.FromSeconds(15);

		/// <summary>Longest wait between registration attempts.</summary>
		public static readonly TimeSpan RegisterBackoffMax = TimeSpan.FromMinutes(2);

		/// <summary>File whose existence tells the running UbaAgent that the helper is going away.</summary>
		public const string TerminationSignalFile = "/var/lib/ubacloud/terminate";

		static readonly JsonSerializerOptions s_json = new JsonSerializerOptions(JsonSerializerDefaults.Web);

		readonly AgentOptions _options;
		readonly HttpClient _broker;
		readonly IAgentListener _listener;
		readonly TimeProvider _time;
		readonly ILogger _logger;
		readonly string _signalFile;
		readonly Func<TimeSpan, CancellationToken, Task> _delay;
		readonly Random _random;
		readonly Guid _bootId = Guid.NewGuid();

		byte[]? _secret;
		string? _instanceId;
		string? _reportedLeaseId;
		TimeSpan _registerBackoff = RegisterBackoffInitial;
		DateTimeOffset _lastSuccess;
		DateTimeOffset _nextBroker;
		DateTimeOffset _nextPoll;
		bool _retiring;
		bool _preempted;
		bool _preemptionReported;

		/// <summary>
		/// Creates the loop. <paramref name="delay"/> and <paramref name="random"/> replace <see cref="Task.Delay(TimeSpan, TimeProvider, CancellationToken)"/> and the jitter source in tests.
		/// </summary>
		public AgentCommand(AgentOptions options, HttpClient broker, IAgentListener listener, TimeProvider timeProvider, ILogger logger, string signalFile = TerminationSignalFile, Func<TimeSpan, CancellationToken, Task>? delay = null, Random? random = null)
		{
			_options = options;
			_broker = broker;
			_listener = listener;
			_time = timeProvider;
			_logger = logger;
			_signalFile = signalFile;
			_delay = delay ?? ((d, ct) => Task.Delay(d, timeProvider, ct));
			_random = random ?? Random.Shared;
			_lastSuccess = _nextBroker = _nextPoll = timeProvider.GetUtcNow();
		}

		/// <summary>
		/// Parses the flags, then runs the loop until cancelled or until a preemption has been reported.
		/// Returns 2 after printing the message of invalid flags or missing helper settings.
		/// </summary>
		public static async Task<int> RunAsync(IReadOnlyList<string> args, Func<AgentOptions, IAgentListener> createListener, HttpClient httpClient, TimeProvider timeProvider, TextWriter error, ILogger logger, CancellationToken cancellationToken)
		{
			AgentOptions options;
			try
			{
				options = await AgentOptions.ResolveAsync(args, httpClient, timeProvider, cancellationToken);
			}
			catch (AgentOptionsException ex)
			{
				await error.WriteLineAsync(ex.Message);
				return 2;
			}
			AgentCommand agent = new AgentCommand(options, httpClient, createListener(options), timeProvider, logger);
			await agent.RunAsync(cancellationToken);
			return 0;
		}

		/// <summary>
		/// Registers, then heartbeats and polls for preemption. Returns when <paramref name="cancellationToken"/> is cancelled
		/// or once a preemption has been reported to the broker.
		/// </summary>
		public async Task RunAsync(CancellationToken cancellationToken)
		{
			try
			{
				while (!cancellationToken.IsCancellationRequested)
				{
					DateTimeOffset now = _time.GetUtcNow();
					CheckDeadMan(now);
					// The broker frees a helper as soon as it hears the lease ended, so lease changes skip the heartbeat wait.
					if (_secret != null && !_preempted && _listener.LeaseId != _reportedLeaseId)
					{
						_nextBroker = now;
					}
					if (!_preempted && now >= _nextPoll)
					{
						_nextPoll = now + PreemptionPollInterval;
						await PollPreemptionAsync(cancellationToken);
					}
					if (now >= _nextBroker)
					{
						_nextBroker = now + await BrokerStepAsync(cancellationToken);
						if (_preemptionReported)
						{
							return;
						}
					}

					DateTimeOffset next = _preempted ? _nextBroker : Min(_nextBroker, _nextPoll);
					if (_secret != null && !_preempted)
					{
						next = Min(next, _time.GetUtcNow() + LeaseCheckInterval);
					}
					TimeSpan wait = next - _time.GetUtcNow();
					if (wait > TimeSpan.Zero)
					{
						await _delay(wait, cancellationToken);
					}
				}
			}
			catch (OperationCanceledException) when (cancellationToken.IsCancellationRequested)
			{
			}
		}

		void CheckDeadMan(DateTimeOffset now)
		{
			if (!_retiring && !_preempted && now - _lastSuccess >= DeadManLimit && _listener.LeaseId == null)
			{
				_logger.LogWarning("No successful heartbeat for {Minutes} minutes and no lease; closing the compute listener", (int)DeadManLimit.TotalMinutes);
				Retire();
			}
		}

		async Task PollPreemptionAsync(CancellationToken cancellationToken)
		{
			bool preempted;
			try
			{
				preempted = await _options.Metadata.IsPreemptedAsync(cancellationToken);
			}
			catch (Exception ex) when (!cancellationToken.IsCancellationRequested)
			{
				_logger.LogDebug(ex, "Preemption poll failed");
				return;
			}
			if (!preempted)
			{
				return;
			}

			_logger.LogWarning("Preemption notice received; signalling the running lease and reporting to the broker");
			// The worker exposes this path to UbaAgent as UE_HORDE_TERMINATION_SIGNAL_FILE, so it must exist before the broker hears of the preemption.
			await File.WriteAllTextAsync(_signalFile, "preempted\n", cancellationToken);
			_preempted = true;
			_nextBroker = _time.GetUtcNow();
			_listener.Close();
		}

		/// <summary>
		/// One call to the broker: register, report the preemption, or heartbeat. Returns the wait before the next call.
		/// </summary>
		async Task<TimeSpan> BrokerStepAsync(CancellationToken cancellationToken)
		{
			if (_secret == null)
			{
				if (_preempted)
				{
					// Never registered: the broker has nothing to drop.
					_preemptionReported = true;
					return TimeSpan.Zero;
				}
				return await RegisterAsync(cancellationToken);
			}

			if (!_retiring && _listener.Retired)
			{
				_logger.LogWarning("Compute listener retired itself; reporting Retiring");
				Retire();
			}
			string? leaseId = _listener.LeaseId;
			_reportedLeaseId = leaseId;
			string state = (_preempted ? AgentState.Preempted : _retiring ? AgentState.Retiring : leaseId != null ? AgentState.Leased : AgentState.Idle).ToString();
			long ts = _time.GetUtcNow().ToUnixTimeSeconds();
			string mac = LeaseCrypto.HeartbeatMac(_secret, _instanceId!, _bootId, state, leaseId, ts);
			HeartbeatRequest request = new HeartbeatRequest(_instanceId!, _bootId, state, leaseId, ts, mac);

			using HttpResponseMessage? response = await PostAsync(_preempted ? "/v1/agent/preempted" : "/v1/agent/heartbeat", request, cancellationToken);
			if (response == null || IsTransient(response.StatusCode))
			{
				return Jitter();
			}
			if (_preempted)
			{
				_preemptionReported = true;
				return TimeSpan.Zero;
			}
			if (response.StatusCode == HttpStatusCode.Unauthorized)
			{
				_logger.LogWarning("Broker refused the heartbeat; registering again");
				CryptographicOperations.ZeroMemory(_secret);
				_secret = null;
				return TimeSpan.Zero;
			}
			if (!response.IsSuccessStatusCode)
			{
				_logger.LogWarning("Heartbeat returned {Status}", (int)response.StatusCode);
				return HeartbeatInterval;
			}

			_lastSuccess = _time.GetUtcNow();
			HeartbeatResponse? reply = await ReadAsync<HeartbeatResponse>(response, cancellationToken);
			if (reply?.Action == HeartbeatResponse.ActionRetire && !_retiring)
			{
				_logger.LogInformation("Broker retires this helper; no new leases are accepted");
				Retire();
			}
			return HeartbeatInterval;
		}

		async Task<TimeSpan> RegisterAsync(CancellationToken cancellationToken)
		{
			RegisterResponse? reply = null;
			try
			{
				string identity = await _options.Metadata.GetIdentityDocumentAsync(_options.BrokerUrl, cancellationToken);
				RegisterRequest request = new RegisterRequest(identity, _bootId, Environment.ProcessorCount, _options.ComputePort, _options.AdvertiseIp);
				using HttpResponseMessage? response = await PostAsync("/v1/agent/register", request, cancellationToken);
				if (response != null && response.IsSuccessStatusCode)
				{
					reply = await ReadAsync<RegisterResponse>(response, cancellationToken);
				}
				else if (response != null)
				{
					_logger.LogWarning("Registration returned {Status}; retrying in {Seconds} s", (int)response.StatusCode, (int)_registerBackoff.TotalSeconds);
				}
			}
			catch (Exception ex) when (!cancellationToken.IsCancellationRequested)
			{
				_logger.LogWarning(ex, "Could not fetch the identity document; retrying in {Seconds} s", (int)_registerBackoff.TotalSeconds);
			}

			if (reply == null || !TryDecodeSecret(reply.AgentSecretHex, out byte[]? secret))
			{
				TimeSpan wait = _registerBackoff;
				_registerBackoff = Min(_registerBackoff * 2, RegisterBackoffMax);
				return wait;
			}

			_secret = secret;
			_instanceId = reply.InstanceId;
			_registerBackoff = RegisterBackoffInitial;
			_lastSuccess = _time.GetUtcNow();
			_logger.LogInformation("Registered as {InstanceId} (boot {BootId})", _instanceId, _bootId);
			if (!_retiring && !_preempted)
			{
				_listener.Open(_secret);
			}
			return TimeSpan.Zero;
		}

		void Retire()
		{
			_retiring = true;
			_listener.Close();
		}

		/// <summary>
		/// Posts <paramref name="body"/> to the broker; null when the request failed in transport.
		/// </summary>
		async Task<HttpResponseMessage?> PostAsync<T>(string path, T body, CancellationToken cancellationToken)
		{
			try
			{
				return await _broker.PostAsJsonAsync(_options.BrokerUrl.TrimEnd('/') + path, body, s_json, cancellationToken);
			}
			catch (Exception ex) when (ex is HttpRequestException || (ex is TaskCanceledException && !cancellationToken.IsCancellationRequested))
			{
				_logger.LogWarning("POST {Path} failed: {Message}", path, ex.Message);
				return null;
			}
		}

		async Task<T?> ReadAsync<T>(HttpResponseMessage response, CancellationToken cancellationToken) where T : class
		{
			try
			{
				return await response.Content.ReadFromJsonAsync<T>(s_json, cancellationToken);
			}
			catch (JsonException)
			{
				_logger.LogWarning("Broker sent an unreadable {Type}", typeof(T).Name);
				return null;
			}
		}

		static bool TryDecodeSecret(string? hex, out byte[]? secret)
		{
			secret = null;
			if (String.IsNullOrEmpty(hex) || hex.Length % 2 != 0)
			{
				return false;
			}
			try
			{
				secret = Convert.FromHexString(hex);
				return true;
			}
			catch (FormatException)
			{
				return false;
			}
		}

		static bool IsTransient(HttpStatusCode status) => status == HttpStatusCode.TooManyRequests || (int)status >= 500;

		TimeSpan Jitter() => TimeSpan.FromSeconds(1 + (_random.NextDouble() * 7));

		static T Min<T>(T a, T b) where T : IComparable<T> => a.CompareTo(b) <= 0 ? a : b;
	}
}
