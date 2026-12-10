// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	// Null telemetry still owns a session id so logs and diagnostics can correlate a run without recording events.
	sealed class NullToolboxTelemetry(string sessionId) : IToolboxTelemetry
	{
		public string SessionId { get; } = sessionId;

		public NullToolboxTelemetry()
			: this(ToolboxTelemetrySession.CreateSessionId())
		{
		}

		public void Record(ToolboxTelemetryEvent telemetryEvent)
		{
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
