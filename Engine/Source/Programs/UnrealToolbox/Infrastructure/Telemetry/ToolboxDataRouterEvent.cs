// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text.Json.Serialization;
using EpicGames.Core.Telemetry;

namespace UnrealToolbox
{
	sealed class ToolboxDataRouterEvent : DataRouterEvent
	{
		const string DataRouterAppId = "UnrealToolbox";
		const string DataRouterUploadType = "eteventstream";

		public override string EventName { get; }

		[JsonPropertyName("schemaVersion")]
		public int SchemaVersion { get; }

		[JsonPropertyName("telemetrySessionId")]
		public string TelemetrySessionId { get; }

		[JsonPropertyName("appVersion")]
		public string ToolboxAppVersion { get; }

		[JsonPropertyName("buildChannel")]
		public string BuildChannel { get; }

		[JsonPropertyName("timestampUtc")]
		public DateTimeOffset TimestampUtc { get; }

		[JsonPropertyName("properties")]
		public IReadOnlyDictionary<string, object?> Properties { get; }

		public ToolboxDataRouterEvent(ToolboxTelemetryEvent telemetryEvent)
			: base(DataRouterAppId, telemetryEvent.AppVersion, telemetryEvent.BuildChannel, DataRouterUploadType, String.Empty, telemetryEvent.TelemetrySessionId, telemetryEvent.TimestampUtc.UtcDateTime)
		{
			EventName = telemetryEvent.EventName;
			SchemaVersion = telemetryEvent.SchemaVersion;
			TelemetrySessionId = telemetryEvent.TelemetrySessionId;
			ToolboxAppVersion = telemetryEvent.AppVersion;
			BuildChannel = telemetryEvent.BuildChannel;
			TimestampUtc = telemetryEvent.TimestampUtc.ToUniversalTime();
			Properties = telemetryEvent.Properties;
		}
	}
}
