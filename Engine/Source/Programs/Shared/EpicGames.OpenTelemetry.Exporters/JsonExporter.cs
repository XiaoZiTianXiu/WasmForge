// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;
using System.Globalization;
using System.Reflection;
using System.Text.Json;
using EpicGames.Core;
using OpenTelemetry;
using OpenTelemetry.Trace;

namespace EpicGames.OpenTelemetry.Exporters;

/// <summary>
/// An exporter that writes a JSON file to the given directory. The format of the JSON is bespoke to Epic.
/// </summary>
/// <param name="exportDirectory">The directory to write JSON output to.</param>
public class JsonExporter(DirectoryReference exportDirectory) : BaseExporter<Activity>
{
	/// <inheritdoc/>
	public override ExportResult Export(in Batch<Activity> batch)
	{
		lock (_lock)
		{
			foreach (Activity activity in batch)
			{
				_activities.Add(activity);
			}
		}

		return ExportResult.Success;
	}

	/// <inheritdoc/>
	protected override bool OnForceFlush(int timeoutMilliseconds)
	{
		if (!_lock.TryEnter(timeoutMilliseconds))
		{
			return false;
		}

		try
		{
			string telemetryScopeId = Environment.GetEnvironmentVariable("UE_TELEMETRY_SCOPE_ID") ?? "noscope";

			FileReference file;
			using (Process process = Process.GetCurrentProcess())
			{
				DirectoryReference.CreateDirectory(exportDirectory);

				string entryAssemblyName = Path.GetFileName(Assembly.GetEntryAssembly()!.Location);
				string fileName = $"{entryAssemblyName}.{telemetryScopeId}.{process.Id}.trace.json";
				file = FileReference.Combine(exportDirectory, fileName);
			}

			using FileStream fileStream = FileReference.Open(file, FileMode.Create, FileAccess.Write, FileShare.Read);
			using Utf8JsonWriter writer = new(fileStream);
			WriteSpans(writer);

			return true;
		}
		finally
		{
			_lock.Exit();
		}
	}

	/// <inheritdoc/>
	protected override bool OnShutdown(int timeoutMilliseconds)
	{
		return ForceFlush(timeoutMilliseconds) && base.OnShutdown(timeoutMilliseconds);
	}

	private readonly List<Activity> _activities = [];
	private readonly Lock _lock = new();

	private void WriteSpans(Utf8JsonWriter writer)
	{
		writer.WriteStartObject();
		writer.WriteStartArray("Spans"u8);
		foreach (Activity activity in _activities)
		{
			writer.WriteStartObject();
			writer.WriteString("Name"u8, activity.OperationName);

			foreach (KeyValuePair<string, string?> tag in activity.Tags)
			{
				if (tag is { Key: "Resource", Value: not null })
				{
					writer.WriteString("Resource"u8, tag.Value);
				}
				if (tag is { Key: "Service", Value: not null })
				{
					writer.WriteString("Service"u8, tag.Value);
				}
			}

			writer.WriteString("StartTime"u8, activity.StartTimeUtc.ToString("o", CultureInfo.InvariantCulture));
			writer.WriteString("FinishTime"u8, (activity.StartTimeUtc + activity.Duration).ToString("o", CultureInfo.InvariantCulture));
			writer.WriteString("SpanId"u8, activity.SpanId.ToHexString());
			writer.WriteString("ParentSpanId"u8, activity.ParentSpanId.ToHexString());
			writer.WriteEndObject();
		}
		writer.WriteEndArray();
		writer.WriteEndObject();
	}
}

/// <summary>
/// Extensions for the JSON exporter.
/// </summary>
public static class JsonExporterExtensions
{
#pragma warning disable CA1034 // Incorrectly reported for new extension syntax in dotnet 10
	extension(TracerProviderBuilder builder)
#pragma warning restore CA1034
	{
		/// <summary>
		/// Add a JSON exporter to the given tracer builder provider.
		/// </summary>
		public TracerProviderBuilder TryAddJsonExporter()
		{
			string? telemetryDir = Environment.GetEnvironmentVariable("UE_TELEMETRY_DIR");
			if (telemetryDir is null)
			{
				return builder;
			}

#pragma warning disable CA2000 // Type is owned by the service provider, should not be disposed.
			JsonExporter exporter = new(new(telemetryDir));
#pragma warning restore CA2000
			return builder.AddProcessor(sp => new SimpleActivityExportProcessor(exporter));
		}
	}
}