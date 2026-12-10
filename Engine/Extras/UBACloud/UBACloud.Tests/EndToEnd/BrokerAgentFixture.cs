// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Net.Sockets;
using System.Text.Json;
using Microsoft.AspNetCore.Hosting.Server;
using Microsoft.AspNetCore.Hosting.Server.Features;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;
using UBACloud.Agent;
using UBACloud.Commands;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Providers.Fake;

namespace UBACloud.Tests.EndToEnd
{
	/// <summary>
	/// <c>ubacloud serve</c> on Kestrel (<c>Cloud=fake</c>, <c>StaticHelpers</c>, <c>ClientIpSource=SourceAddress</c>) plus in-process
	/// <c>ubacloud agent --cloud fake</c> loops whose compute listeners start the real worker process. The fake provider and secret
	/// store outlive a broker restart, like the cloud and its secret store do.
	/// </summary>
	sealed class BrokerAgentFixture : IAsyncDisposable
	{
		public const string AdminSecret = "dev-admin";

		sealed record AgentRun(string InstanceId, int Port, string Sandbox, CancellationTokenSource Stop, HttpClient Http)
		{
			public ComputeListener? Listener { get; set; }
			public Task<int> Run { get; set; } = Task.FromResult(0);
		}

		readonly Dictionary<string, string?> _settings = new Dictionary<string, string?>
		{
			["UBACloud:Cloud"] = "fake",
			["UBACloud:Install"] = "e2e",
			["UBACloud:StaticHelpers"] = "true",
			["UBACloud:ClientIpSource"] = "SourceAddress",
		};
		readonly FakeProvider _provider = new FakeProvider(TimeProvider.System) { StaticHelpers = true };
		readonly FakeSecretStore _secrets;
		readonly DirectoryInfo _root = Directory.CreateTempSubdirectory("ubacloud-e2e-");
		readonly ILoggerFactory _loggerFactory = LoggerFactory.Create(builder => builder.AddSimpleConsole(o => o.SingleLine = true));
		readonly List<AgentRun> _agents = new List<AgentRun>();
		IHost? _host;
		int _brokerPort;

		BrokerAgentFixture()
		{
			_secrets = new FakeSecretStore(new ConfigurationBuilder().AddInMemoryCollection(_settings).Build());
		}

		public Uri BrokerUrl => new Uri($"http://127.0.0.1:{_brokerPort}/");

		public IEnumerable<int> ComputePorts => _agents.Select(x => x.Port);

		public static async Task<BrokerAgentFixture> StartAsync(CancellationToken cancellationToken)
		{
			BrokerAgentFixture fixture = new BrokerAgentFixture();
			await fixture.StartBrokerAsync(cancellationToken);
			return fixture;
		}

		async Task StartBrokerAsync(CancellationToken cancellationToken)
		{
			Dictionary<string, string?> settings = new Dictionary<string, string?>(_settings) { ["urls"] = $"http://127.0.0.1:{_brokerPort}" };
			IHost host = ServeCommand.CreateHostBuilder(Array.Empty<string>())
				.ConfigureAppConfiguration(config => config.AddInMemoryCollection(settings))
				.ConfigureLogging(logging => logging.AddFilter("Microsoft", LogLevel.Warning))
				.ConfigureServices(services =>
				{
					services.AddSingleton(_provider);
					services.AddSingleton<IHelperProvider>(_provider);
					services.AddSingleton<ISecretStore>(_secrets);
				})
				.Build();
			await host.StartAsync(cancellationToken);
			_host = host;
			string address = host.Services.GetRequiredService<IServer>().Features.Get<IServerAddressesFeature>()!.Addresses.Single();
			_brokerPort = new Uri(address).Port;
		}

		/// <summary>
		/// Stops the broker host and starts a new one on the same port, provider and secret store; agents keep running.
		/// </summary>
		public async Task RestartBrokerAsync(CancellationToken cancellationToken)
		{
			IHost old = _host!;
			_host = null;
			await old.StopAsync(cancellationToken);
			old.Dispose();
			await StartBrokerAsync(cancellationToken);
		}

		/// <summary>
		/// Starts <c>agent --cloud fake --instance-id &lt;id&gt; --compute-port &lt;free port&gt; --advertise-ip 127.0.0.1</c>; returns the compute port.
		/// </summary>
		public Task<int> StartAgentAsync(string instanceId, CancellationToken cancellationToken)
		{
			int port = FreePort();
			string dir = Directory.CreateDirectory(Path.Combine(_root.FullName, instanceId)).FullName;
			string sandbox = Directory.CreateDirectory(Path.Combine(dir, "sandbox")).FullName;
			string dotnet = Environment.GetEnvironmentVariable("DOTNET_HOST_PATH") ?? "dotnet";
			string[] args =
			{
				"--cloud", "fake", "--instance-id", instanceId, "--broker-url", BrokerUrl.ToString().TrimEnd('/'),
				"--compute-port", port.ToString(System.Globalization.CultureInfo.InvariantCulture), "--advertise-ip", "127.0.0.1",
				"--worker-command", $"\"{dotnet}\" \"{Path.Combine(AppContext.BaseDirectory, "UBACloud.dll")}\" worker",
				"--reset-script", "/bin/true",
			};
			ILogger logger = _loggerFactory.CreateLogger($"agent.{instanceId}");
			HttpClient http = new HttpClient { Timeout = TimeSpan.FromSeconds(30) };
			CancellationTokenSource stop = new CancellationTokenSource();
			AgentRun run = new AgentRun(instanceId, port, sandbox, stop, http);
			run.Run = AgentCommand.RunAsync(args, options =>
			{
				run.Listener = new ComputeListener(options, TimeProvider.System, logger, Path.Combine(dir, "shared"), sandbox, Path.Combine(dir, "terminate"));
				return run.Listener;
			}, http, TimeProvider.System, TextWriter.Null, logger, stop.Token);
			_agents.Add(run);
			return Task.FromResult(port);
		}

		public string SandboxOf(string instanceId) => _agents.Single(x => x.InstanceId == instanceId).Sandbox;

		/// <summary>
		/// Mints a developer token through <c>POST /v1/admin/tokens</c> with the fake admin secret.
		/// </summary>
		public async Task<string> DeveloperTokenAsync(string user, int maxHelpers, CancellationToken cancellationToken)
		{
			using HttpClient admin = Client(AdminSecret);
			HttpResponseMessage response = await admin.PostAsJsonAsync("v1/admin/tokens", new { user, maxHelpers }, cancellationToken);
			response.EnsureSuccessStatusCode();
			using JsonDocument document = JsonDocument.Parse(await response.Content.ReadAsStringAsync(cancellationToken));
			return document.RootElement.GetProperty("token").GetString()!;
		}

		/// <summary>
		/// Client configured like UBT's: broker base address and the developer token as bearer.
		/// </summary>
		public HttpClient DeveloperClient(string token) => Client(token);

		HttpClient Client(string bearer)
		{
			HttpClient client = new HttpClient { BaseAddress = BrokerUrl };
			client.DefaultRequestHeaders.Authorization = new AuthenticationHeaderValue("Bearer", bearer);
			return client;
		}

		/// <summary>
		/// Polls <c>/v1/admin/status</c> until exactly <paramref name="count"/> helpers are Running in <paramref name="state"/>
		/// and every started agent's compute listener is open.
		/// </summary>
		public async Task WaitForStatesAsync(string state, int count, CancellationToken cancellationToken)
		{
			using HttpClient admin = Client(AdminSecret);
			for (; ; )
			{
				string json = await admin.GetStringAsync("v1/admin/status", cancellationToken);
				using JsonDocument document = JsonDocument.Parse(json);
				int matching = document.RootElement.GetProperty("helpers").EnumerateArray()
					.Count(x => x.GetProperty("state").GetString() == state && x.GetProperty("status").GetString() == nameof(HelperStatus.Running));
				if (matching == count && _agents.All(x => x.Listener?.Port > 0))
				{
					return;
				}
				await Task.Delay(100, cancellationToken);
			}
		}

		public IEnumerable<string> LeaseIdsInBook()
			=> _host!.Services.GetRequiredService<LeaseBook>().Snapshot().Where(x => x.Lease != null).Select(x => x.Lease!.Id.ToString());

		static int FreePort()
		{
			using Socket socket = new Socket(AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Tcp);
			socket.Bind(new IPEndPoint(IPAddress.Any, 0));
			return ((IPEndPoint)socket.LocalEndPoint!).Port;
		}

		public async ValueTask DisposeAsync()
		{
			foreach (AgentRun agent in _agents)
			{
				await agent.Stop.CancelAsync();
				await agent.Run;
				if (agent.Listener != null)
				{
					await agent.Listener.DisposeAsync();
				}
				agent.Http.Dispose();
				agent.Stop.Dispose();
			}
			if (_host != null)
			{
				await _host.StopAsync();
				_host.Dispose();
			}
			_loggerFactory.Dispose();
			_root.Delete(true);
		}
	}
}
