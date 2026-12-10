// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Net.Http.Json;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using EpicGames.Core;
using EpicGames.Horde;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Common;
using EpicGames.Horde.Compute;
using EpicGames.Horde.Compute.Clients;
using EpicGames.Horde.Compute.Transports;
using EpicGames.Horde.Storage;
using EpicGames.Horde.Storage.Bundles;
using EpicGames.Horde.Storage.Nodes;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace UBACloud.Tests.EndToEnd
{
	/// <summary>
	/// The whole chain on one machine: the Horde client code UBT uses, the broker on Kestrel, two agents with real worker processes.
	/// </summary>
	[TestClass]
	[OSCondition(OperatingSystems.Linux, IgnoreMessage = "The helper agent runs on the Linux helper VMs only.")]
	public class ContractTests
	{
		static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(90);

		const string CppRequest = """
			{"requirements":{"condition":"(OSFamily == 'Windows' || WineEnabled == 'true')","exclusive":true},
			 "connection":{"modePreference":"direct","encryption":"aes","ports":{"UbaPort":7001,"UbaProxyPort":7002}}}
			""";

		static readonly JsonSerializerOptions s_horde = CreateHordeOptions();

		static JsonSerializerOptions CreateHordeOptions()
		{
			JsonSerializerOptions options = new JsonSerializerOptions();
			HordeHttpRequest.ConfigureJsonSerializer(options);
			return options;
		}

		// What UBAHordeSession sends for a Linux helper.
		static Requirements UbtRequirements() => new Requirements(Condition.Parse("OSFamily == 'Linux'")) { Exclusive = true };

		// The README's [Uba.Provider.Horde] section: UbaPool=ubacloud, no condition.
		static Requirements ReadmeRequirements() => new Requirements { Pool = "ubacloud", Exclusive = true };

		static ConnectionMetadataRequest UbtConnection() => new ConnectionMetadataRequest
		{
			Ports = new Dictionary<string, int> { ["UbaPort"] = 7001 },
			InactivityTimeoutMs = 90000,
		};

		static string RequestId() => $"{Guid.NewGuid()}-worker-0";

		static string LeaseIdOf(IComputeLease lease)
			=> lease.Properties.Single(x => x.StartsWith($"{KnownPropertyNames.LeaseId}=", StringComparison.Ordinal)).Split('=', 2)[1];

		static async Task<List<string>> EchoAsync(AgentMessageChannel channel, CancellationToken cancellationToken)
		{
			List<string> lines = new List<string>();
			await using AgentManagedProcess process = await channel.ExecuteAsync("/bin/echo", new[] { "Listening on" }, null, null, cancellationToken);
			for (string? line; (line = await process.ReadLineAsync(cancellationToken)) != null;)
			{
				lines.Add(line);
			}
			Assert.AreEqual(0, await process.WaitForExitAsync(cancellationToken));
			return lines;
		}

		static async Task<BlobLocator> WriteOneFileBundleAsync(BundleStorageNamespace storage, string name, byte[] data, CancellationToken cancellationToken)
		{
			await using IBlobWriter writer = storage.CreateBlobWriter(cancellationToken: cancellationToken);
			using ChunkedDataWriter chunked = new ChunkedDataWriter(writer, new ChunkingOptions());
			ChunkedData content = await chunked.CreateAsync(data, cancellationToken);
			DirectoryNode root = new DirectoryNode();
			root.AddFile(name, FileEntryFlags.None, content);
			IHashedBlobRef<DirectoryNode> rootRef = await writer.WriteBlobAsync(root, cancellationToken: cancellationToken);
			await writer.FlushAsync(cancellationToken);
			return rootRef.GetLocator();
		}

		[TestMethod]
		[Timeout(120000, CooperativeCancellation = true)]
		public async Task Ubt_client_leases_attaches_uploads_and_executes()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			await using BrokerAgentFixture fixture = await BrokerAgentFixture.StartAsync(cts.Token);
			using HttpClient http = fixture.DeveloperClient(await fixture.DeveloperTokenAsync("alice", 4, cts.Token));
			using ServerComputeClient client = new ServerComputeClient(http, NullLogger.Instance);

			IComputeLease? none = await client.TryAssignWorkerAsync(new ClusterId("default"), UbtRequirements(), RequestId(), UbtConnection(), false, NullLogger.Instance, cts.Token);
			Assert.IsNull(none);

			int h1Port = await fixture.StartAgentAsync("h1", cts.Token);
			await fixture.WaitForStatesAsync("Idle", 1, cts.Token);

			await using IComputeLease? lease = await client.TryAssignWorkerAsync(new ClusterId("default"), UbtRequirements(), RequestId(), UbtConnection(), false, NullLogger.Instance, cts.Token);
			Assert.IsNotNull(lease);
			Assert.AreEqual(h1Port, lease.Ports[ConnectionMetadataPort.ComputeId].Port);
			Assert.AreEqual("127.0.0.1", lease.Ip);
			Assert.AreEqual(7001, lease.Ports["UbaPort"].AgentPort);

			byte[] data = Encoding.UTF8.GetBytes("ubacloud end to end");
			List<string> output;
			using (AgentMessageChannel channel = lease.Socket.CreateAgentMessageChannel(0, 4 * 1024 * 1024))
			{
				await channel.WaitForAttachAsync(cts.Token);
				BundleStorageNamespace storage = BundleStorageNamespace.CreateInMemory(NullLogger.Instance);
				await channel.UploadFilesAsync("", await WriteOneFileBundleAsync(storage, "hello.txt", data, cts.Token), storage.Backend, cts.Token);
				CollectionAssert.AreEqual(data, await File.ReadAllBytesAsync(Path.Combine(fixture.SandboxOf("h1"), "hello.txt"), cts.Token));

				output = await EchoAsync(channel, cts.Token);
				await channel.CloseAsync(cts.Token);
			}
			await lease.CloseAsync(cts.Token);

			CollectionAssert.AreEqual(new[] { "Listening on" }, output);
		}

		[TestMethod]
		[Timeout(120000, CooperativeCancellation = true)]
		public async Task Cpp_shaped_lease_attaches_and_forks_channel_100()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			await using BrokerAgentFixture fixture = await BrokerAgentFixture.StartAsync(cts.Token);
			int port = await fixture.StartAgentAsync("h1", cts.Token);
			await fixture.WaitForStatesAsync("Idle", 1, cts.Token);
			using HttpClient http = fixture.DeveloperClient(await fixture.DeveloperTokenAsync("bob", 4, cts.Token));

			HttpResponseMessage response = await http.PostAsync("api/v2/compute/default", new StringContent(CppRequest, Encoding.UTF8, "application/json"), cts.Token);
			Assert.AreEqual(HttpStatusCode.OK, response.StatusCode, await response.Content.ReadAsStringAsync(cts.Token));
			AssignComputeResponse? assign = await response.Content.ReadFromJsonAsync<AssignComputeResponse>(s_horde, cts.Token);
			Assert.IsNotNull(assign);
			Assert.AreEqual(0, assign.Protocol);
			Assert.AreEqual(Encryption.Aes, assign.Encryption);
			Assert.AreEqual(64, assign.Key.Length);
			Assert.AreEqual(7001, assign.Ports["UbaPort"].AgentPort);
			Assert.AreEqual(7002, assign.Ports["UbaProxyPort"].AgentPort);
			Assert.AreEqual(port, assign.Port);

			using Socket socket = new Socket(SocketType.Stream, ProtocolType.Tcp);
			await socket.ConnectAsync(assign.Ip, assign.Port, cts.Token);
			await socket.SendMessageAsync(Convert.FromHexString(assign.Nonce), SocketFlags.None, cts.Token);
			await using TcpTransport tcp = new TcpTransport(socket);
			await using AesTransport aes = new AesTransport(tcp, Convert.FromHexString(assign.Key));
			await using RemoteComputeSocket compute = new RemoteComputeSocket(aes, (ComputeProtocol)assign.Protocol, NullLogger.Instance);

			List<string> output;
			using (AgentMessageChannel channel = compute.CreateAgentMessageChannel(0, 4 * 1024 * 1024))
			{
				await channel.WaitForAttachAsync(cts.Token);
				using AgentMessageChannel forked = compute.CreateAgentMessageChannel(100, 4 * 1024 * 1024);
				await channel.ForkAsync(100, 4 * 1024 * 1024, cts.Token);
				await forked.WaitForAttachAsync(cts.Token);

				output = await EchoAsync(forked, cts.Token);
				await forked.CloseAsync(cts.Token);
				await channel.CloseAsync(cts.Token);
			}
			await compute.CloseAsync(cts.Token);

			CollectionAssert.AreEqual(new[] { "Listening on" }, output);
		}

		[TestMethod]
		[Timeout(120000, CooperativeCancellation = true)]
		public async Task Fifty_parallel_assigns_two_helpers_two_leases()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			await using BrokerAgentFixture fixture = await BrokerAgentFixture.StartAsync(cts.Token);
			await fixture.StartAgentAsync("h1", cts.Token);
			await fixture.StartAgentAsync("h2", cts.Token);
			await fixture.WaitForStatesAsync("Idle", 2, cts.Token);
			// The cap is above 50 so only helper availability limits the grants.
			using HttpClient http = fixture.DeveloperClient(await fixture.DeveloperTokenAsync("carol", 100, cts.Token));
			using ServerComputeClient client = new ServerComputeClient(http, NullLogger.Instance);

			IComputeLease?[] leases = await Task.WhenAll(Enumerable.Range(0, 50).Select(_ =>
				client.TryAssignWorkerAsync(new ClusterId("default"), ReadmeRequirements(), RequestId(), UbtConnection(), false, NullLogger.Instance, cts.Token)));
			try
			{
				IComputeLease[] granted = leases.OfType<IComputeLease>().ToArray();
				Assert.AreEqual(2, granted.Length);
				CollectionAssert.AreEquivalent(fixture.ComputePorts.ToArray(), granted.Select(x => x.Ports[ConnectionMetadataPort.ComputeId].Port).ToArray());
			}
			finally
			{
				foreach (IComputeLease? lease in leases)
				{
					if (lease != null)
					{
						await lease.DisposeAsync();
					}
				}
			}
		}

		[TestMethod]
		[Timeout(120000, CooperativeCancellation = true)]
		public async Task Restarted_broker_rebuilds_from_heartbeats()
		{
			using CancellationTokenSource cts = new CancellationTokenSource(s_timeout);
			await using BrokerAgentFixture fixture = await BrokerAgentFixture.StartAsync(cts.Token);
			await fixture.StartAgentAsync("h1", cts.Token);
			await fixture.StartAgentAsync("h2", cts.Token);
			await fixture.WaitForStatesAsync("Idle", 2, cts.Token);
			string token = await fixture.DeveloperTokenAsync("dave", 4, cts.Token);
			using HttpClient http = fixture.DeveloperClient(token);
			using ServerComputeClient client = new ServerComputeClient(http, NullLogger.Instance);

			await using IComputeLease? first = await client.TryAssignWorkerAsync(new ClusterId("default"), UbtRequirements(), RequestId(), UbtConnection(), false, NullLogger.Instance, cts.Token);
			await using IComputeLease? second = await client.TryAssignWorkerAsync(new ClusterId("default"), UbtRequirements(), RequestId(), UbtConnection(), false, NullLogger.Instance, cts.Token);
			Assert.IsNotNull(first);
			Assert.IsNotNull(second);
			using AgentMessageChannel firstChannel = first.Socket.CreateAgentMessageChannel(0, 4 * 1024 * 1024);
			using AgentMessageChannel secondChannel = second.Socket.CreateAgentMessageChannel(0, 4 * 1024 * 1024);
			await firstChannel.WaitForAttachAsync(cts.Token);
			await secondChannel.WaitForAttachAsync(cts.Token);

			await fixture.RestartBrokerAsync(cts.Token);
			await fixture.WaitForStatesAsync("Leased", 2, cts.Token);

			CollectionAssert.AreEquivalent(new[] { LeaseIdOf(first), LeaseIdOf(second) }, fixture.LeaseIdsInBook().ToArray());
			using HttpClient after = fixture.DeveloperClient(token);
			HttpResponseMessage third = await after.PostAsJsonAsync("api/v2/compute/default", new AssignComputeRequest { Requirements = UbtRequirements(), Connection = UbtConnection(), Protocol = 2 }, s_horde, cts.Token);
			Assert.AreEqual(HttpStatusCode.ServiceUnavailable, third.StatusCode);
		}
	}
}
