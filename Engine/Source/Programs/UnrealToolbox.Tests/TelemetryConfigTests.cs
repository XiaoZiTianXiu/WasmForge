// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using Microsoft.Extensions.Logging;
using Xunit;

namespace UnrealToolbox.Tests
{
	public class TelemetryConfigTests
	{
		[Fact]
		public void FactoryReturnsNullTelemetryByDefault()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(new TelemetryDeploySettings(), loggerFactory);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
			Assert.True(ToolboxTelemetryRedactor.IsSafeIdentifier(telemetry.SessionId));
		}

		[Fact]
		public void FactoryFailsClosedForInvalidQueueLength()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				DryRun = true,
				MaxQueueLength = 0,
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
		}

		[Fact]
		public void FactoryUsesDryRunTelemetryOnlyWhenExplicitlyEnabled()
		{
			ListLoggerProvider loggerProvider = new ListLoggerProvider();
			using LoggerFactory loggerFactory = new LoggerFactory(new[] { loggerProvider });
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				DryRun = true,
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint => throw new InvalidOperationException("client should not be created"), isLicenseeFacingBuild: () => false);

			Assert.IsType<LoggingToolboxTelemetry>(telemetry);
			Assert.True(ToolboxTelemetryRedactor.IsSafeIdentifier(telemetry.SessionId));
			Assert.Empty(loggerProvider.Messages);
		}

		[Fact]
		public void FactoryFailsClosedForDryRunInLicenseeFacingBuild()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				DryRun = true,
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint => throw new InvalidOperationException("client should not be created"), isLicenseeFacingBuild: () => true);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
		}

		[Fact]
		public void MissingBuildVersionFailsClosedForLicenseeSafeCheck()
		{
			Assert.True(ToolboxTelemetryFactory.IsLicenseeFacingBuild(null));
		}

		[Fact]
		public void DryRunLoggingUsesRedactedPayload()
		{
			ListLoggerProvider loggerProvider = new ListLoggerProvider();
			using LoggerFactory loggerFactory = new LoggerFactory(new[] { loggerProvider });
			LoggingToolboxTelemetry telemetry = new LoggingToolboxTelemetry("session-1", loggerFactory.CreateLogger<LoggingToolboxTelemetry>());
			ToolboxTelemetryEvent telemetryEvent = new ToolboxTelemetryEvent(
				ToolboxTelemetryEventNames.ToolInstallCompleted,
				ToolboxTelemetrySchema.SchemaVersion,
				"session-1",
				"C:\\Users\\someone\\build",
				"https://example.invalid/channel",
				DateTimeOffset.UtcNow,
				new Dictionary<string, object?>
				{
					["toolId"] = "unreal-toolbox",
					["deploymentId"] = "C:\\Users\\someone\\tool",
					["rawException"] = "System.Exception: token=secret",
					["durationMs"] = 123,
				});

			telemetry.Record(telemetryEvent);

			string message = Assert.Single(loggerProvider.Messages);
			Assert.Contains("Toolbox telemetry dry-run event:", message, StringComparison.Ordinal);
			Assert.Contains("\"toolId\":\"unreal-toolbox\"", message, StringComparison.Ordinal);
			Assert.Contains("\"durationMs\":123", message, StringComparison.Ordinal);
			Assert.Contains("\"appVersion\":\"unknown\"", message, StringComparison.Ordinal);
			Assert.Contains("\"buildChannel\":\"unknown\"", message, StringComparison.Ordinal);
			Assert.DoesNotContain("deploymentId", message, StringComparison.Ordinal);
			Assert.DoesNotContain("rawException", message, StringComparison.Ordinal);
			Assert.DoesNotContain("Users", message, StringComparison.OrdinalIgnoreCase);
			Assert.DoesNotContain("token=secret", message, StringComparison.OrdinalIgnoreCase);
		}

		[Fact]
		public void TelemetryBufferDropsOldestEventsWhenFull()
		{
			ToolboxTelemetryEventBuilder builder = new ToolboxTelemetryEventBuilder("session-1", "1.2.3", "internal");
			ToolboxTelemetryBuffer buffer = new ToolboxTelemetryBuffer(maxQueueLength: 2);

			buffer.Enqueue(builder.Create(ToolboxTelemetryEventNames.AppProcessStarted, new Dictionary<string, object?> { ["durationMs"] = 1 }));
			buffer.Enqueue(builder.Create(ToolboxTelemetryEventNames.AppStartupCompleted, new Dictionary<string, object?> { ["durationMs"] = 2 }));
			buffer.Enqueue(builder.Create(ToolboxTelemetryEventNames.AppClosed, new Dictionary<string, object?> { ["durationMs"] = 3 }));

			IReadOnlyList<ToolboxTelemetryEvent> events = buffer.Drain();

			Assert.Equal(1, buffer.DroppedEventCount);
			Assert.Equal(2, events.Count);
			Assert.Equal(ToolboxTelemetryEventNames.AppStartupCompleted, events[0].EventName);
			Assert.Equal(ToolboxTelemetryEventNames.AppClosed, events[1].EventName);
			Assert.Equal(0, buffer.Count);
		}

		[Fact]
		public void DeploySettingsTelemetryDefaultsDisabled()
		{
			DeploySettings settings = new DeploySettings();

			Assert.False(settings.Telemetry.Enabled);
			Assert.False(settings.Telemetry.DryRun);
			Assert.Equal(String.Empty, settings.Telemetry.Audience);
			Assert.Equal(String.Empty, settings.Telemetry.EndpointUrl);
			Assert.Equal(String.Empty, settings.Telemetry.BuildChannel);
			Assert.Equal(ToolboxTelemetryBuffer.DefaultMaxQueueLength, settings.Telemetry.MaxQueueLength);
		}

		[Fact]
		public void DeploySettingsSelfUpdateDefaultsToStableToolFeed()
		{
			DeploySettings settings = new DeploySettings();

			Assert.Equal("unreal-toolbox", settings.SelfUpdate.ToolId);
		}

		sealed class ListLoggerProvider : ILoggerProvider
		{
			public List<string> Messages { get; } = new List<string>();

			public ILogger CreateLogger(string categoryName)
			{
				return new ListLogger(Messages);
			}

			public void Dispose()
			{
			}
		}

		sealed class ListLogger : ILogger
		{
			readonly List<string> _messages;

			public ListLogger(List<string> messages)
			{
				_messages = messages;
			}

			public IDisposable? BeginScope<TState>(TState state) where TState : notnull
			{
				return null;
			}

			public bool IsEnabled(LogLevel logLevel)
			{
				return true;
			}

			public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
			{
				_messages.Add(formatter(state, exception));
			}
		}
	}
}
