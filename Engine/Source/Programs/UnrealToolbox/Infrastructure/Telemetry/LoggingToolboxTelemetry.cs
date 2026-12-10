// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.Json;
using Microsoft.Extensions.Logging;

namespace UnrealToolbox
{
	sealed class LoggingToolboxTelemetry : IToolboxTelemetry
	{
		static readonly JsonSerializerOptions s_jsonSerializerOptions = new JsonSerializerOptions { WriteIndented = false };

		readonly ILogger _logger;

		public string SessionId { get; }

		public LoggingToolboxTelemetry(string sessionId, ILogger<LoggingToolboxTelemetry> logger)
		{
			SessionId = sessionId;
			_logger = logger;
		}

		public void Record(ToolboxTelemetryEvent telemetryEvent)
		{
			try
			{
				ToolboxTelemetryEvent redactedEvent = ToolboxTelemetryRedactor.RedactEvent(telemetryEvent);
				string eventJson = JsonSerializer.Serialize(redactedEvent, s_jsonSerializerOptions);
				_logger.LogInformation("Toolbox telemetry dry-run event: {TelemetryEventJson}", eventJson);
			}
			catch (Exception ex)
			{
				_logger.LogWarning(ex, "Failed to log dry-run telemetry event: {Message}", ex.Message);
			}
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
