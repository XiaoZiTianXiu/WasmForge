// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Net.Http;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.Extensions.Logging;
using Xunit;

namespace UnrealToolbox.Tests
{
	public class SelfUpdateTelemetryTests
	{
		[Fact]
		public void RecordStageCreatesReviewedSelfUpdatePayload()
		{
			CapturingTelemetry telemetry = new("session-1");
			ToolboxTelemetryEventBuilder builder = new("session-1", "1.2.3", "internal");
			using LoggerFactory loggerFactory = new();

			SelfUpdateService.RecordSelfUpdateStage(
				telemetry,
				builder,
				loggerFactory.CreateLogger<SelfUpdateService>(),
				ToolboxTelemetrySelfUpdateStage.Download,
				success: true,
				fromVersion: "1.2.3",
				toVersion: "1.2.4",
				durationMs: 42,
				ToolboxTelemetryErrorKind.None);

			ToolboxTelemetryEvent telemetryEvent = Assert.Single(telemetry.Events);
			Assert.Equal(ToolboxTelemetryEventNames.SelfUpdateStageCompleted, telemetryEvent.EventName);
			Assert.Equal("download", telemetryEvent.Properties["stage"]);
			Assert.Equal(true, telemetryEvent.Properties["success"]);
			Assert.Equal("1.2.3", telemetryEvent.Properties["fromVersion"]);
			Assert.Equal("1.2.4", telemetryEvent.Properties["toVersion"]);
			Assert.Equal(42L, telemetryEvent.Properties["durationMs"]);
			Assert.Equal("none", telemetryEvent.Properties["errorKind"]);
		}

		[Fact]
		public void RecordStageDoesNotThrowWhenTelemetrySinkFails()
		{
			ThrowingTelemetry telemetry = new("session-1");
			ToolboxTelemetryEventBuilder builder = new("session-1", "1.2.3", "internal");
			using LoggerFactory loggerFactory = new();

			SelfUpdateService.RecordSelfUpdateStage(
				telemetry,
				builder,
				loggerFactory.CreateLogger<SelfUpdateService>(),
				ToolboxTelemetrySelfUpdateStage.Check,
				success: false,
				fromVersion: "1.2.3",
				toVersion: null,
				durationMs: 7,
				ToolboxTelemetryErrorKind.Auth);
		}

		[Fact]
		public void ClassifyErrorMapsSelfUpdateFailures()
		{
			Assert.Equal(ToolboxTelemetryErrorKind.Timeout, SelfUpdateService.ClassifySelfUpdateError(new TimeoutException()));
			Assert.Equal(ToolboxTelemetryErrorKind.Network, SelfUpdateService.ClassifySelfUpdateError(new HttpRequestException()));
			Assert.Equal(ToolboxTelemetryErrorKind.Auth, SelfUpdateService.ClassifySelfUpdateError(new UnauthorizedAccessException()));
			Assert.Equal(ToolboxTelemetryErrorKind.Unknown, SelfUpdateService.ClassifySelfUpdateError(new InvalidOperationException()));
		}

		private sealed class CapturingTelemetry(string sessionId) : IToolboxTelemetry
		{
			public string SessionId { get; } = sessionId;
			public List<ToolboxTelemetryEvent> Events { get; } = [];

			public void Record(ToolboxTelemetryEvent telemetryEvent)
			{
				Events.Add(telemetryEvent);
			}

			public Task FlushAsync(TimeSpan timeout, CancellationToken cancellationToken)
			{
				return Task.CompletedTask;
			}

			public ValueTask DisposeAsync()
			{
				return ValueTask.CompletedTask;
			}
		}

		private sealed class ThrowingTelemetry(string sessionId) : IToolboxTelemetry
		{
			public string SessionId { get; } = sessionId;

			public void Record(ToolboxTelemetryEvent telemetryEvent)
			{
				throw new InvalidOperationException("record failure");
			}

			public Task FlushAsync(TimeSpan timeout, CancellationToken cancellationToken)
			{
				return Task.CompletedTask;
			}

			public ValueTask DisposeAsync()
			{
				return ValueTask.CompletedTask;
			}
		}
	}
}
