// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Runtime.InteropServices;
using Microsoft.Extensions.Logging;
using UBACloud.Agent;
using UBACloud.Commands;

namespace UBACloud
{
	/// <summary>
	/// Entry point dispatching to the serve, agent and worker subcommands.
	/// </summary>
	public static class Program
	{
		/// <summary>
		/// Process entry point.
		/// </summary>
		public static Task<int> Main(string[] args) => RunAsync(args, Console.Error);

		/// <summary>
		/// Runs the subcommand named by the first argument; prints usage and returns 2 for anything else.
		/// </summary>
		public static Task<int> RunAsync(string[] args, TextWriter error)
		{
			string? command = args.Length > 0 ? args[0] : null;
			switch (command)
			{
				case "serve":
					return ServeCommand.RunAsync(args.Skip(1).ToArray(), error);
				case "agent":
					return RunAgentAsync(args[1..], error);
				case "worker":
					return RunWorkerAsync(args[1..]);
				default:
					error.WriteLine("usage: ubacloud serve|agent|worker [options]");
					return Task.FromResult(2);
			}
		}

		static async Task<int> RunAgentAsync(string[] args, TextWriter error)
		{
			using ILoggerFactory loggerFactory = CreateLoggerFactory();
			ILogger logger = loggerFactory.CreateLogger("ubacloud.agent");
			using CancellationTokenSource cts = new CancellationTokenSource();
			using PosixSignalRegistration sigterm = PosixSignalRegistration.Create(PosixSignal.SIGTERM, ctx => Stop(ctx, cts));
			using PosixSignalRegistration sigint = PosixSignalRegistration.Create(PosixSignal.SIGINT, ctx => Stop(ctx, cts));
			using HttpClient httpClient = new HttpClient { Timeout = TimeSpan.FromSeconds(30) };
			ComputeListener? listener = null;
			try
			{
				return await AgentCommand.RunAsync(args, options => listener = new ComputeListener(options, TimeProvider.System, logger), httpClient, TimeProvider.System, error, logger, cts.Token);
			}
			finally
			{
				if (listener != null)
				{
					await listener.DisposeAsync();
				}
			}
		}

		static async Task<int> RunWorkerAsync(string[] args)
		{
			using ILoggerFactory loggerFactory = CreateLoggerFactory();
			return await WorkerCommand.RunAsync(args, Console.In, Console.Out, loggerFactory.CreateLogger("ubacloud.worker"), CancellationToken.None);
		}

		// Stdout of the worker carries the PORT line to the agent, so every log line goes to stderr.
		static ILoggerFactory CreateLoggerFactory()
			=> LoggerFactory.Create(builder => builder.AddSimpleConsole(o => o.SingleLine = true).AddConsole(o => o.LogToStandardErrorThreshold = LogLevel.Trace));

		static void Stop(PosixSignalContext context, CancellationTokenSource cts)
		{
			context.Cancel = true;
			cts.Cancel();
		}
	}
}
