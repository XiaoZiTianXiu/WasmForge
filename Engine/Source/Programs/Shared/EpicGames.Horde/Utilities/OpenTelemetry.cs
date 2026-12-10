// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Text;
using System.Text.Json;

namespace EpicGames.Horde.Utilities;

#pragma warning disable CA2227 // Collection properties should be read only

/// <summary>
/// OpenTelemetry configuration for collection and sending of traces and metrics.
/// </summary>
public class OpenTelemetrySettings
{
	/// <summary>
	/// Whether OpenTelemetry exporting is enabled
	/// </summary>
	public bool Enabled { get; set; } = false;

	/// <summary>
	/// Service name
	/// </summary>
	public string ServiceName { get; set; } = "HordeServer";

	/// <summary>
	/// Service namespace
	/// </summary>
	public string ServiceNamespace { get; set; } = "Horde";

	/// <summary>
	/// Service version
	/// </summary>
	public string? ServiceVersion { get; set; }

	/// <summary>
	/// Whether to enrich and format telemetry to fit presentation in Datadog
	/// </summary>
	public bool EnableDatadogCompatibility { get; set; } = false;

	/// <summary>
	/// Extra attributes to set
	/// </summary>
	public Dictionary<string, string> Attributes { get; set; } = [];

	/// <summary>
	/// Whether to enable the console exporter (for debugging purposes)
	/// </summary>
	public bool EnableConsoleExporter { get; set; } = false;

	/// <summary>
	/// Whether to enable OTel export for lease-scoped signals on the agent (logs today; traces and metrics
	/// later). Agent-process traces and metrics emitted outside a lease are unaffected.
	/// </summary>
	public bool EnableLeaseOtelExport { get; set; } = false;

	/// <summary>
	/// Service name used for lease-scoped OTel signals when <see cref="EnableLeaseOtelExport"/> is true.
	/// </summary>
	public string LeaseServiceName { get; set; } = "horde-lease";

	/// <summary>
	/// Whether to enable OTel export for the JobDriver child process. Propagated from the agent to the
	/// driver; when true, the driver process retags its <see cref="ServiceName"/> (traces, metrics and
	/// logs) to <see cref="JobServiceName"/>, and the dedicated step-log OTel sink is wired up.
	/// </summary>
	public bool EnableJobOtelExport { get; set; } = false;

	/// <summary>
	/// Service name used by the JobDriver process (all OTel signals) when <see cref="EnableJobOtelExport"/>
	/// is true.
	/// </summary>
	public string JobServiceName { get; set; } = "horde-job";

	/// <summary>
	/// Protocol exporters (key is a unique and arbitrary name)
	/// </summary>
	public Dictionary<string, OpenTelemetryProtocolExporterSettings> ProtocolExporters { get; set; } = [];
}

/// <summary>
/// Configuration for an OpenTelemetry exporter
/// </summary>
public class OpenTelemetryProtocolExporterSettings
{
	/// <summary>
	/// Endpoint URL. Usually differs depending on protocol used.
	/// </summary>
	public Uri? Endpoint { get; set; }

	/// <summary>
	/// Protocol for the exporter ('grpc' or 'httpprotobuf')
	/// </summary>
	public string Protocol { get; set; } = "grpc";
}

/// <summary>
/// Provides extension methods for serializing and deserializing OpenTelemetrySettings
/// </summary>
public static class OpenTelemetrySettingsExtensions
{
	/// <summary>
	/// Serializes OpenTelemetrySettings to a JSON string, with an option to encode as base64
	/// </summary>
	/// <param name="settings">OpenTelemetrySettings to serialize.</param>
	/// <param name="asBase64">If true, the resulting JSON string is encoded as base64</param>
	public static string Serialize(OpenTelemetrySettings settings, bool asBase64 = false)
	{
		string data = JsonSerializer.Serialize(settings);
		return asBase64 ? Convert.ToBase64String(Encoding.UTF8.GetBytes(data)) : data;
	}

	/// <summary>
	/// Deserializes a JSON string of OpenTelemetrySettings
	/// </summary>
	/// <param name="data">The string to deserialize, which can be either a JSON string or a Base64 encoded JSON string.</param>
	/// <param name="asBase64">If true, the input string is treated as base64 encoded</param>
	/// <returns>The deserialized OpenTelemetrySettings</returns>
	/// <exception cref="JsonException">Thrown when deserialization fails or results in a null object.</exception>
	public static OpenTelemetrySettings Deserialize(string data, bool asBase64 = false)
	{
		byte[] temp = asBase64 ? Convert.FromBase64String(data) : Encoding.UTF8.GetBytes(data);
		OpenTelemetrySettings? settings = JsonSerializer.Deserialize<OpenTelemetrySettings>(temp);
		if (settings == null)
		{
			throw new JsonException($"Unable to deserialize {nameof(OpenTelemetrySettings)} from JSON");
		}

		return settings;
	}
}