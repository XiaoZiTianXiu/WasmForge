// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Jobs;
using EpicGames.Horde.Logs;
using EpicGames.Horde.Utilities;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using OpenTelemetry.Logs;

namespace JobDriver.Utility
{
	/// <summary>
	/// Default <see cref="IJobStepLoggerFactory"/>. When OTel settings are supplied this also owns the
	/// dedicated OTel-only logging pipeline (a separate <see cref="ServiceProvider"/> with its own
	/// <see cref="ILoggerFactory"/>) used to fan step content out to the OpenTelemetry collector without
	/// going via stdout. The pipeline bypasses stdout because the parent agent reparses driver stdout and
	/// forwards it to <see cref="IServerLogger"/>; routing OTel through stdout would double-upload.
	/// </summary>
	public sealed class JobStepLoggerFactory : IJobStepLoggerFactory
	{
#pragma warning disable CA2213 // owned transitively via _serviceProvider
		readonly ServiceProvider? _serviceProvider;
		readonly ILoggerFactory? _otelLoggerFactory;
#pragma warning restore CA2213

		/// <summary>
		/// Underlying OTel logger provider, exposed so callers can flush at process shutdown. Null when
		/// OTel export is disabled.
		/// </summary>
		public LoggerProvider? OtelLoggerProvider { get; }

		/// <summary>
		/// Constructor. Pass non-null <paramref name="otelSettings"/> to enable OTel export of step content.
		/// </summary>
		/// <param name="otelSettings">OTel settings; null disables the OTel pipeline.</param>
		/// <param name="serviceNameOverride">Optional service name override applied to the OTel resource.</param>
		public JobStepLoggerFactory(OpenTelemetrySettings? otelSettings = null, string? serviceNameOverride = null)
		{
			if (otelSettings == null)
			{
				return;
			}

			ServiceCollection services = new();
			services.AddLogging(builder =>
			{
				// Forward every level the server pipe sees; matches JobStepLogger's unconditional fan-out to
				// IServerLogger, so the OTel pipe receives whatever the Horde server receives. Level filtering
				// is the Collector's responsibility.
				builder.SetMinimumLevel(LogLevel.Trace);
				builder.AddOpenTelemetry(options => OpenTelemetryHelper.ConfigureOtelLoggerOptions(options, otelSettings, serviceNameOverride));
			});
			_serviceProvider = services.BuildServiceProvider();
			_otelLoggerFactory = _serviceProvider.GetRequiredService<ILoggerFactory>();
			OtelLoggerProvider = _serviceProvider.GetRequiredService<LoggerProvider>();
		}

		/// <inheritdoc/>
		public JobStepLogger Create(IHordeClient hordeClient, AgentId agentId, JobId jobId, JobStepBatchId batchId, LogId batchLogId, JobStepId stepId, LogId stepLogId, string stepName, bool? warnings, LogLevel outputLevel, ILogger localLogger, ILogger internalLogger)
		{
			return new JobStepLogger(hordeClient, agentId, jobId, batchId, batchLogId, stepId, stepLogId, stepName, warnings, outputLevel, localLogger, internalLogger, _otelLoggerFactory);
		}

		/// <inheritdoc/>
		public ValueTask DisposeAsync() => _serviceProvider?.DisposeAsync() ?? ValueTask.CompletedTask;
	}
}
