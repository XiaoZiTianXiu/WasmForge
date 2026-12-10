// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core.Telemetry;

namespace UnrealToolbox
{
	interface IToolboxDataRouterTelemetryService : IDisposable
	{
		void RecordEvent(DataRouterEvent eventData);
		Task FlushEventsAsync();
	}

	sealed class ToolboxDataRouterClient : IToolboxTelemetrySender
	{
		readonly object _lockObject = new object();
		readonly IToolboxDataRouterTelemetryService _telemetryService;
		readonly HttpClient? _httpClient;
		readonly HashSet<Task> _flushTasks = new HashSet<Task>();

		bool _disposed;

		public ToolboxDataRouterClient(Uri endpoint)
			: this(HttpClientDefaults.GetClient(), endpoint)
		{
		}

		ToolboxDataRouterClient(HttpClient httpClient, Uri endpoint)
			: this(httpClient, new ToolboxDataRouterTelemetryService(httpClient, endpoint))
		{
		}

		internal ToolboxDataRouterClient(IToolboxDataRouterTelemetryService telemetryService)
			: this(null, telemetryService)
		{
		}

		ToolboxDataRouterClient(HttpClient? httpClient, IToolboxDataRouterTelemetryService telemetryService)
		{
			_httpClient = httpClient;
			_telemetryService = telemetryService;
		}

		public async Task SendAsync(IReadOnlyList<ToolboxTelemetryEvent> events, CancellationToken cancellationToken)
		{
			Task flushTask;
			lock (_lockObject)
			{
				if (_disposed)
				{
					return;
				}

				foreach (ToolboxTelemetryEvent telemetryEvent in events)
				{
					_telemetryService.RecordEvent(new ToolboxDataRouterEvent(telemetryEvent));
				}

				flushTask = _telemetryService.FlushEventsAsync();
				_flushTasks.Add(flushTask);
				_ = flushTask.ContinueWith(static (task, state) => ((ToolboxDataRouterClient)state!).OnFlushCompleted(task), this, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, TaskScheduler.Default);
			}

			await flushTask.WaitAsync(cancellationToken);
		}

		public void Dispose()
		{
			lock (_lockObject)
			{
				if (_disposed)
				{
					return;
				}

				_disposed = true;
				if (_flushTasks.Count > 0)
				{
					// WaitAsync can abandon the wait, so keep the shared client alive until every flush exits.
					return;
				}
			}

			DisposeCore();
		}

		void OnFlushCompleted(Task flushTask)
		{
			bool shouldDispose = false;
			lock (_lockObject)
			{
				_flushTasks.Remove(flushTask);
				shouldDispose = _disposed && _flushTasks.Count == 0;
			}

			if (shouldDispose)
			{
				DisposeCore();
			}
		}

		void DisposeCore()
		{
			_telemetryService.Dispose();
			_httpClient?.Dispose();
		}

		sealed class ToolboxDataRouterTelemetryService : IToolboxDataRouterTelemetryService
		{
			readonly DataRouterTelemetryService _telemetryService;

			public ToolboxDataRouterTelemetryService(HttpClient httpClient, Uri endpoint)
			{
				_telemetryService = new DataRouterTelemetryService(httpClient, endpoint);
			}

			public void RecordEvent(DataRouterEvent eventData)
			{
				_telemetryService.RecordEvent(eventData);
			}

			public Task FlushEventsAsync()
			{
				return _telemetryService.FlushEventsAsync();
			}

			public void Dispose()
			{
				_telemetryService.Dispose();
			}
		}
	}
}
