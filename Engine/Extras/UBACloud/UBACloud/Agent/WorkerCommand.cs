// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Globalization;
using System.Net;
using System.Net.Sockets;
using CommandLine;
using EpicGames.Core;
using EpicGames.Horde.Compute;
using EpicGames.Horde.Compute.Transports;
using Microsoft.Extensions.Logging;

namespace UBACloud.Agent
{
	/// <summary>
	/// The <c>worker</c> subcommand: serves one lease on a loopback port that the agent relays to.
	/// Modelled on HordeAgent's <c>ComputeWorkerCommand</c> and <c>ComputeHandler</c>.
	/// </summary>
	public static class WorkerCommand
	{
		/// <summary>
		/// Fixed helper inactivity timeout (plan decision 5).
		/// </summary>
		public static readonly TimeSpan InactivityTimeout = TimeSpan.FromSeconds(90);

		/// <summary>
		/// Wrapper that runs Windows executables under Wine on helpers (plan decision 6).
		/// </summary>
		public const string DefaultWinePath = "/opt/ubacloud/bin/run-wine";

		sealed class Options
		{
			[Option("sandbox", Required = true)]
			public string Sandbox { get; set; } = String.Empty;

			[Option("shared", Required = true)]
			public string Shared { get; set; } = String.Empty;

			[Option("cores", Required = true)]
			public int Cores { get; set; }

			[Option("signal-file", Required = true)]
			public string SignalFile { get; set; } = String.Empty;

			[Option("wine")]
			public string Wine { get; set; } = DefaultWinePath;
		}

		/// <summary>
		/// Reads <c>keyHex\nprotocol\n</c> from <paramref name="input"/>, prints <c>PORT n</c> to <paramref name="output"/>,
		/// accepts one connection and runs the Horde agent message loop on it until the client closes it.
		/// </summary>
		/// <returns>0 when the client closed the socket, 2 for invalid arguments.</returns>
		public static async Task<int> RunAsync(IReadOnlyList<string> args, TextReader input, TextWriter output, ILogger logger, CancellationToken cancellationToken)
		{
			using Parser parser = new Parser(settings => settings.HelpWriter = null);
			if (parser.ParseArguments<Options>(args) is not Parsed<Options> parsed)
			{
				logger.LogError("usage: ubacloud worker --sandbox D --shared S --cores N --signal-file F [--wine P]");
				return 2;
			}
			Options options = parsed.Value;

			byte[] key = Convert.FromHexString(await input.ReadLineAsync(cancellationToken) ?? String.Empty);
			ComputeProtocol protocol = (ComputeProtocol)Int32.Parse(await input.ReadLineAsync(cancellationToken) ?? String.Empty, CultureInfo.InvariantCulture);

			DirectoryReference sandboxDir = new DirectoryReference(options.Sandbox);
			DirectoryReference.CreateDirectory(sandboxDir);
			DirectoryReference.CreateDirectory(new DirectoryReference(options.Shared));

			using Socket tcpSocket = await AcceptOneAsync(output, cancellationToken);

			using CancellationTokenSource cts = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
			await using TcpTransport tcpTransport = new TcpTransport(tcpSocket);
			await using AesTransport aesTransport = new AesTransport(tcpTransport, key);
			await using IdleTimeoutTransport idleTransport = new IdleTimeoutTransport(aesTransport, InactivityTimeout);
			await using BackgroundTask watchdog = BackgroundTask.StartNew(ctx => idleTransport.StartWatchdogTimerAsync(cts, logger, ctx));
			await using RemoteComputeSocket socket = new RemoteComputeSocket(idleTransport, protocol, logger);

			Dictionary<string, string?> envVars = new Dictionary<string, string?>
			{
				["UE_HORDE_SHARED_DIR"] = options.Shared,
				["UE_HORDE_TERMINATION_SIGNAL_FILE"] = options.SignalFile,
				["UE_HORDE_CPU_COUNT"] = options.Cores.ToString(CultureInfo.InvariantCulture),
				["UE_HORDE_CPU_MULTIPLIER"] = "1.0",
			};
			AgentMessageHandler handler = new AgentMessageHandler(sandboxDir, envVars, false, options.Wine, null, logger);
			await handler.RunAsync(socket, cts.Token);
			await socket.CloseAsync(cts.Token);
			return 0;
		}

		static async Task<Socket> AcceptOneAsync(TextWriter output, CancellationToken cancellationToken)
		{
			using Socket listener = new Socket(AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Tcp);
			listener.Bind(new IPEndPoint(IPAddress.Loopback, 0));
			listener.Listen(1);
			await output.WriteLineAsync($"PORT {((IPEndPoint)listener.LocalEndPoint!).Port}");
			await output.FlushAsync(cancellationToken);
			return await listener.AcceptAsync(cancellationToken);
		}
	}
}
