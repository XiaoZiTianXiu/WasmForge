// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	interface IToolboxTelemetry : IAsyncDisposable
	{
		string SessionId { get; }

		void Record(ToolboxTelemetryEvent telemetryEvent);

		Task FlushAsync(TimeSpan timeout, CancellationToken cancellationToken);
	}
}
