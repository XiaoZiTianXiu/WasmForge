// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO.Pipelines;
using System.Net;
using System.Net.Sockets;
using EpicGames.Horde.Compute;
using EpicGames.Horde.Compute.Transports;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Agent;

namespace UBACloud.Tests.Agent
{
	[TestClass]
	[OSCondition(OperatingSystems.Linux, IgnoreMessage = "The helper agent runs on the Linux helper VMs only.")]
	public class WorkerCommandTests
	{
		static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(30);

		DirectoryInfo _root = null!;

		[TestInitialize]
		public void Setup()
		{
			_root = Directory.CreateTempSubdirectory("ubacloud-worker-");
		}

		[TestCleanup]
		public void Cleanup()
		{
			_root.Delete(true);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Worker_attaches_and_executes_echo_over_aes()
		{
			List<string> output = await RunEchoAsync("/bin/echo", new[] { "Listening on" });

			CollectionAssert.AreEqual(new[] { "Listening on" }, output);
		}

		[TestMethod]
		[Timeout(60000, CooperativeCancellation = true)]
		public async Task Worker_sets_reserved_env_vars()
		{
			string script = "echo \"$UE_HORDE_SHARED_DIR|$UE_HORDE_TERMINATION_SIGNAL_FILE|$UE_HORDE_CPU_COUNT|$UE_HORDE_CPU_MULTIPLIER\"";

			List<string> output = await RunEchoAsync("/bin/sh", new[] { "-c", script });

			string shared = Path.Combine(_root.FullName, "shared");
			string signal = Path.Combine(_root.FullName, "terminate");
			CollectionAssert.AreEqual(new[] { $"{shared}|{signal}|7|1.0" }, output);
		}

		[TestMethod]
		public async Task Missing_flag_exits_2_without_listening()
		{
			StringWriter stdout = new StringWriter();

			int exitCode = await WorkerCommand.RunAsync(new[] { "--cores", "4" }, new StringReader(String.Empty), stdout, NullLogger.Instance, CancellationToken.None);

			Assert.AreEqual(2, exitCode);
			Assert.AreEqual(String.Empty, stdout.ToString());
		}

		async Task<List<string>> RunEchoAsync(string executable, string[] arguments)
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			byte[] key = AesTransport.CreateKey();
			string[] args =
			{
				"--sandbox", Path.Combine(_root.FullName, "sandbox"),
				"--shared", Path.Combine(_root.FullName, "shared"),
				"--cores", "7",
				"--signal-file", Path.Combine(_root.FullName, "terminate"),
			};
			StringReader stdin = new StringReader($"{Convert.ToHexString(key)}\n{(int)ComputeProtocol.Latest}\n");
			Pipe stdout = new Pipe();
			StreamWriter stdoutWriter = new StreamWriter(stdout.Writer.AsStream()) { AutoFlush = true };
			using StreamReader stdoutReader = new StreamReader(stdout.Reader.AsStream());

			Task<int> worker = WorkerCommand.RunAsync(args, stdin, stdoutWriter, NullLogger.Instance, cts.Token);

			string? portLine = await stdoutReader.ReadLineAsync(cts.Token);
			Assert.IsNotNull(portLine);
			StringAssert.StartsWith(portLine, "PORT ");
			int port = Int32.Parse(portLine.Substring(5), System.Globalization.CultureInfo.InvariantCulture);

			List<string> lines = new List<string>();
			using (Socket tcp = new Socket(SocketType.Stream, ProtocolType.Tcp))
			{
				await tcp.ConnectAsync(IPAddress.Loopback, port, cts.Token);
				await using TcpTransport tcpTransport = new TcpTransport(tcp);
				await using AesTransport aes = new AesTransport(tcpTransport, key);
				await using RemoteComputeSocket socket = new RemoteComputeSocket(aes, ComputeProtocol.Latest, NullLogger.Instance);

				using (AgentMessageChannel channel = socket.CreateAgentMessageChannel(0, 4 * 1024 * 1024))
				{
					await channel.WaitForAttachAsync(cts.Token);
					await using (AgentManagedProcess process = await channel.ExecuteAsync(executable, arguments, null, null, cts.Token))
					{
						for (string? line; (line = await process.ReadLineAsync(cts.Token)) != null;)
						{
							lines.Add(line);
						}
						Assert.AreEqual(0, await process.WaitForExitAsync(cts.Token));
					}
					await channel.CloseAsync(cts.Token);
				}
				await socket.CloseAsync(cts.Token);
			}

			Assert.AreEqual(0, await worker.WaitAsync(cts.Token));
			return lines;
		}
	}
}
