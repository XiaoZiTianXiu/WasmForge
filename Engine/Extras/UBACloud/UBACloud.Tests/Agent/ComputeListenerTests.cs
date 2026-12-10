// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Sockets;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Text.Json;
using EpicGames.Horde;
using EpicGames.Horde.Agents.Leases;
using EpicGames.Horde.Compute;
using EpicGames.Horde.Compute.Transports;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Agent;
using UBACloud.Leases;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Agent
{
	[TestClass]
	[OSCondition(OperatingSystems.Linux, IgnoreMessage = "The helper agent runs on the Linux helper VMs only.")]
	public class ComputeListenerTests
	{
		static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(30);

		sealed record Vector(byte[] Secret, byte[] Nonce, byte[] Key, string LeaseId, DateTimeOffset AttachBy, byte Protocol, string TenantHex);

		DirectoryInfo _root = null!;
		ManualTimeProvider _time = null!;
		ComputeListener? _listener;

		string ArgsLog => Path.Combine(_root.FullName, "args.log");
		string StdinFile => Path.Combine(_root.FullName, "stdin.txt");
		string ResetLog => Path.Combine(_root.FullName, "reset.log");
		string SharedRoot => Path.Combine(_root.FullName, "shared");
		string TenantFile => Path.Combine(_root.FullName, "tenant");

		[TestInitialize]
		public void Setup()
		{
			_root = Directory.CreateTempSubdirectory("ubacloud-listener-");
			File.WriteAllText(Path.Combine(_root.FullName, "worker.sh"), $"echo \"$@\" >> '{ArgsLog}'\nhead -n 2 > '{StdinFile}'\n");
			File.WriteAllText(Path.Combine(_root.FullName, "reset.sh"), $"echo reset >> '{ResetLog}'\n");
		}

		[TestCleanup]
		public async Task CleanupAsync()
		{
			if (_listener != null)
			{
				await _listener.DisposeAsync();
			}
			_root.Delete(true);
		}

		static Vector LoadVector(int index, [CallerFilePath] string thisFile = "")
		{
			string path = Path.Combine(Path.GetDirectoryName(thisFile)!, "..", "TestData", "lease-crypto-vectors.json");
			using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(path));
			JsonElement v = doc.RootElement.GetProperty("vectors")[index];
			return new Vector(
				Convert.FromHexString(v.GetProperty("agentSecret").GetString()!),
				Convert.FromHexString(v.GetProperty("nonce").GetString()!),
				Convert.FromHexString(v.GetProperty("key").GetString()!),
				v.GetProperty("leaseId").GetString()!,
				DateTimeOffset.FromUnixTimeSeconds(v.GetProperty("attachBy").GetInt64()),
				v.GetProperty("protocol").GetByte(),
				v.GetProperty("tenantHex").GetString()!);
		}

		static string RealWorkerCommand()
		{
			string dotnet = Environment.GetEnvironmentVariable("DOTNET_HOST_PATH") ?? "dotnet";
			return $"\"{dotnet}\" \"{Path.Combine(AppContext.BaseDirectory, "UBACloud.dll")}\" worker";
		}

		string ScriptWorkerCommand() => $"/bin/sh \"{Path.Combine(_root.FullName, "worker.sh")}\"";

		async Task<ComputeListener> StartAsync(Vector vector, string workerCommand, string? resetScript = null)
		{
			_time = new ManualTimeProvider(vector.AttachBy - TimeSpan.FromMinutes(1));
			string[] args =
			{
				"--cloud", "fake", "--instance-id", "h1", "--broker-url", "http://broker.invalid",
				"--compute-port", "0",
				"--worker-command", workerCommand,
				"--reset-script", resetScript ?? $"/bin/sh \"{Path.Combine(_root.FullName, "reset.sh")}\"",
			};
			AgentOptions options = await AgentOptions.ResolveAsync(args, new HttpClient(), _time, CancellationToken.None);
			_listener = new ComputeListener(options, _time, NullLogger.Instance, SharedRoot, Path.Combine(_root.FullName, "sandbox"), Path.Combine(_root.FullName, "terminate"));
			_listener.Open(vector.Secret);
			return _listener;
		}

		static async Task<Socket> ConnectAsync(ComputeListener listener, byte[] nonce, CancellationToken cancellationToken)
		{
			Socket socket = new Socket(SocketType.Stream, ProtocolType.Tcp);
			await socket.ConnectAsync(IPAddress.Loopback, listener.Port, cancellationToken);
			await socket.SendAsync(nonce, SocketFlags.None, cancellationToken);
			return socket;
		}

		static async Task AssertClosedAsync(Socket socket, CancellationToken cancellationToken)
		{
			byte[] buffer = new byte[16];
			try
			{
				Assert.AreEqual(0, await socket.ReceiveAsync(buffer, SocketFlags.None, cancellationToken));
			}
			catch (SocketException ex) when (ex.SocketErrorCode == SocketError.ConnectionReset)
			{
			}
		}

		static async Task WaitUntilAsync(Func<bool> condition, CancellationToken cancellationToken)
		{
			while (!condition())
			{
				await Task.Delay(50, cancellationToken);
			}
		}

		static byte[] OtherNonce(Vector vector, string tenantKey = "shared")
		{
			LeaseId leaseId = new LeaseId(new BinaryId(RandomNumberGenerator.GetBytes(BinaryId.NumBytes)));
			return LeaseCrypto.MakeNonce(vector.Secret, leaseId, vector.AttachBy, vector.Protocol, tenantKey);
		}

		// Runs one lease through the script worker, which exits at once, and waits until its reset finished.
		async Task RunScriptLeaseAsync(ComputeListener listener, byte[] nonce, int leasesBefore, CancellationToken cancellationToken)
		{
			using (Socket socket = await ConnectAsync(listener, nonce, cancellationToken))
			{
				await AssertClosedAsync(socket, cancellationToken);
			}
			await WaitUntilAsync(() => File.Exists(ResetLog) && File.ReadAllLines(ResetLog).Length > leasesBefore && listener.LeaseId == null, cancellationToken);
		}

		/// <summary>
		/// Attaches to the lease behind <paramref name="socket"/>, runs <c>/bin/echo</c> and returns its output.
		/// <paramref name="whileAttached"/> runs before the channel is closed.
		/// </summary>
		static async Task<List<string>> EchoAsync(Socket socket, Vector vector, Func<Task>? whileAttached, CancellationToken cancellationToken)
		{
			List<string> lines = new List<string>();
			await using TcpTransport tcpTransport = new TcpTransport(socket);
			await using AesTransport aes = new AesTransport(tcpTransport, vector.Key);
			await using RemoteComputeSocket compute = new RemoteComputeSocket(aes, (ComputeProtocol)vector.Protocol, NullLogger.Instance);
			using (AgentMessageChannel channel = compute.CreateAgentMessageChannel(0, 4 * 1024 * 1024))
			{
				await channel.WaitForAttachAsync(cancellationToken);
				await using (AgentManagedProcess process = await channel.ExecuteAsync("/bin/echo", new[] { "Listening on" }, null, null, cancellationToken))
				{
					for (string? line; (line = await process.ReadLineAsync(cancellationToken)) != null;)
					{
						lines.Add(line);
					}
					Assert.AreEqual(0, await process.WaitForExitAsync(cancellationToken));
				}
				if (whileAttached != null)
				{
					await whileAttached();
				}
				await channel.CloseAsync(cancellationToken);
			}
			await compute.CloseAsync(cancellationToken);
			return lines;
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Valid_nonce_from_vectors_attaches_through_real_worker_process()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, RealWorkerCommand());

			using Socket socket = await ConnectAsync(listener, vector.Nonce, cts.Token);
			string? leaseWhileAttached = null;
			List<string> output = await EchoAsync(socket, vector, () => { leaseWhileAttached = listener.LeaseId; return Task.CompletedTask; }, cts.Token);

			CollectionAssert.AreEqual(new[] { "Listening on" }, output);
			Assert.AreEqual(vector.LeaseId, leaseWhileAttached);
			await WaitUntilAsync(() => listener.LeaseId == null, cts.Token);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Wrong_nonce_closed()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());

			using Socket socket = await ConnectAsync(listener, RandomNumberGenerator.GetBytes(LeaseCrypto.NonceLength), cts.Token);

			await AssertClosedAsync(socket, cts.Token);
			Assert.IsNull(listener.LeaseId);
			Assert.IsFalse(File.Exists(ArgsLog));
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Expired_nonce_closed()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());
			_time.Advance(TimeSpan.FromMinutes(2));

			using Socket socket = await ConnectAsync(listener, vector.Nonce, cts.Token);

			await AssertClosedAsync(socket, cts.Token);
			Assert.IsFalse(File.Exists(ArgsLog));
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Replayed_nonce_closed()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());
			using (Socket first = await ConnectAsync(listener, vector.Nonce, cts.Token))
			{
				await AssertClosedAsync(first, cts.Token);
			}
			await WaitUntilAsync(() => File.Exists(ResetLog) && listener.LeaseId == null, cts.Token);

			using Socket replay = await ConnectAsync(listener, vector.Nonce, cts.Token);

			await AssertClosedAsync(replay, cts.Token);
			Assert.AreEqual(1, File.ReadAllLines(ArgsLog).Length);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Second_nonce_while_busy_closed()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, RealWorkerCommand());
			using Socket first = await ConnectAsync(listener, vector.Nonce, cts.Token);

			List<string> output = await EchoAsync(first, vector, async () =>
			{
				using Socket second = await ConnectAsync(listener, OtherNonce(vector), cts.Token);
				await AssertClosedAsync(second, cts.Token);
				Assert.AreEqual(vector.LeaseId, listener.LeaseId);
			}, cts.Token);

			CollectionAssert.AreEqual(new[] { "Listening on" }, output);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Reset_script_runs_after_lease_ends()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, RealWorkerCommand());
			using Socket socket = await ConnectAsync(listener, vector.Nonce, cts.Token);
			bool resetWhileAttached = true;

			await EchoAsync(socket, vector, () => { resetWhileAttached = File.Exists(ResetLog); return Task.CompletedTask; }, cts.Token);
			await WaitUntilAsync(() => listener.LeaseId == null, cts.Token);

			Assert.IsFalse(resetWhileAttached);
			CollectionAssert.AreEqual(new[] { "reset" }, File.ReadAllLines(ResetLog));
			Assert.IsFalse(listener.Retired);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		[DataRow("/bin/sh -c \"exit 3\"")]
		[DataRow("/nonexistent/reset-lease.sh")]
		public async Task Failed_reset_retires_helper_and_refuses_new_nonces(string resetScript)
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand(), resetScript);
			Assert.IsFalse(listener.Retired);

			using (Socket first = await ConnectAsync(listener, vector.Nonce, cts.Token))
			{
				await AssertClosedAsync(first, cts.Token);
			}
			await WaitUntilAsync(() => listener.LeaseId == null && File.Exists(ArgsLog), cts.Token);

			Assert.IsTrue(listener.Retired);
			listener.Open(vector.Secret);
			using Socket socket = new Socket(SocketType.Stream, ProtocolType.Tcp);
			SocketException ex = await Assert.ThrowsExactlyAsync<SocketException>(async () => await socket.ConnectAsync(IPAddress.Loopback, listener.Port, cts.Token));
			Assert.AreEqual(SocketError.ConnectionRefused, ex.SocketErrorCode);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Shared_dir_comes_from_nonce_tenant()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(1);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());

			using (Socket socket = await ConnectAsync(listener, vector.Nonce, cts.Token))
			{
				await AssertClosedAsync(socket, cts.Token);
			}
			await WaitUntilAsync(() => File.Exists(ResetLog), cts.Token);

			string args = File.ReadAllText(ArgsLog);
			StringAssert.Contains(args, $"--shared {Path.Combine(SharedRoot, vector.TenantHex)} ");
			Assert.AreEqual($"{Convert.ToHexStringLower(vector.Key)}\n{vector.Protocol}\n", File.ReadAllText(StdinFile));
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Nonce_for_a_second_tenant_is_refused_and_retires()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());
			await RunScriptLeaseAsync(listener, vector.Nonce, 0, cts.Token);

			using Socket other = await ConnectAsync(listener, OtherNonce(vector, "bob"), cts.Token);

			await AssertClosedAsync(other, cts.Token);
			Assert.IsTrue(listener.Retired);
			Assert.AreEqual(1, File.ReadAllLines(ArgsLog).Length);
			using Socket socket = new Socket(SocketType.Stream, ProtocolType.Tcp);
			SocketException ex = await Assert.ThrowsExactlyAsync<SocketException>(async () => await socket.ConnectAsync(IPAddress.Loopback, listener.Port, cts.Token));
			Assert.AreEqual(SocketError.ConnectionRefused, ex.SocketErrorCode);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Nonce_for_the_same_tenant_after_a_lease_attaches()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());
			await RunScriptLeaseAsync(listener, vector.Nonce, 0, cts.Token);

			await RunScriptLeaseAsync(listener, OtherNonce(vector), 1, cts.Token);

			Assert.AreEqual(2, File.ReadAllLines(ArgsLog).Length);
			Assert.IsFalse(listener.Retired);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Tenant_of_first_lease_survives_listener_restart()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			await RunScriptLeaseAsync(await StartAsync(vector, ScriptWorkerCommand()), vector.Nonce, 0, cts.Token);
			await _listener!.DisposeAsync();

			ComputeListener restarted = await StartAsync(vector, ScriptWorkerCommand());
			using Socket other = await ConnectAsync(restarted, OtherNonce(vector, "bob"), cts.Token);

			await AssertClosedAsync(other, cts.Token);
			Assert.IsTrue(restarted.Retired);
			Assert.AreEqual(1, File.ReadAllLines(ArgsLog).Length);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Tenant_file_is_written_before_the_worker_starts()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(1);
			string seen = Path.Combine(_root.FullName, "tenant-seen.txt");
			File.WriteAllText(Path.Combine(_root.FullName, "worker-tenant.sh"), $"cat '{TenantFile}' > '{seen}'\n");
			ComputeListener listener = await StartAsync(vector, $"/bin/sh \"{Path.Combine(_root.FullName, "worker-tenant.sh")}\"");

			await RunScriptLeaseAsync(listener, vector.Nonce, 0, cts.Token);

			Assert.AreEqual(vector.TenantHex, File.ReadAllText(seen).Trim());
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		[DataRow(true, DisplayName = "unreadable")]
		[DataRow(false, DisplayName = "not a tenant")]
		public async Task Bad_tenant_file_retires_at_start(bool unreadable)
		{
			Vector vector = LoadVector(0);
			if (unreadable)
			{
				Directory.CreateDirectory(TenantFile);
			}
			else
			{
				File.WriteAllText(TenantFile, "../alice\n");
			}

			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());

			Assert.IsTrue(listener.Retired);
			Assert.AreEqual(0, listener.Port, "a retired listener never binds its port");
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Tenant_file_write_failure_refuses_and_retires()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			// The atomic write goes through a temporary file next to the tenant file; a directory there makes it fail.
			Directory.CreateDirectory(TenantFile + ".tmp");
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());

			using Socket socket = await ConnectAsync(listener, vector.Nonce, cts.Token);

			await AssertClosedAsync(socket, cts.Token);
			Assert.IsTrue(listener.Retired);
			Assert.IsFalse(File.Exists(ArgsLog));
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Closed_listener_refuses_connections()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			Vector vector = LoadVector(0);
			ComputeListener listener = await StartAsync(vector, ScriptWorkerCommand());
			int port = listener.Port;

			listener.Close();

			using Socket socket = new Socket(SocketType.Stream, ProtocolType.Tcp);
			SocketException ex = await Assert.ThrowsExactlyAsync<SocketException>(async () => await socket.ConnectAsync(IPAddress.Loopback, port, cts.Token));
			Assert.AreEqual(SocketError.ConnectionRefused, ex.SocketErrorCode);
		}
	}
}
