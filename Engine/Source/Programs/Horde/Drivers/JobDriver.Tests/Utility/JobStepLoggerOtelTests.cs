// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Diagnostics;
using System.Threading.Tasks;
using EpicGames.Horde;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Jobs;
using EpicGames.Horde.Logs;
using EpicGames.Horde.Utilities;
using JobDriver.Utility;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Moq;
using OpenTelemetry;
using OpenTelemetry.Logs;
using OpenTelemetry.Trace;

namespace JobDriver.Tests.Utility;

/// <summary>
/// Snapshot of a single exported log record with scope attributes captured at export time.
/// </summary>
sealed class CapturedLogRecord
{
	public string? Body { get; init; }
	public ActivityTraceId TraceId { get; init; }
	public ActivitySpanId SpanId { get; init; }
	public Dictionary<string, object?> ScopeAttrs { get; init; } = new();
}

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
				TraceId = record.TraceId,
				SpanId = record.SpanId,
				ScopeAttrs = scopeAttrs,
			});
		}
		return ExportResult.Success;
	}
}

[TestClass]
public sealed class JobStepLoggerOtelTests
{
	/// <summary>
	/// Build an isolated ILoggerFactory wired to an in-memory exporter, suitable for injecting into
	/// JobStepLogger so we can observe the records emitted on its OTel pipe.
	/// </summary>
	static (ILoggerFactory loggerFactory, List<CapturedLogRecord> records) BuildIsolatedOtelFactory()
	{
		List<CapturedLogRecord> records = new();
		ILoggerFactory loggerFactory = LoggerFactory.Create(builder =>
		{
			builder.SetMinimumLevel(LogLevel.Trace);
			builder.AddOpenTelemetry(options =>
			{
				options.IncludeScopes = true;
				options.IncludeFormattedMessage = true;
				options.ParseStateValues = true;
				options.AddProcessor(new SimpleLogRecordExportProcessor(new CapturingLogRecordExporter(records)));
			});
		});
		return (loggerFactory, records);
	}

	/// <summary>
	/// Returns a minimal <see cref="IHordeClient"/> whose <c>CreateServerLogger</c> returns a no-op sink.
	/// JobStepLogger fans out to the server logger unconditionally; we don't want that traffic here.
	/// </summary>
	static IHordeClient CreateFakeHordeClient()
	{
		Mock<IServerLogger> serverLogger = new(MockBehavior.Loose);
		serverLogger.Setup(x => x.DisposeAsync()).Returns(ValueTask.CompletedTask);
		serverLogger.Setup(x => x.StopAsync()).Returns(Task.CompletedTask);

		Mock<IHordeClient> client = new(MockBehavior.Loose);
		client.Setup(x => x.CreateServerLogger(It.IsAny<LogId>(), It.IsAny<LogLevel>())).Returns(serverLogger.Object);
		return client.Object;
	}

	[TestMethod]
	public async Task JobStepLoggerFactory_BuildsWithoutThrowingAsync()
	{
		OpenTelemetrySettings settings = new() { Enabled = true, ServiceName = "horde-job" };
		await using JobStepLoggerFactory factory = new(settings);
		Assert.IsNotNull(factory.OtelLoggerProvider);
	}

	[TestMethod]
	public async Task JobStepLoggerFactory_DisabledWhenSettingsNullAsync()
	{
		await using JobStepLoggerFactory factory = new(otelSettings: null);
		Assert.IsNull(factory.OtelLoggerProvider);
	}

	[TestMethod]
	public async Task JobStepLogger_EmitsToOtelWithFullScopeAsync()
	{
		(ILoggerFactory otelFactory, List<CapturedLogRecord> records) = BuildIsolatedOtelFactory();

		AgentId agentId = new("agent-1");
		JobId jobId = JobId.Parse("65bd0655591b5d5d7d047b58");
		JobStepBatchId batchId = new(0x1234);
		LogId batchLogId = LogId.Parse("65bd0655591b5d5d7d047b59");
		JobStepId stepId = new(0xabcd);
		LogId stepLogId = LogId.Parse("65bd0655591b5d5d7d047b5a");

		await using (JobStepLogger logger = new(CreateFakeHordeClient(), agentId, jobId, batchId, batchLogId, stepId, stepLogId, "MyStep", warnings: true, LogLevel.Debug, NullLogger.Instance, NullLogger.Instance, otelFactory))
		{
			logger.LogInformation("step content");
		}

		otelFactory.Dispose();

		Assert.AreEqual(1, records.Count);

		Dictionary<string, object?> scopeAttrs = records[0].ScopeAttrs;
		Assert.AreEqual(agentId.ToString(), scopeAttrs["horde.agent.id"]);
		Assert.AreEqual(batchLogId.ToString(), scopeAttrs["horde.lease.log_id"]);
		Assert.AreEqual(jobId.ToString(), scopeAttrs["horde.job.id"]);
		Assert.AreEqual(batchId.ToString(), scopeAttrs["horde.job.batch.id"]);
		Assert.AreEqual(stepId.ToString(), scopeAttrs["horde.job.batch.step.id"]);
		Assert.AreEqual("MyStep", scopeAttrs["horde.job.batch.step.name"]);
		Assert.AreEqual(stepLogId.ToString(), scopeAttrs["horde.job.batch.step.log_id"]);
		Assert.AreEqual("step content", records[0].Body);
	}

	[TestMethod]
	public async Task JobStepLogger_NoOtelFactory_EmitsNothingToOtelAsync()
	{
		(ILoggerFactory otelFactory, List<CapturedLogRecord> records) = BuildIsolatedOtelFactory();

		AgentId agentId = new("agent-1");
		JobId jobId = JobId.Parse("65bd0655591b5d5d7d047b58");
		JobStepBatchId batchId = new(0x1234);
		LogId batchLogId = LogId.Parse("65bd0655591b5d5d7d047b59");
		JobStepId stepId = new(0xabcd);
		LogId stepLogId = LogId.Parse("65bd0655591b5d5d7d047b5a");

		await using (JobStepLogger logger = new(CreateFakeHordeClient(), agentId, jobId, batchId, batchLogId, stepId, stepLogId, "MyStep", warnings: true, LogLevel.Debug, NullLogger.Instance, NullLogger.Instance, otelLoggerFactory: null))
		{
			logger.LogInformation("step content");
		}

		otelFactory.Dispose();
		Assert.AreEqual(0, records.Count);
	}

	[TestMethod]
	public async Task JobStepLogger_NestedScope_AppearsOnOtelRecordAsync()
	{
		(ILoggerFactory otelFactory, List<CapturedLogRecord> records) = BuildIsolatedOtelFactory();

		AgentId agentId = new("agent-1");
		JobId jobId = JobId.Parse("65bd0655591b5d5d7d047b58");
		JobStepBatchId batchId = new(0x1234);
		LogId batchLogId = LogId.Parse("65bd0655591b5d5d7d047b59");
		JobStepId stepId = new(0xabcd);
		LogId stepLogId = LogId.Parse("65bd0655591b5d5d7d047b5a");

		await using (JobStepLogger logger = new(CreateFakeHordeClient(), agentId, jobId, batchId, batchLogId, stepId, stepLogId, "MyStep", warnings: true, LogLevel.Debug, NullLogger.Instance, NullLogger.Instance, otelFactory))
		{
			using (logger.BeginScope(new Dictionary<string, object?> { ["nested.key"] = "nested-value" }))
			{
				logger.LogInformation("nested");
			}
		}

		otelFactory.Dispose();

		Assert.AreEqual(1, records.Count);
		Assert.AreEqual("nested-value", records[0].ScopeAttrs["nested.key"]);
		Assert.AreEqual(agentId.ToString(), records[0].ScopeAttrs["horde.agent.id"]);
	}

	[TestMethod]
	public async Task JobStepLogger_TraceCorrelation_LogRecordCarriesActiveSpanIdsAsync()
	{
		(ILoggerFactory otelFactory, List<CapturedLogRecord> records) = BuildIsolatedOtelFactory();
		using TracerProvider tracerProvider = Sdk.CreateTracerProviderBuilder().AddSource("TestSource").Build()!;
		Tracer tracer = tracerProvider.GetTracer("TestSource");

		AgentId agentId = new("agent-1");
		JobId jobId = JobId.Parse("65bd0655591b5d5d7d047b58");
		JobStepBatchId batchId = new(0x1234);
		LogId batchLogId = LogId.Parse("65bd0655591b5d5d7d047b59");
		JobStepId stepId = new(0xabcd);
		LogId stepLogId = LogId.Parse("65bd0655591b5d5d7d047b5a");

		using (TelemetrySpan span = tracer.StartActiveSpan("Execute"))
		await using (JobStepLogger logger = new(CreateFakeHordeClient(), agentId, jobId, batchId, batchLogId, stepId, stepLogId, "MyStep", warnings: true, LogLevel.Debug, NullLogger.Instance, NullLogger.Instance, otelFactory))
		{
			logger.LogInformation("hello inside span");
		}

		otelFactory.Dispose();

		Assert.AreEqual(1, records.Count);
		Assert.AreNotEqual(default, records[0].TraceId);
		Assert.AreNotEqual(default, records[0].SpanId);
	}
}
