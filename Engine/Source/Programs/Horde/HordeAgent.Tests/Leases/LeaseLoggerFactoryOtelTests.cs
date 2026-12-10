// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.IO;
using System.Threading.Tasks;
using EpicGames.Core;
using EpicGames.Horde.Utilities;
using HordeAgent.Leases;
using HordeAgent.Tests.Services;
using HordeAgent.Utility;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using OpenTelemetry;
using OpenTelemetry.Logs;

namespace HordeAgent.Tests.Leases;

/// <summary>
/// Snapshot of a single exported log record with data captured at export time.
/// </summary>
sealed class CapturedLogRecord
{
	public string? Body { get; init; }
	public Dictionary<string, object?> ScopeAttrs { get; init; } = new();
}

/// <summary>
/// In-memory exporter that captures log records at export time, avoiding pool-reuse issues.
/// </summary>
sealed class CapturingLogRecordExporter : BaseExporter<LogRecord>
{
	readonly ICollection<CapturedLogRecord> _sink;

	public CapturingLogRecordExporter(ICollection<CapturedLogRecord> sink) => _sink = sink;

	public override ExportResult Export(in Batch<LogRecord> batch)
	{
		foreach (LogRecord record in batch)
		{
			Dictionary<string, object?> scopeAttrs = new();
			record.ForEachScope((scope, state) =>
			{
				foreach (KeyValuePair<string, object?> kvp in scope)
				{
					state[kvp.Key] = kvp.Value;
				}
			}, scopeAttrs);

			_sink.Add(new CapturedLogRecord
			{
				Body = record.Body,
				ScopeAttrs = scopeAttrs,
			});
		}
		return ExportResult.Success;
	}
}

[TestClass]
public sealed class LeaseLoggerFactoryOtelTests
{
	static TestOptionsMonitor<AgentSettings> CreateSettings(bool enableLeaseOtelExport)
	{
		AgentSettings settings = new()
		{
			OpenTelemetry = new OpenTelemetrySettings
			{
				Enabled = enableLeaseOtelExport,
				ServiceName = "horde-agent",
				EnableLeaseOtelExport = enableLeaseOtelExport,
				LeaseServiceName = "horde-lease",
			}
		};
		return new TestOptionsMonitor<AgentSettings>(settings);
	}

	static (ILoggerFactory loggerFactory, List<CapturedLogRecord> records) BuildLeaseFactoryWithCapture()
	{
		List<CapturedLogRecord> records = new();
		ILoggerFactory loggerFactory = LoggerFactory.Create(builder =>
		{
			builder.AddOpenTelemetry(options =>
			{
				options.IncludeScopes = true;
				options.IncludeFormattedMessage = true;
				options.ParseStateValues = true;
				options.SetResourceBuilder(OpenTelemetryHelper.BuildResourceBuilder(
					new OpenTelemetrySettings { ServiceName = "horde-agent", Enabled = true },
					serviceNameOverride: "horde-lease"));
				options.AddProcessor(new SimpleLogRecordExportProcessor(new CapturingLogRecordExporter(records)));
			});
		});
		return (loggerFactory, records);
	}

	static DirectoryReference CreateTempLogsDir()
	{
		DirectoryReference logDir = new(Path.Join(Path.GetTempPath(), Path.GetRandomFileName()));
		DirectoryReference.CreateDirectory(logDir);
		return logDir;
	}

	[TestMethod]
	public async Task EnableLeaseOtelExportFalse_AttachesNoOtelProviderAsync()
	{
		TestOptionsMonitor<AgentSettings> settings = CreateSettings(enableLeaseOtelExport: false);
		DirectoryReference logDir = CreateTempLogsDir();
		settings.CurrentValue.LogsDir = logDir;
		try
		{
			await using LeaseLoggerFactory factory = new(settings, NullLoggerFactory.Instance.CreateLogger<LeaseLoggerFactory>());
			Assert.IsFalse(factory.IsLeaseOtelExportEnabled);
		}
		finally
		{
			DirectoryReference.Delete(logDir, bRecursive: true);
		}
	}

	[TestMethod]
	public async Task EnableLeaseOtelExportTrue_AttachesOtelProviderAsync()
	{
		TestOptionsMonitor<AgentSettings> settings = CreateSettings(enableLeaseOtelExport: true);
		DirectoryReference logDir = CreateTempLogsDir();
		settings.CurrentValue.LogsDir = logDir;
		try
		{
			await using LeaseLoggerFactory factory = new(settings, NullLoggerFactory.Instance.CreateLogger<LeaseLoggerFactory>());
			Assert.IsTrue(factory.IsLeaseOtelExportEnabled);
		}
		finally
		{
			DirectoryReference.Delete(logDir, bRecursive: true);
		}
	}

	[TestMethod]
	public void SharedLoggerProvider_SurvivesPerLeaseFactoryDisposal()
	{
		(ILoggerFactory shared, List<CapturedLogRecord> records) = BuildLeaseFactoryWithCapture();
		try
		{
			ILoggerFactory perLease1 = LoggerFactory.Create(b => b.AddProvider(new Logging.SharedLoggerProvider(shared)));
			perLease1.CreateLogger("test").LogInformation("first");
			perLease1.Dispose();

			ILoggerFactory perLease2 = LoggerFactory.Create(b => b.AddProvider(new Logging.SharedLoggerProvider(shared)));
			perLease2.CreateLogger("test").LogInformation("second");
			perLease2.Dispose();
		}
		finally
		{
			shared.Dispose();
		}

		Assert.AreEqual(2, records.Count);
		Assert.AreEqual("first", records[0].Body);
		Assert.AreEqual("second", records[1].Body);
	}

	[TestMethod]
	public void BeginScope_AttributesAppearOnExportedRecord()
	{
		(ILoggerFactory shared, List<CapturedLogRecord> records) = BuildLeaseFactoryWithCapture();
		try
		{
			using ILoggerFactory perLease = LoggerFactory.Create(b => b.AddProvider(new Logging.SharedLoggerProvider(shared)));
			ILogger logger = perLease.CreateLogger("test");
			using (logger.BeginScope(new Dictionary<string, object?>
			{
				["horde.agent.id"] = "agent-1",
				["horde.lease.id"] = "lease-1",
				["horde.lease.type"] = "TestType",
			}))
			using (logger.BeginScope(new Dictionary<string, object?>
			{
				["horde.lease.log_id"] = "log-1",
			}))
			{
				logger.LogInformation("scoped");
			}
		}
		finally
		{
			shared.Dispose();
		}

		Assert.AreEqual(1, records.Count);
		Dictionary<string, object?> scopeAttrs = records[0].ScopeAttrs;

		Assert.AreEqual("agent-1", scopeAttrs["horde.agent.id"]);
		Assert.AreEqual("lease-1", scopeAttrs["horde.lease.id"]);
		Assert.AreEqual("TestType", scopeAttrs["horde.lease.type"]);
		Assert.AreEqual("log-1", scopeAttrs["horde.lease.log_id"]);
	}
}
