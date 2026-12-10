// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Text;
using System.Text.Json;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Agent;
using UBACloud.Leases;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Agent
{
	[TestClass]
	public sealed class AgentCommandTests : IDisposable
	{
		const string BrokerUrl = "http://broker.test";
		const string LeaseIdHex = "0123456789abcdef01234567";
		static readonly JsonSerializerOptions s_json = new JsonSerializerOptions(JsonSerializerDefaults.Web);
		static readonly byte[] s_secret = Enumerable.Range(1, 32).Select(i => (byte)i).ToArray();

		readonly ManualTimeProvider _time = new ManualTimeProvider(DateTimeOffset.FromUnixTimeSeconds(1767225600));
		readonly FakeListener _listener;
		readonly FakeBroker _broker;
		readonly List<TimeSpan> _delays = new List<TimeSpan>();
		CancellationTokenSource _cts = new CancellationTokenSource();
		readonly string _signalFile = Path.Combine(Path.GetTempPath(), $"ubacloud-terminate-{Guid.NewGuid():N}");
		Func<bool> _stop = () => false;

		public AgentCommandTests()
		{
			_broker = new FakeBroker(_time);
			_listener = new FakeListener(_time);
		}

		public void Dispose()
		{
			_cts.Dispose();
			File.Delete(_signalFile);
		}

		[TestMethod]
		public async Task Heartbeat_carries_valid_mac()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			_stop = () => _broker.Heartbeats.Count >= 3;
			_broker.OnHeartbeat = count => _listener.LeaseId = count >= 1 ? LeaseIdHex : null;

			await agent.RunAsync(_cts.Token);

			RegisterRequest register = Parse<RegisterRequest>(_broker.Registers.Single());
			Assert.AreEqual("fake:h1", register.IdentityToken);
			Assert.AreNotEqual(Guid.Empty, register.BootId);
			Assert.AreEqual(17000, register.ComputePort);
			Assert.AreEqual("127.0.0.1", register.AdvertiseIp);
			Assert.IsGreaterThan(0, register.Cores);
			CollectionAssert.AreEqual(s_secret, _listener.Secret);

			List<HeartbeatRequest> heartbeats = _broker.Heartbeats.Select(Parse<HeartbeatRequest>).ToList();
			foreach ((HeartbeatRequest heartbeat, int index) in heartbeats.Select((h, i) => (h, i)))
			{
				Assert.AreEqual("i-registered", heartbeat.InstanceId);
				Assert.AreEqual(register.BootId, heartbeat.BootId);
				Assert.AreEqual(_broker.Heartbeats[index].At.ToUnixTimeSeconds(), heartbeat.Ts);
				Assert.AreEqual(LeaseCrypto.HeartbeatMac(s_secret, heartbeat.InstanceId, heartbeat.BootId, heartbeat.State, heartbeat.LeaseId, heartbeat.Ts), heartbeat.Mac);
			}
			Assert.AreEqual("Idle", heartbeats[0].State);
			Assert.IsNull(heartbeats[0].LeaseId);
			Assert.AreEqual("Leased", heartbeats[2].State);
			Assert.AreEqual(LeaseIdHex, heartbeats[2].LeaseId);
			Assert.AreEqual(AgentCommand.HeartbeatInterval, _broker.Heartbeats[1].At - _broker.Heartbeats[0].At);
		}

		[TestMethod]
		public async Task Lease_attach_and_end_send_heartbeat_within_a_second()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			DateTimeOffset start = _time.GetUtcNow();
			DateTimeOffset attachAt = start + TimeSpan.FromSeconds(17);
			DateTimeOffset endAt = start + TimeSpan.FromSeconds(33);
			_stop = () =>
			{
				DateTimeOffset now = _time.GetUtcNow();
				_listener.LeaseId = now >= attachAt && now < endAt ? LeaseIdHex : null;
				return now > start + TimeSpan.FromMinutes(1);
			};

			await agent.RunAsync(_cts.Token);

			List<(HeartbeatRequest Request, DateTimeOffset At)> heartbeats = _broker.Heartbeats.Select(h => (Parse<HeartbeatRequest>(h), h.At)).ToList();
			(HeartbeatRequest attached, DateTimeOffset attachedAt) = heartbeats.First(h => h.Request.LeaseId != null);
			Assert.AreEqual("Leased", attached.State);
			Assert.AreEqual(LeaseIdHex, attached.LeaseId);
			Assert.IsTrue(attachedAt - attachAt <= TimeSpan.FromSeconds(1), $"attach reported after {attachedAt - attachAt}");
			(HeartbeatRequest ended, DateTimeOffset endedAt) = heartbeats.First(h => h.At >= endAt);
			Assert.AreEqual("Idle", ended.State);
			Assert.IsNull(ended.LeaseId);
			Assert.IsTrue(endedAt - endAt <= TimeSpan.FromSeconds(1), $"end reported after {endedAt - endAt}");
			Assert.AreEqual(AgentCommand.HeartbeatInterval, heartbeats.First(h => h.At > endedAt).At - endedAt);
		}

		[TestMethod]
		public async Task Refused_registration_retries_with_backoff()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			for (int i = 0; i < 5; i++)
			{
				_broker.RegisterStatuses.Enqueue(HttpStatusCode.Unauthorized);
			}
			_stop = () => _broker.Heartbeats.Count >= 1;

			await agent.RunAsync(_cts.Token);

			TimeSpan[] gaps = Gaps(_broker.Registers);
			CollectionAssert.AreEqual(new[] { 15, 30, 60, 120, 120 }.Select(s => TimeSpan.FromSeconds(s)).ToArray(), gaps);
			Assert.AreEqual(1, _broker.Registers.Select(r => Parse<RegisterRequest>(r).BootId).Distinct().Count());
			Assert.IsNotNull(_listener.Secret);
		}

		[TestMethod]
		public async Task Heartbeat_retries_after_429()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			_broker.HeartbeatStatuses.Enqueue(HttpStatusCode.TooManyRequests);
			_broker.HeartbeatStatuses.Enqueue(HttpStatusCode.ServiceUnavailable);
			_stop = () => _broker.Heartbeats.Count >= 4;

			await agent.RunAsync(_cts.Token);

			TimeSpan[] gaps = Gaps(_broker.Heartbeats);
			foreach (TimeSpan retry in gaps.Take(2))
			{
				Assert.IsTrue(retry >= TimeSpan.FromSeconds(1) && retry <= TimeSpan.FromSeconds(8), $"retry after {retry}");
			}
			Assert.AreEqual(AgentCommand.HeartbeatInterval, gaps[2]);
		}

		[TestMethod]
		public async Task Retire_action_refuses_new_nonces()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			_broker.Action = "Retire";
			_stop = () => _broker.Heartbeats.Count >= 2;

			await agent.RunAsync(_cts.Token);

			Assert.IsTrue(_listener.Closed);
			Assert.AreEqual("Idle", Parse<HeartbeatRequest>(_broker.Heartbeats[0]).State);
			Assert.AreEqual("Retiring", Parse<HeartbeatRequest>(_broker.Heartbeats[1]).State);
		}

		[TestMethod]
		public async Task Retired_listener_reports_retiring()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			_broker.OnHeartbeat = _ => _listener.Retired = true;
			_stop = () => _broker.Heartbeats.Count >= 3;

			await agent.RunAsync(_cts.Token);

			Assert.AreEqual("Idle", Parse<HeartbeatRequest>(_broker.Heartbeats[0]).State);
			Assert.AreEqual("Retiring", Parse<HeartbeatRequest>(_broker.Heartbeats[1]).State);
			Assert.AreEqual("Retiring", Parse<HeartbeatRequest>(_broker.Heartbeats[2]).State);
		}

		[TestMethod]
		public async Task Preemption_writes_signal_file_then_calls_broker()
		{
			FakeGcpMetadata imds = new FakeGcpMetadata { Clock = _time };
			using HttpClient imdsClient = new HttpClient(imds);
			AgentOptions options = await AgentOptions.ResolveAsync(new[] { "--cloud", "gcp", "--broker-url", BrokerUrl }, imdsClient, _time, CancellationToken.None);
			AgentCommand agent = NewAgent(options);
			DateTimeOffset noticeAt = _time.GetUtcNow() + TimeSpan.FromSeconds(42);
			imds.Preempted = () => _time.GetUtcNow() >= noticeAt;
			bool signalPresentAtCall = false;
			_broker.OnPreempted = () => signalPresentAtCall = File.Exists(_signalFile);
			_stop = () => _time.GetUtcNow() > noticeAt + TimeSpan.FromMinutes(5);

			await agent.RunAsync(_cts.Token);

			Assert.IsFalse(_cts.IsCancellationRequested, "agent stops by itself once the preemption is reported");
			Assert.AreEqual("jwt-for-broker", Parse<RegisterRequest>(_broker.Registers.Single()).IdentityToken);
			CollectionAssert.AreEqual(Enumerable.Repeat(AgentCommand.PreemptionPollInterval, imds.Polls.Count - 1).ToArray(), Gaps(imds.Polls));
			Assert.IsTrue(signalPresentAtCall);
			Assert.IsTrue(_listener.Closed);
			(string body, DateTimeOffset at) = _broker.Preempted.Single();
			Assert.IsTrue(at - noticeAt < AgentCommand.PreemptionPollInterval);
			HeartbeatRequest report = Parse<HeartbeatRequest>((body, at));
			Assert.AreEqual("Preempted", report.State);
			Assert.AreEqual(LeaseCrypto.HeartbeatMac(s_secret, report.InstanceId, report.BootId, report.State, report.LeaseId, report.Ts), report.Mac);
		}

		[TestMethod]
		public async Task Dead_man_closes_listener_after_30_minutes_idle_without_broker()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			DateTimeOffset registeredAt = _time.GetUtcNow();
			_broker.HeartbeatStatus = HttpStatusCode.ServiceUnavailable;
			_stop = () => _listener.Closed || _time.GetUtcNow() > registeredAt + TimeSpan.FromHours(1);

			await agent.RunAsync(_cts.Token);

			Assert.IsNotNull(_listener.ClosedAt);
			TimeSpan closedAfter = _listener.ClosedAt.Value - registeredAt;
			Assert.IsTrue(closedAfter >= AgentCommand.DeadManLimit && closedAfter < AgentCommand.DeadManLimit + TimeSpan.FromSeconds(10), $"closed after {closedAfter}");

			_cts.Dispose();
			_cts = new CancellationTokenSource();
			_broker.HeartbeatStatus = HttpStatusCode.OK;
			int sent = _broker.Heartbeats.Count;
			_stop = () => _broker.Heartbeats.Count > sent;
			await agent.RunAsync(_cts.Token);

			Assert.AreEqual("Retiring", Parse<HeartbeatRequest>(_broker.Heartbeats[^1]).State);
		}

		[TestMethod]
		public async Task Dead_man_waits_while_leased()
		{
			AgentCommand agent = await NewFakeAgentAsync();
			DateTimeOffset registeredAt = _time.GetUtcNow();
			_listener.LeaseId = LeaseIdHex;
			_broker.HeartbeatStatus = HttpStatusCode.ServiceUnavailable;
			_stop = () => _time.GetUtcNow() > registeredAt + TimeSpan.FromHours(2);

			await agent.RunAsync(_cts.Token);

			Assert.IsFalse(_listener.Closed);
			Assert.IsTrue(_broker.Heartbeats.Skip(1).All(h => Parse<HeartbeatRequest>(h).State == "Leased"));
		}

		[TestMethod]
		public async Task Invalid_flags_print_and_exit_2()
		{
			using StringWriter error = new StringWriter();
			using HttpClient http = new HttpClient(_broker);

			int exitCode = await AgentCommand.RunAsync(new[] { "--cloud", "bogus" }, _ => _listener, http, _time, error, NullLogger.Instance, CancellationToken.None);

			Assert.AreEqual(2, exitCode);
			StringAssert.Contains(error.ToString(), "bogus");
		}

		async Task<AgentCommand> NewFakeAgentAsync()
		{
			string[] args = { "--cloud", "fake", "--instance-id", "h1", "--broker-url", BrokerUrl, "--compute-port", "17000", "--advertise-ip", "127.0.0.1" };
			AgentOptions options = await AgentOptions.ResolveAsync(args, new HttpClient(_broker), _time, CancellationToken.None);
			return NewAgent(options);
		}

		AgentCommand NewAgent(AgentOptions options)
		{
			return new AgentCommand(options, new HttpClient(_broker), _listener, _time, NullLogger.Instance, _signalFile, DelayAsync, new Random(7));
		}

		Task DelayAsync(TimeSpan delay, CancellationToken ct)
		{
			Assert.IsGreaterThan(TimeSpan.Zero, delay);
			_delays.Add(delay);
			_time.Advance(delay);
			if (_stop() || _delays.Count > 100_000)
			{
				_cts.Cancel();
			}
			return Task.CompletedTask;
		}

		static T Parse<T>((string Body, DateTimeOffset At) request) => JsonSerializer.Deserialize<T>(request.Body, s_json)!;

		static TimeSpan[] Gaps(IReadOnlyList<(string Body, DateTimeOffset At)> requests) => Gaps(requests.Select(r => r.At).ToList());

		static TimeSpan[] Gaps(IReadOnlyList<DateTimeOffset> times) => times.Zip(times.Skip(1), (a, b) => b - a).ToArray();

		sealed class FakeListener : IAgentListener
		{
			readonly TimeProvider _time;

			public FakeListener(TimeProvider time) => _time = time;

			public string? LeaseId { get; set; }
			public bool Retired { get; set; }
			public byte[]? Secret { get; private set; }
			public bool Closed => ClosedAt != null;
			public DateTimeOffset? ClosedAt { get; private set; }
			public void Open(ReadOnlySpan<byte> agentSecret) => Secret = agentSecret.ToArray();

			public void Close() => ClosedAt ??= _time.GetUtcNow();
		}

		sealed class FakeBroker : HttpMessageHandler
		{
			readonly TimeProvider _time;

			public FakeBroker(TimeProvider time) => _time = time;

			public List<(string Body, DateTimeOffset At)> Registers { get; } = new List<(string, DateTimeOffset)>();
			public List<(string Body, DateTimeOffset At)> Heartbeats { get; } = new List<(string, DateTimeOffset)>();
			public List<(string Body, DateTimeOffset At)> Preempted { get; } = new List<(string, DateTimeOffset)>();
			public Queue<HttpStatusCode> RegisterStatuses { get; } = new Queue<HttpStatusCode>();
			public Queue<HttpStatusCode> HeartbeatStatuses { get; } = new Queue<HttpStatusCode>();
			public HttpStatusCode HeartbeatStatus { get; set; } = HttpStatusCode.OK;
			public string Action { get; set; } = "None";
			public Action<int>? OnHeartbeat { get; set; }
			public Action? OnPreempted { get; set; }

			protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
			{
				Assert.AreEqual(HttpMethod.Post, request.Method);
				string body = await request.Content!.ReadAsStringAsync(cancellationToken);
				DateTimeOffset now = _time.GetUtcNow();
				switch (request.RequestUri!.AbsoluteUri)
				{
					case BrokerUrl + "/v1/agent/register":
						Registers.Add((body, now));
						if (RegisterStatuses.TryDequeue(out HttpStatusCode refused))
						{
							return new HttpResponseMessage(refused);
						}
						return Json(new RegisterResponse(Convert.ToHexStringLower(s_secret), "i-registered", 30, 10));
					case BrokerUrl + "/v1/agent/heartbeat":
						OnHeartbeat?.Invoke(Heartbeats.Count);
						Heartbeats.Add((body, now));
						HttpStatusCode status = HeartbeatStatuses.TryDequeue(out HttpStatusCode queued) ? queued : HeartbeatStatus;
						return status == HttpStatusCode.OK ? Json(new HeartbeatResponse(Action)) : new HttpResponseMessage(status);
					case BrokerUrl + "/v1/agent/preempted":
						OnPreempted?.Invoke();
						Preempted.Add((body, now));
						return new HttpResponseMessage(HttpStatusCode.NoContent);
					default:
						return new HttpResponseMessage(HttpStatusCode.NotFound);
				}
			}

			static HttpResponseMessage Json<T>(T value) => new HttpResponseMessage(HttpStatusCode.OK)
			{
				Content = new StringContent(JsonSerializer.Serialize(value, s_json), Encoding.UTF8, "application/json"),
			};
		}

		sealed class FakeGcpMetadata : HttpMessageHandler
		{
			public Func<bool> Preempted { get; set; } = () => false;
			public List<DateTimeOffset> Polls { get; } = new List<DateTimeOffset>();
			public TimeProvider? Clock { get; set; }

			protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
			{
				string path = request.RequestUri!.AbsolutePath;
				HttpResponseMessage response = new HttpResponseMessage(HttpStatusCode.NotFound);
				if (path.EndsWith("/instance/preempted", StringComparison.Ordinal))
				{
					Polls.Add(Clock!.GetUtcNow());
					response = new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(Preempted() ? "TRUE" : "FALSE") };
				}
				else if (path.EndsWith("/identity", StringComparison.Ordinal))
				{
					response = new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent("jwt-for-broker") };
				}
				return Task.FromResult(response);
			}
		}
	}
}
