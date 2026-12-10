// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using EpicGames.Core.Telemetry;
using Microsoft.Extensions.Logging;
using Xunit;

namespace UnrealToolbox.Tests
{
	public class TelemetryDataRouterTests
	{
		[Fact]
		public void FactoryFailsClosedForDataRouterWithoutInternalAudience()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			bool createClientCalled = false;
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				Audience = "licensee",
				EndpointUrl = "https://telemetry.example.invalid/",
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint =>
			{
				createClientCalled = true;
				return new FakeDataRouterClient();
			}, isLicenseeFacingBuild: () => false);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
			Assert.False(createClientCalled);
		}

		[Fact]
		public void FactoryFailsClosedForDataRouterWithPlainHttpEndpoint()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			bool createClientCalled = false;
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				Audience = "internal",
				EndpointUrl = "http://telemetry.example.invalid/",
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint =>
			{
				createClientCalled = true;
				return new FakeDataRouterClient();
			}, isLicenseeFacingBuild: () => false);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
			Assert.False(createClientCalled);
		}

		[Fact]
		public void FactoryFailsClosedForDataRouterInLicenseeFacingBuild()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			bool createClientCalled = false;
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				Audience = "internal",
				EndpointUrl = "https://telemetry.example.invalid/",
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint =>
			{
				createClientCalled = true;
				return new FakeDataRouterClient();
			}, isLicenseeFacingBuild: () => true);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
			Assert.False(createClientCalled);
		}

		[Fact]
		public void FactoryFailsClosedForDataRouterWithoutValidEndpoint()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			bool createClientCalled = false;
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				Audience = "internal",
				EndpointUrl = "",
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint =>
			{
				createClientCalled = true;
				return new FakeDataRouterClient();
			}, isLicenseeFacingBuild: () => false);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
			Assert.False(createClientCalled);
		}

		[Fact]
		public void FactoryFailsClosedForDataRouterWithNonHttpEndpoint()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			bool createClientCalled = false;
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				Audience = "internal",
				EndpointUrl = "file:///telemetry",
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint =>
			{
				createClientCalled = true;
				return new FakeDataRouterClient();
			}, isLicenseeFacingBuild: () => false);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
			Assert.False(createClientCalled);
		}

		[Fact]
		public async Task FactoryCreatesDataRouterTelemetryForInternalAudienceAndEndpoint()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			Uri? capturedEndpoint = null;
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				Audience = "internal",
				EndpointUrl = "https://telemetry.example.invalid/",
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint =>
			{
				capturedEndpoint = endpoint;
				return new FakeDataRouterClient();
			}, isLicenseeFacingBuild: () => false);

			Assert.IsType<DataRouterToolboxTelemetry>(telemetry);
			Assert.Equal(new Uri("https://telemetry.example.invalid/"), capturedEndpoint);
			await telemetry.DisposeAsync();
		}

		[Fact]
		public void FactoryFailsClosedWhenDataRouterClientCreationFails()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			TelemetryDeploySettings settings = new TelemetryDeploySettings
			{
				Enabled = true,
				Audience = "internal",
				EndpointUrl = "https://telemetry.example.invalid/",
			};

			IToolboxTelemetry telemetry = ToolboxTelemetryFactory.Create(settings, loggerFactory, endpoint => throw new InvalidOperationException("client failure"), isLicenseeFacingBuild: () => false);

			Assert.IsType<NullToolboxTelemetry>(telemetry);
		}

		[Fact]
		public void DataRouterEventUsesDocumentedEventStreamUploadType()
		{
			ToolboxTelemetryEventBuilder builder = new ToolboxTelemetryEventBuilder("session-1", "1.2.3", "internal");
			ToolboxDataRouterEvent dataRouterEvent = new ToolboxDataRouterEvent(builder.Create(ToolboxTelemetryEventNames.AppProcessStarted));
			string urlParameters = dataRouterEvent.GetUrlParameters();

			Assert.Contains("AppID=UnrealToolbox", urlParameters, StringComparison.Ordinal);
			Assert.Contains("UploadType=eteventstream", urlParameters, StringComparison.Ordinal);
			Assert.Contains("SessionID=session-1", urlParameters, StringComparison.Ordinal);
			Assert.DoesNotContain("UserID=", urlParameters, StringComparison.Ordinal);
		}

		[Fact]
		public void DataRouterEventUsesSingleDataRouterEventNameField()
		{
			ToolboxTelemetryEventBuilder builder = new ToolboxTelemetryEventBuilder("session-1", "1.2.3", "internal");
			ToolboxDataRouterEvent dataRouterEvent = new ToolboxDataRouterEvent(builder.Create(ToolboxTelemetryEventNames.AppProcessStarted));
			string eventJson = JsonSerializer.Serialize(dataRouterEvent);

			Assert.Contains("\"EventName\"", eventJson, StringComparison.Ordinal);
			Assert.DoesNotContain("\"eventName\"", eventJson, StringComparison.Ordinal);
		}

		[Fact]
		public async Task DataRouterTelemetryFlushSendsRedactedPayload()
		{
			using LoggerFactory loggerFactory = new LoggerFactory();
			FakeDataRouterClient client = new FakeDataRouterClient();
			DataRouterToolboxTelemetry telemetry = new DataRouterToolboxTelemetry("session-1", client, maxQueueLength: 10, loggerFactory.CreateLogger<DataRouterToolboxTelemetry>(), startBackgroundSender: false);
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
			await telemetry.FlushAsync(TimeSpan.FromSeconds(1), CancellationToken.None);

			IReadOnlyList<ToolboxTelemetryEvent> sentEvents = Assert.Single(client.SentBatches);
			ToolboxTelemetryEvent sentEvent = Assert.Single(sentEvents);
			Assert.Equal("unknown", sentEvent.AppVersion);
			Assert.Equal("unknown", sentEvent.BuildChannel);
			Assert.Equal("unreal-toolbox", sentEvent.Properties["toolId"]);
			Assert.Equal(123, sentEvent.Properties["durationMs"]);
			Assert.False(sentEvent.Properties.ContainsKey("deploymentId"));
			Assert.False(sentEvent.Properties.ContainsKey("rawException"));
		}

		[Fact]
		public async Task DataRouterTelemetryDropsOldestWhenQueueIsFull()
		{
			ListLoggerProvider loggerProvider = new ListLoggerProvider();
			using LoggerFactory loggerFactory = new LoggerFactory(new[] { loggerProvider });
			FakeDataRouterClient client = new FakeDataRouterClient();
			DataRouterToolboxTelemetry telemetry = new DataRouterToolboxTelemetry("session-1", client, maxQueueLength: 2, loggerFactory.CreateLogger<DataRouterToolboxTelemetry>(), startBackgroundSender: false);
			ToolboxTelemetryEventBuilder builder = new ToolboxTelemetryEventBuilder("session-1", "1.2.3", "internal");

			telemetry.Record(builder.Create(ToolboxTelemetryEventNames.AppProcessStarted, new Dictionary<string, object?> { ["durationMs"] = 1 }));
			telemetry.Record(builder.Create(ToolboxTelemetryEventNames.AppStartupCompleted, new Dictionary<string, object?> { ["durationMs"] = 2 }));
			telemetry.Record(builder.Create(ToolboxTelemetryEventNames.AppClosed, new Dictionary<string, object?> { ["durationMs"] = 3 }));
			await telemetry.FlushAsync(TimeSpan.FromSeconds(1), CancellationToken.None);

			IReadOnlyList<ToolboxTelemetryEvent> sentEvents = Assert.Single(client.SentBatches);
			Assert.Equal(1, telemetry.DroppedEventCount);
			Assert.Equal(2, sentEvents.Count);
			Assert.Equal(ToolboxTelemetryEventNames.AppStartupCompleted, sentEvents[0].EventName);
			Assert.Equal(ToolboxTelemetryEventNames.AppClosed, sentEvents[1].EventName);
			Assert.Contains(loggerProvider.Messages, message => message.Contains("Dropped 1 telemetry events", StringComparison.Ordinal));
		}

		[Fact]
		public async Task DataRouterTelemetryFlushFailureDoesNotThrow()
		{
			ListLoggerProvider loggerProvider = new ListLoggerProvider();
			using LoggerFactory loggerFactory = new LoggerFactory(new[] { loggerProvider });
			FakeDataRouterClient client = new FakeDataRouterClient { ThrowOnSend = true };
			DataRouterToolboxTelemetry telemetry = new DataRouterToolboxTelemetry("session-1", client, maxQueueLength: 10, loggerFactory.CreateLogger<DataRouterToolboxTelemetry>(), startBackgroundSender: false);
			ToolboxTelemetryEventBuilder builder = new ToolboxTelemetryEventBuilder("session-1", "1.2.3", "internal");

			telemetry.Record(builder.Create(ToolboxTelemetryEventNames.AppProcessStarted));
			await telemetry.FlushAsync(TimeSpan.FromSeconds(1), CancellationToken.None);

			Assert.Contains(loggerProvider.Messages, message => message.Contains("Failed to send telemetry events", StringComparison.Ordinal));
		}

		[Fact]
		public async Task DataRouterClientDefersDisposeUntilCanceledFlushCompletes()
		{
			FakeDataRouterTelemetryService telemetryService = new FakeDataRouterTelemetryService();
			ToolboxDataRouterClient client = new ToolboxDataRouterClient(telemetryService);
			ToolboxTelemetryEventBuilder builder = new ToolboxTelemetryEventBuilder("session-1", "1.2.3", "internal");
			using CancellationTokenSource cancellationSource = new CancellationTokenSource();

			Task sendTask = client.SendAsync(new[] { builder.Create(ToolboxTelemetryEventNames.AppProcessStarted) }, cancellationSource.Token);
			await telemetryService.FlushStarted.Task.WaitAsync(TimeSpan.FromSeconds(1));

			cancellationSource.Cancel();
			await Assert.ThrowsAnyAsync<OperationCanceledException>(() => sendTask);

			client.Dispose();
			Assert.False(telemetryService.Disposed);

			telemetryService.CompleteFlush();
			await telemetryService.DisposedSignal.Task.WaitAsync(TimeSpan.FromSeconds(1));
			Assert.True(telemetryService.Disposed);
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

		sealed class FakeDataRouterClient : IToolboxTelemetrySender
		{
			public List<IReadOnlyList<ToolboxTelemetryEvent>> SentBatches { get; } = new List<IReadOnlyList<ToolboxTelemetryEvent>>();
			public bool ThrowOnSend { get; set; }

			public Task SendAsync(IReadOnlyList<ToolboxTelemetryEvent> events, CancellationToken cancellationToken)
			{
				if (ThrowOnSend)
				{
					throw new InvalidOperationException("send failure");
				}

				SentBatches.Add(events);
				return Task.CompletedTask;
			}

			public void Dispose()
			{
			}
		}

		sealed class FakeDataRouterTelemetryService : IToolboxDataRouterTelemetryService
		{
			readonly TaskCompletionSource _flushCompleted = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);

			public TaskCompletionSource FlushStarted { get; } = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
			public TaskCompletionSource DisposedSignal { get; } = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
			public bool Disposed { get; private set; }

			public void RecordEvent(DataRouterEvent eventData)
			{
			}

			public Task FlushEventsAsync()
			{
				FlushStarted.TrySetResult();
				return _flushCompleted.Task;
			}

			public void CompleteFlush()
			{
				_flushCompleted.TrySetResult();
			}

			public void Dispose()
			{
				Disposed = true;
				DisposedSignal.TrySetResult();
			}
		}
	}
}
