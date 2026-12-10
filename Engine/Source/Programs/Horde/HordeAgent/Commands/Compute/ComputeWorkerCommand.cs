// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel;
using System.Globalization;
using System.Net;
using System.Net.Sockets;
using EpicGames.Core;
using EpicGames.Horde.Compute;
using EpicGames.Horde.Compute.Transports;
using Microsoft.Extensions.Logging;

namespace HordeAgent.Commands.Compute
{
	/// <summary>
	/// Helper command for hosting a local compute worker in a separate process
	/// </summary>
	[Command("computeworker", "Runs the agent as a local compute host, accepting incoming connections on the loopback adapter with a given port")]
	class ComputeWorkerCommand : Command
	{
		[CommandLine("-Port=")]
		[Description("Port to listen for connections on.")]
		int Port { get; set; } = 2000;

		[CommandLine("-ContainerEngineExecutablePath=")]
		[Description("Path to the container engine executable (e.g. /usr/bin/docker). If unset, container execution is disabled for the worker.")]
		string? ContainerEngineExecutablePath { get; set; }

		[CommandLine("-WineExecutablePath=")]
		[Description("Path to the Wine executable. If unset, Wine-wrapped execution is disabled for the worker.")]
		string? WineExecutablePath { get; set; }

		public override async Task<int> ExecuteAsync(ILogger logger)
		{
			logger.LogInformation("** WORKER **");

			using Socket tcpSocket = new Socket(SocketType.Stream, ProtocolType.IP);
			await tcpSocket.ConnectAsync(IPAddress.Loopback, Port);

			await using TcpTransport transport = new TcpTransport(tcpSocket);
			await using (RemoteComputeSocket socket = new RemoteComputeSocket(transport, ComputeProtocol.Latest, logger))
			{
				logger.LogInformation("Running worker...");

				DirectoryReference baseDir = AgentApp.DataDir;
				DirectoryReference sandboxDir = DirectoryReference.Combine(baseDir, "Sandbox");
				DirectoryReference sharedDir = DirectoryReference.Combine(baseDir, "Saved");
				DirectoryReference.CreateDirectory(sandboxDir);
				DirectoryReference.CreateDirectory(sharedDir);

				FileReference terminationSignalFile = FileReference.Combine(baseDir, ".horde-termination-signal");

				// Keep in sync with HordeAgent.Leases.Handlers.ComputeHandler; any new reserved UE_HORDE_*
				// key added there must be mirrored here so the loopback harness stays faithful.
				// String literals (not HordeEnvKeys) match the convention in ComputeHandler and
				// JobExecutor - see the HordeEnvKeys class comment for the deployment rationale.
				Dictionary<string, string?> envVars = new()
				{
					["UE_HORDE_SHARED_DIR"] = sharedDir.FullName,
					["UE_HORDE_TERMINATION_SIGNAL_FILE"] = terminationSignalFile.FullName,
					["UE_HORDE_CPU_COUNT"] = Convert.ToString(Environment.ProcessorCount, CultureInfo.InvariantCulture),
					["UE_HORDE_CPU_MULTIPLIER"] = Convert.ToString(1.0, CultureInfo.InvariantCulture),
				};

				AgentMessageHandler worker = new AgentMessageHandler(sandboxDir, envVars, false, WineExecutablePath, ContainerEngineExecutablePath, logger);
				await worker.RunAsync(socket, CancellationToken.None);
				logger.LogInformation("Worker complete");
				await socket.CloseAsync(CancellationToken.None);
			}

			logger.LogInformation("Stopping");
			return 0;
		}
	}
}
