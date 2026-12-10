// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Horde.Agents.Leases;
using EpicGames.Horde.Utilities;
using HordeAgent.Utility;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;

namespace HordeAgent.Leases
{
	/// <summary>
	/// Creates local log files for leases executed on this agent
	/// </summary>
	sealed class LeaseLoggerFactory : IAsyncDisposable
	{
		static TimeSpan MaxAge { get; } = TimeSpan.FromDays(3.0);

		readonly IOptionsMonitor<AgentSettings> _settings;
		readonly DirectoryReference _logDir;
		readonly BackgroundTask _backgroundTask;
		readonly ILogger _logger;
		readonly ILoggerFactory? _otelLoggerFactory;

		/// <summary>
		/// Constructor
		/// </summary>
		public LeaseLoggerFactory(IOptionsMonitor<AgentSettings> settings, ILogger<LeaseLoggerFactory> logger)
		{
			_settings = settings;
			_logDir = DirectoryReference.Combine(settings.CurrentValue.LogsDir, "Leases");
			_logger = logger;
			_backgroundTask = BackgroundTask.StartNew(BackgroundCleanupAsync);

			OpenTelemetrySettings otelSettings = settings.CurrentValue.OpenTelemetry;
			if (otelSettings.Enabled && otelSettings.EnableLeaseOtelExport)
			{
				try
				{
					_otelLoggerFactory = LoggerFactory.Create(builder =>
					{
						// Forward trace level and up; level filtering is the OTel Collector's responsibility.
						builder.SetMinimumLevel(LogLevel.Trace);
						builder.AddOpenTelemetry(options => OpenTelemetryHelper.ConfigureOtelLoggerOptions(options, otelSettings, serviceNameOverride: otelSettings.LeaseServiceName));
					});
				}
				catch (Exception ex)
				{
					_logger.LogWarning(ex, "Unable to enable lease OTel export: {Message}", ex.Message);
				}
			}
		}

		/// <summary>
		/// True if a dedicated OTel logger factory was wired up for lease-scoped export. Test hook.
		/// </summary>
		internal bool IsLeaseOtelExportEnabled => _otelLoggerFactory != null;

		/// <inheritdoc/>
		public async ValueTask DisposeAsync()
		{
			await _backgroundTask.DisposeAsync();
			_otelLoggerFactory?.Dispose();
		}

		/// <summary>
		/// Remove all log files older than the given time
		/// </summary>
		public void Cleanup(TimeSpan maxAge)
		{
			try
			{
				DirectoryInfo directoryInfo = _logDir.ToDirectoryInfo();
				if (directoryInfo.Exists)
				{
					DateTime cleanTimeUtc = DateTime.UtcNow - maxAge;
					foreach (FileInfo fileInfo in _logDir.ToDirectoryInfo().EnumerateFiles())
					{
						if (fileInfo.LastWriteTimeUtc < cleanTimeUtc)
						{
							try
							{
								fileInfo.Delete();
							}
							catch (Exception ex)
							{
								// A lease log file still locked well past its max age is a leading "stuck lease"
								// signal: the per-lease logger is only released when the lease handler returns, so
								// a file held open this long means a lease task is still wedged. Surface it at
								// Warning with the lease id (the filename stem) and age rather than swallowing it.
								string leaseId = Path.GetFileNameWithoutExtension(fileInfo.Name);
								double ageDays = (DateTime.UtcNow - fileInfo.LastWriteTimeUtc).TotalDays;
								_logger.LogWarning(ex, "Lease log file for lease {LeaseId} is still locked after {AgeDays:F1} days and could not be deleted (possible stuck lease): {File}", leaseId, ageDays, fileInfo.FullName);
							}
						}
					}
				}
			}
			catch (Exception ex)
			{
				_logger.LogInformation(ex, "Error deleting log file in {Dir}: {Message}", _logDir, ex.Message);
			}
		}

		class LoggerProvider : ILoggerProvider
		{
			readonly ILogger _logger;

			public LoggerProvider(ILogger logger)
				=> _logger = logger;

			public ILogger CreateLogger(string categoryName)
				=> _logger;

			public void Dispose() { }
		}

		/// <summary>
		/// Create a new logger factory for the given lease id
		/// </summary>
		public ILoggerFactory CreateLoggerFactory(LeaseId leaseId)
		{
			return LoggerFactory.Create(builder =>
			{
				builder.AddProvider(Logging.CreateFileLoggerProvider(_logDir, leaseId.ToString()));
				if (_settings.CurrentValue.WriteStepOutputToLogger)
				{
					builder.AddProvider(new LoggerProvider(_logger));
				}
				if (_otelLoggerFactory != null)
				{
					builder.AddProvider(new Logging.SharedLoggerProvider(_otelLoggerFactory));
				}
			});
		}

		async Task BackgroundCleanupAsync(CancellationToken cancellationToken)
		{
			while (!cancellationToken.IsCancellationRequested)
			{
				Cleanup(MaxAge);
				await Task.Delay(TimeSpan.FromHours(1.0), cancellationToken);
			}
		}
	}
}
