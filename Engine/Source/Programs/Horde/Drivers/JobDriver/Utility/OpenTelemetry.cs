// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;
using System.Diagnostics.Metrics;
using EpicGames.Core;
using EpicGames.Horde.Utilities;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using OpenTelemetry.Exporter;
using OpenTelemetry.Logs;
using OpenTelemetry.Metrics;
using OpenTelemetry.Resources;
using OpenTelemetry.Trace;
using Serilog.Core;

namespace JobDriver.Utility;

/// <summary>
/// Serilog event enricher attaching trace and span ID for Datadog using current System.Diagnostics.Activity
/// </summary>
public class OpenTelemetryDatadogLogEnricher : ILogEventEnricher
{
	/// <inheritdoc />
	public void Enrich(Serilog.Events.LogEvent logEvent, ILogEventPropertyFactory propertyFactory)
	{
		if (Activity.Current != null)
		{
			string stringTraceId = Activity.Current.TraceId.ToString();
			string stringSpanId = Activity.Current.SpanId.ToString();
			string ddTraceId = Convert.ToUInt64(stringTraceId.Substring(16), 16).ToString();
			string ddSpanId = Convert.ToUInt64(stringSpanId, 16).ToString();

			logEvent.AddPropertyIfAbsent(propertyFactory.CreateProperty("dd.trace_id", ddTraceId));
			logEvent.AddPropertyIfAbsent(propertyFactory.CreateProperty("dd.span_id", ddSpanId));
		}
	}
}

/// <summary>
/// Helper for configuring OpenTelemetry
/// </summary>
public static class OpenTelemetryHelper
{
	private static readonly Tracer s_noOpTracer = TracerProvider.Default.GetTracer("NoOp");
	private static readonly Meter s_noOpMeter = new("NoOp");

	/// <summary>
	/// Configure OpenTelemetry in Horde and ASP.NET
	/// </summary>
	/// <param name="services">Service collection for DI</param>
	/// <param name="settings">Current server settings</param>
	/// <param name="serviceNameOverride">Optional service name override applied to all signals.</param>
	public static void Configure(IServiceCollection services, OpenTelemetrySettings settings, string? serviceNameOverride = null)
	{
		if (settings.Enabled)
		{
			string serviceName = serviceNameOverride ?? settings.ServiceName;
			services.AddOpenTelemetry()
				.WithTracing(builder => ConfigureTracing(builder, settings, serviceNameOverride))
				.WithMetrics(builder => ConfigureMetrics(builder, settings, serviceNameOverride));

			services.AddSingleton<Tracer>(sp => sp.GetRequiredService<TracerProvider>().GetTracer(serviceName));
			services.AddSingleton<Meter>(sp => sp.GetRequiredService<Meter>());
		}
		else
		{
			// Configure a no-op tracer and meters when OpenTelemetry is disabled as they are still used in the codebase
			services.AddSingleton(s_noOpTracer);
			services.AddSingleton(s_noOpMeter);
		}
	}

	private static void ConfigureTracing(TracerProviderBuilder builder, OpenTelemetrySettings settings, string? serviceNameOverride = null)
	{
		string serviceName = serviceNameOverride ?? settings.ServiceName;
		void DatadogHttpRequestEnricher(Activity activity, HttpRequestMessage message)
		{
			activity.SetTag("service.name", serviceName + "-http-client");
			activity.SetTag("operation.name", "http.request");
			string url = $"{message.Method} {message.Headers.Host}{message.RedactedRequestUri()?.LocalPath}";
			activity.DisplayName = url;
			activity.SetTag("resource.name", url);
		}

		builder
			.AddSource(serviceName)
			.AddHttpClientInstrumentation(options =>
			{
				if (settings.EnableDatadogCompatibility)
				{
					options.EnrichWithHttpRequestMessage = DatadogHttpRequestEnricher;
				}
			})
			.AddGrpcClientInstrumentation(options =>
			{
				if (settings.EnableDatadogCompatibility)
				{
					options.EnrichWithHttpRequestMessage = DatadogHttpRequestEnricher;
				}
			})
			.SetResourceBuilder(BuildResourceBuilder(settings, serviceNameOverride));

		if (settings.EnableConsoleExporter)
		{
			builder.AddConsoleExporter();
		}

		foreach ((string name, OpenTelemetryProtocolExporterSettings exporterSettings) in settings.ProtocolExporters)
		{
			builder.AddOtlpExporter(name, exporter =>
			{
				exporter.Endpoint = exporterSettings.Endpoint!;
				exporter.Protocol = Enum.TryParse(exporterSettings.Protocol, true, out OtlpExportProtocol protocol) ? protocol : OtlpExportProtocol.Grpc;
			});
		}
	}

	private static void ConfigureMetrics(MeterProviderBuilder builder, OpenTelemetrySettings settings, string? serviceNameOverride = null)
	{
		builder.AddMeter(serviceNameOverride ?? settings.ServiceName);
		builder.AddHttpClientInstrumentation();

		if (settings.EnableConsoleExporter)
		{
			builder.AddConsoleExporter();
		}

		foreach ((string name, OpenTelemetryProtocolExporterSettings exporterSettings) in settings.ProtocolExporters)
		{
			builder.AddOtlpExporter(name, exporter =>
			{
				exporter.Endpoint = exporterSettings.Endpoint!;
				exporter.Protocol = Enum.TryParse(exporterSettings.Protocol, true, out OtlpExportProtocol protocol) ? protocol : OtlpExportProtocol.Grpc;
			});
		}
	}

	/// <summary>
	/// Configure .NET logging with OpenTelemetry
	/// </summary>
	/// <param name="builder">Logging builder to modify</param>
	/// <param name="settings">Current server settings</param>
	/// <param name="serviceNameOverride">Optional service name override.</param>
	public static void ConfigureLogging(ILoggingBuilder builder, OpenTelemetrySettings settings, string? serviceNameOverride = null)
	{
		if (!settings.Enabled)
		{
			return;
		}

		builder.AddOpenTelemetry(options => ConfigureOtelLoggerOptions(options, settings, serviceNameOverride));
	}

	/// <summary>
	/// Apply the standard Horde OTel logging configuration to <paramref name="options"/>. Shared between
	/// <see cref="ConfigureLogging"/> and the dedicated OTel-only step logger factory in the driver.
	/// </summary>
	/// <param name="options">OTel logger options to configure</param>
	/// <param name="settings">Current OTel settings</param>
	/// <param name="serviceNameOverride">Optional service name override.</param>
	public static void ConfigureOtelLoggerOptions(OpenTelemetryLoggerOptions options, OpenTelemetrySettings settings, string? serviceNameOverride = null)
	{
		options.IncludeScopes = true;
		options.IncludeFormattedMessage = true;
		options.ParseStateValues = true;
		options.SetResourceBuilder(BuildResourceBuilder(settings, serviceNameOverride));

		if (settings.EnableConsoleExporter)
		{
			options.AddConsoleExporter();
		}

		foreach ((string name, OpenTelemetryProtocolExporterSettings exporterSettings) in settings.ProtocolExporters)
		{
			options.AddOtlpExporter(name, exporter =>
			{
				exporter.Endpoint = exporterSettings.Endpoint!;
				exporter.Protocol = Enum.TryParse(exporterSettings.Protocol, true, out OtlpExportProtocol protocol) ? protocol : OtlpExportProtocol.Grpc;
			});
		}
	}

	/// <summary>
	/// Build a resource builder describing this process for OpenTelemetry export.
	/// </summary>
	/// <param name="settings">Current OTel settings</param>
	/// <param name="serviceNameOverride">Optional service name override.</param>
	public static ResourceBuilder BuildResourceBuilder(OpenTelemetrySettings settings, string? serviceNameOverride = null)
	{
		List<KeyValuePair<string, object>> attributes = settings.Attributes.Select(x => new KeyValuePair<string, object>(x.Key, x.Value)).ToList();
		return ResourceBuilder.CreateDefault()
			.AddService(serviceNameOverride ?? settings.ServiceName, serviceNamespace: settings.ServiceNamespace, serviceVersion: settings.ServiceVersion)
			.AddAttributes(attributes)
			.AddTelemetrySdk()
			.AddEnvironmentVariableDetector();
	}
}
