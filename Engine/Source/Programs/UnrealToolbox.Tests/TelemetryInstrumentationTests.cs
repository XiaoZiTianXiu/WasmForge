// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Threading;
using System.Threading.Tasks;
using EpicGames.Core;
using EpicGames.Horde;
using EpicGames.Horde.Tools;
using Microsoft.Extensions.Logging.Abstractions;
using Xunit;

namespace UnrealToolbox.Tests
{
	public class TelemetryInstrumentationTests : IDisposable
	{
		readonly SynchronizationContext? _previousSyncContext;

		public TelemetryInstrumentationTests()
		{
			_previousSyncContext = SynchronizationContext.Current;
			SynchronizationContext.SetSynchronizationContext(null);
		}

		public void Dispose()
		{
			SynchronizationContext.SetSynchronizationContext(_previousSyncContext);
		}

		[Fact]
		public async Task CatalogRefreshSuccessRecordsRedactedPayload()
		{
			RecordingTelemetry telemetry = new RecordingTelemetry();
			ToolboxTelemetryEventBuilder builder = CreateBuilder(telemetry);
			ToolId toolId = new ToolId("catalog-success");
			StaticMarketplace marketplace = new StaticMarketplace(new[] { MakeTool(toolId, "Catalog Success") });
			ToolCatalog catalog = new ToolCatalog(new[] { marketplace }, NullLogger<ToolCatalog>.Instance, telemetry, builder);

			try
			{
				catalog.Start();

				using CancellationTokenSource timeoutSource = new CancellationTokenSource(TimeSpan.FromSeconds(5.0));
				ToolCatalogRefreshSummary summary = await catalog.InitialRefreshTask.WaitAsync(timeoutSource.Token);

				Assert.Equal(ToolboxTelemetryStartupCatalogState.Success, summary.StartupCatalogState);
				ToolboxTelemetryEvent telemetryEvent = Assert.Single(telemetry.Events, x => x.EventName == ToolboxTelemetryEventNames.CatalogRefreshCompleted);
				Assert.Equal("unknown", telemetryEvent.Properties["sourceKind"]);
				Assert.Equal(true, telemetryEvent.Properties["sourceConfigured"]);
				Assert.Equal(true, telemetryEvent.Properties["success"]);
				Assert.Equal(1, telemetryEvent.Properties["returnedToolCount"]);
				Assert.Equal("none", telemetryEvent.Properties["errorKind"]);
				Assert.Equal(1, marketplace.GetToolsCallCount);
			}
			finally
			{
				await catalog.DisposeAsync();
			}
		}

		[Fact]
		public async Task CatalogRefreshFailureRecordsFailurePayloadAndFlushes()
		{
			RecordingTelemetry telemetry = new RecordingTelemetry();
			ToolboxTelemetryEventBuilder builder = CreateBuilder(telemetry);
			ThrowingMarketplace marketplace = new ThrowingMarketplace(new HttpRequestException("network down"));
			ToolCatalog catalog = new ToolCatalog(new[] { marketplace }, NullLogger<ToolCatalog>.Instance, telemetry, builder);

			try
			{
				catalog.Start();

				using CancellationTokenSource timeoutSource = new CancellationTokenSource(TimeSpan.FromSeconds(5.0));
				ToolCatalogRefreshSummary summary = await catalog.InitialRefreshTask.WaitAsync(timeoutSource.Token);

				Assert.Equal(ToolboxTelemetryErrorKind.Network, summary.ErrorKind);
				ToolboxTelemetryEvent telemetryEvent = Assert.Single(telemetry.Events, x => x.EventName == ToolboxTelemetryEventNames.CatalogRefreshCompleted);
				Assert.Equal(true, telemetryEvent.Properties["sourceConfigured"]);
				Assert.Equal(false, telemetryEvent.Properties["success"]);
				Assert.Equal("network", telemetryEvent.Properties["errorKind"]);
				Assert.True(telemetry.FlushCount > 0);
			}
			finally
			{
				await catalog.DisposeAsync();
			}
		}

		[Fact]
		public async Task CatalogRefreshTimeoutRecordsSourceFailureAndKeepsHealthyResults()
		{
			RecordingTelemetry telemetry = new RecordingTelemetry();
			ToolboxTelemetryEventBuilder builder = CreateBuilder(telemetry);
			ToolId toolId = new ToolId("catalog-timeout-healthy");
			StaticMarketplace healthyMarketplace = new StaticMarketplace(new[] { MakeTool(toolId, "Catalog Timeout Healthy") });
			ThrowingMarketplace timedOutMarketplace = new ThrowingMarketplace(new TaskCanceledException("request timed out"));
			ToolCatalog catalog = new ToolCatalog(new IToolMarketplace[] { healthyMarketplace, timedOutMarketplace }, NullLogger<ToolCatalog>.Instance, telemetry, builder);

			try
			{
				catalog.Start();

				using CancellationTokenSource timeoutSource = new CancellationTokenSource(TimeSpan.FromSeconds(5.0));
				ToolCatalogRefreshSummary summary = await catalog.InitialRefreshTask.WaitAsync(timeoutSource.Token);

				Assert.Equal(ToolboxTelemetryStartupCatalogState.Failed, summary.StartupCatalogState);
				Assert.Equal(ToolboxTelemetryErrorKind.Timeout, summary.ErrorKind);
				Assert.Equal(1, summary.ToolCount);

				Assert.Contains(telemetry.Events, x => x.EventName == ToolboxTelemetryEventNames.CatalogRefreshCompleted && (bool)x.Properties["success"]!);
				ToolboxTelemetryEvent failureEvent = Assert.Single(telemetry.Events, x => x.EventName == ToolboxTelemetryEventNames.CatalogRefreshCompleted && !(bool)x.Properties["success"]!);
				Assert.Equal("timeout", failureEvent.Properties["errorKind"]);
				Assert.True(telemetry.FlushCount > 0);
			}
			finally
			{
				await catalog.DisposeAsync();
			}
		}

		[Fact]
		public async Task LaunchHandoffFailureRecordsToolPayloadAndFlushes()
		{
			RecordingTelemetry telemetry = new RecordingTelemetry();
			ToolboxTelemetryEventBuilder builder = CreateBuilder(telemetry);
			ToolCatalog catalog = new ToolCatalog(Array.Empty<IToolMarketplace>(), NullLogger<ToolCatalog>.Instance, telemetry, builder);
			try
			{
				ToolId toolId = new ToolId("launch-failure");
				CurrentToolDeploymentInfo current = MakeCurrent(new ToolConfig
				{
					RunCommand = new ToolCommand { FileName = "definitely-missing-toolbox-test-command.exe" }
				});

				catalog.SetMarketplaceTools(new[] { MakeTool(toolId, "Launch Failure", current: current) });
				catalog.UpdateMainThread();
				IToolCatalogItem item = ((IToolCatalog)catalog).Items.Single(x => x.Id == toolId);

				item.Run();

				ToolboxTelemetryEvent telemetryEvent = Assert.Single(telemetry.Events, x => x.EventName == ToolboxTelemetryEventNames.ToolLaunchHandoffCompleted);
				Assert.Equal("launch-failure", telemetryEvent.Properties["toolId"]);
				Assert.Equal(false, telemetryEvent.Properties["success"]);
				Assert.Equal("processFailed", telemetryEvent.Properties["errorKind"]);
				Assert.Equal("command", telemetryEvent.Properties["launchKind"]);
				Assert.True(telemetry.FlushCount > 0);
			}
			finally
			{
				await catalog.DisposeAsync();
			}
		}

		[Fact]
		public async Task CatalogRefreshRecordsUnconfiguredSourceWithoutTreatingItAsFailure()
		{
			RecordingTelemetry telemetry = new RecordingTelemetry();
			ToolboxTelemetryEventBuilder builder = CreateBuilder(telemetry);
			StaticMarketplace marketplace = new StaticMarketplace(Array.Empty<MarketplaceTool>(), isConfigured: false);
			ToolCatalog catalog = new ToolCatalog(new[] { marketplace }, NullLogger<ToolCatalog>.Instance, telemetry, builder);

			try
			{
				catalog.Start();

				using CancellationTokenSource timeoutSource = new CancellationTokenSource(TimeSpan.FromSeconds(5.0));
				ToolCatalogRefreshSummary summary = await catalog.InitialRefreshTask.WaitAsync(timeoutSource.Token);

				Assert.Equal(ToolboxTelemetryStartupCatalogState.Success, summary.StartupCatalogState);
				ToolboxTelemetryEvent telemetryEvent = Assert.Single(telemetry.Events, x => x.EventName == ToolboxTelemetryEventNames.CatalogRefreshCompleted);
				Assert.Equal(false, telemetryEvent.Properties["sourceConfigured"]);
				Assert.Equal(true, telemetryEvent.Properties["success"]);
				Assert.Equal(0, telemetryEvent.Properties["returnedToolCount"]);
				Assert.Equal("none", telemetryEvent.Properties["errorKind"]);
				Assert.Equal(0, marketplace.GetToolsCallCount);
			}
			finally
			{
				await catalog.DisposeAsync();
			}
		}

		static ToolboxTelemetryEventBuilder CreateBuilder(RecordingTelemetry telemetry)
		{
			return new ToolboxTelemetryEventBuilder(telemetry.SessionId, "1.2.3", "internal", () => new DateTimeOffset(2026, 5, 28, 1, 2, 3, TimeSpan.Zero));
		}

		static MarketplaceTool MakeTool(ToolId id, string name, CurrentToolDeploymentInfo? current = null)
		{
			return new MarketplaceTool(
				id,
				name,
				$"{name} desc",
				MsiProductId: null,
				LatestDeployment: null,
				Source: null,
				CurrentDeployment: current,
				DependencyIds: null);
		}

		static CurrentToolDeploymentInfo MakeCurrent(ToolConfig config)
		{
			return new CurrentToolDeploymentInfo(
				new ToolDeploymentId(BinaryId.Parse("000000000000000000000001")),
				"1.0",
				new DirectoryReference(Path.Combine(Path.GetTempPath(), "TelemetryInstrumentationTests")),
				config);
		}

		sealed class RecordingTelemetry : IToolboxTelemetry
		{
			readonly object _lockObject = new object();
			public string SessionId { get; } = "session-1";
			public List<ToolboxTelemetryEvent> Events { get; } = new List<ToolboxTelemetryEvent>();
			public int FlushCount { get; private set; }

			public void Record(ToolboxTelemetryEvent telemetryEvent)
			{
				lock (_lockObject)
				{
					Events.Add(telemetryEvent);
				}
			}

			public Task FlushAsync(TimeSpan timeout, CancellationToken cancellationToken)
			{
				lock (_lockObject)
				{
					FlushCount++;
				}
				return Task.CompletedTask;
			}

			public ValueTask DisposeAsync()
			{
				return ValueTask.CompletedTask;
			}
		}

		sealed class StaticMarketplace : IToolMarketplace
		{
			readonly IReadOnlyList<MarketplaceTool> _tools;
			int _getToolsCallCount;

			public StaticMarketplace(IReadOnlyList<MarketplaceTool> tools, bool isConfigured = true)
			{
				_tools = tools;
				IsConfigured = isConfigured;
			}

#pragma warning disable CS0067 // Required by IToolMarketplace; tests drive GetToolsAsync through ToolCatalog.
			public event Action? OnStateChanged;
#pragma warning restore CS0067

			public bool IsConfigured { get; }
			public int GetToolsCallCount => Volatile.Read(ref _getToolsCallCount);

			public Task<IReadOnlyList<MarketplaceTool>> GetToolsAsync(CancellationToken cancellationToken)
			{
				Interlocked.Increment(ref _getToolsCallCount);
				return Task.FromResult(_tools);
			}
		}

		sealed class ThrowingMarketplace : IToolMarketplace
		{
			readonly Exception _exception;

			public ThrowingMarketplace(Exception exception)
			{
				_exception = exception;
			}

#pragma warning disable CS0067 // Required by IToolMarketplace; tests drive GetToolsAsync through ToolCatalog.
			public event Action? OnStateChanged;
#pragma warning restore CS0067

			public bool IsConfigured => true;

			public Task<IReadOnlyList<MarketplaceTool>> GetToolsAsync(CancellationToken cancellationToken)
			{
				throw _exception;
			}
		}
	}
}
