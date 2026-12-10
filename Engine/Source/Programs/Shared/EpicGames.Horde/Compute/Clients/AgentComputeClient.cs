// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using EpicGames.Core;
using EpicGames.Horde.Compute.Transports;
using Microsoft.Extensions.Logging;

namespace EpicGames.Horde.Compute.Clients
{
	/// <summary>
	/// Options controlling the behaviour of a locally spawned compute worker subprocess.
	/// Used by <see cref="AgentComputeClient"/> to forward capability-enabling settings
	/// (container engine, Wine) that would otherwise be picked up from agent settings on
	/// the production path. Designed so new fields can be added without churning
	/// <see cref="AgentComputeClient"/>'s constructor signature.
	/// </summary>
	public sealed record class ComputeWorkerOptions
	{
		/// <summary>
		/// Path to the container engine executable (e.g. <c>/usr/bin/docker</c> or <c>/usr/bin/podman</c>).
		/// When null, container execution is disabled for tasks handled by the spawned worker.
		/// </summary>
		public string? ContainerEngineExecutablePath { get; init; }

		/// <summary>
		/// Path to the Wine executable. When null, Wine-wrapped execution is disabled for tasks
		/// handled by the spawned worker.
		/// </summary>
		public string? WineExecutablePath { get; init; }
	}

	/// <summary>
	/// Runs a local Horde Agent process to process compute requests without communicating with a server
	/// </summary>
	public sealed class AgentComputeClient : IComputeClient
	{
		private static readonly ClusterId s_cluster = new("_agent");

		class LeaseImpl : IComputeLease
		{
			readonly IAsyncEnumerator<RemoteComputeSocket> _source;

			/// <inheritdoc/>
			public ClusterId Cluster { get; } = s_cluster;

			/// <inheritdoc/>
			public IReadOnlyList<string> Properties { get; } = [];

			/// <inheritdoc/>
			public IReadOnlyDictionary<string, int> AssignedResources => new Dictionary<string, int>();

			/// <inheritdoc/>
			public RemoteComputeSocket Socket => _source.Current;

			/// <inheritdoc/>
			public string Ip => "127.0.0.1";

			/// <inheritdoc/>
			public UbaConfig? Uba => null;

			/// <inheritdoc/>
			public ConnectionMode ConnectionMode => ConnectionMode.Direct;

			/// <inheritdoc/>
			public IReadOnlyDictionary<string, ConnectionMetadataPort> Ports => new Dictionary<string, ConnectionMetadataPort>();

			public LeaseImpl(IAsyncEnumerator<RemoteComputeSocket> source) => _source = source;

			/// <inheritdoc/>
			public async ValueTask DisposeAsync()
			{
				await _source.MoveNextAsync();
				await _source.DisposeAsync();
			}

			/// <inheritdoc/>
			public ValueTask CloseAsync(CancellationToken cancellationToken) => Socket.CloseAsync(cancellationToken);
		}

		readonly string _hordeAgentAssembly;
		readonly int _port;
		readonly ComputeWorkerOptions _workerOptions;
		readonly ILogger _logger;

		/// <summary>
		/// Constructor
		/// </summary>
		/// <param name="hordeAgentAssembly">Path to the Horde Agent assembly</param>
		/// <param name="port">Loopback port to connect on</param>
		/// <param name="logger">Factory for logger instances</param>
		/// <param name="workerOptions">Optional settings forwarded to the spawned compute worker subprocess, e.g. container engine path</param>
		public AgentComputeClient(string hordeAgentAssembly, int port, ILogger logger, ComputeWorkerOptions? workerOptions = null)
		{
			_hordeAgentAssembly = hordeAgentAssembly;
			_port = port;
			_workerOptions = workerOptions ?? new ComputeWorkerOptions();
			_logger = logger;
		}

		/// <inheritdoc/>
		public Task<ClusterId> GetClusterAsync(Requirements? requirements, string? requestId, ConnectionMetadataRequest? connection, ILogger logger, CancellationToken cancellationToken = default)
		{
			return Task.FromResult(s_cluster);
		}

		/// <inheritdoc/>
		public async Task<IComputeLease?> TryAssignWorkerAsync(ClusterId? clusterId, Requirements? requirements, string? requestId, ConnectionMetadataRequest? connection, bool? useUbaCache, ILogger logger, CancellationToken cancellationToken)
		{
			logger.LogInformation("** CLIENT **");
			logger.LogInformation("Launching {Path} to handle remote", _hordeAgentAssembly);

			// The connection logic is an async enumerator that returns the socket, then shuts down.
			IAsyncEnumerator<RemoteComputeSocket> source = ConnectAsync(logger, cancellationToken).GetAsyncEnumerator(cancellationToken);
			if (!await source.MoveNextAsync())
			{
				await source.DisposeAsync();
				return null;
			}

			return new LeaseImpl(source);
		}

		/// <inheritdoc/>
		public Task DeclareResourceNeedsAsync(ClusterId clusterId, string pool, Dictionary<string, int> resourceNeeds, CancellationToken cancellationToken = default)
		{
			return Task.CompletedTask;
		}

		/// <inheritdoc/>
		public Task<UbaConfig> AllocateUbaCacheServerAsync(ClusterId clusterId, CancellationToken cancellationToken = default)
		{
			throw new System.NotImplementedException();
		}

		async IAsyncEnumerable<RemoteComputeSocket> ConnectAsync(ILogger logger, [EnumeratorCancellation] CancellationToken cancellationToken)
		{
			using Socket listener = new(SocketType.Stream, ProtocolType.IP);
			listener.Bind(new IPEndPoint(IPAddress.Loopback, _port));
			listener.Listen();

			await using BackgroundTask agentTask = BackgroundTask.StartNew(ctx => RunAgentAsync(_hordeAgentAssembly, _port, _workerOptions, logger, ctx));
			using Socket tcpSocket = await listener.AcceptAsync(cancellationToken);

			await using TcpTransport tcpTransport = new(tcpSocket);
			await using RemoteComputeSocket socket = new(tcpTransport, ComputeProtocol.Latest, _logger);
			yield return socket;

			await socket.CloseAsync(cancellationToken);
		}

		static async Task RunAgentAsync(string hordeAgentAssembly, int port, ComputeWorkerOptions workerOptions, ILogger logger, CancellationToken cancellationToken)
		{
			List<string> arguments = [hordeAgentAssembly, "computeworker", $"-port={port}"];
			if (!String.IsNullOrEmpty(workerOptions.ContainerEngineExecutablePath))
			{
				arguments.Add($"-ContainerEngineExecutablePath={workerOptions.ContainerEngineExecutablePath}");
			}
			if (!String.IsNullOrEmpty(workerOptions.WineExecutablePath))
			{
				arguments.Add($"-WineExecutablePath={workerOptions.WineExecutablePath}");
			}

			using ManagedProcessGroup group = new();
			if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
			{
				using ManagedProcess process = new(group, "dotnet", CommandLineArguments.Join(arguments), null, null, ProcessPriorityClass.Normal);

				string? line;
				while ((line = await process.ReadLineAsync(cancellationToken)) != null)
				{
					logger.LogInformation("Output: {Line}", line);
				}

				await process.WaitForExitAsync(cancellationToken);
			}
			else
			{
				using Process process = new();
				process.StartInfo.FileName = "dotnet";
				foreach (string argument in arguments)
				{
					process.StartInfo.ArgumentList.Add(argument);
				}
				process.StartInfo.UseShellExecute = true;
				process.Start();

				await process.WaitForExitAsync(cancellationToken);
			}
		}
	}
}
