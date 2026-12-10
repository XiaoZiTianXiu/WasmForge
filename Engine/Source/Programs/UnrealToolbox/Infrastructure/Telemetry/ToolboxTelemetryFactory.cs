// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics.CodeAnalysis;
using System.Text.Json;
using Microsoft.Extensions.Logging;

namespace UnrealToolbox
{
	static class ToolboxTelemetryFactory
	{
		const string InternalAudience = "internal";

		public static IToolboxTelemetry Create(TelemetryDeploySettings? deploySettings, ILoggerFactory loggerFactory)
			=> Create(deploySettings, loggerFactory, endpoint => new ToolboxDataRouterClient(endpoint), IsLicenseeFacingBuild);

		internal static IToolboxTelemetry Create(TelemetryDeploySettings? deploySettings, ILoggerFactory loggerFactory, Func<Uri, IToolboxTelemetrySender> createTelemetrySender, Func<bool>? isLicenseeFacingBuild = null)
		{
			string sessionId = ToolboxTelemetrySession.CreateSessionId();

			try
			{
				if (deploySettings == null || !deploySettings.Enabled || deploySettings.MaxQueueLength <= 0)
				{
					return new NullToolboxTelemetry(sessionId);
				}

				if (isLicenseeFacingBuild?.Invoke() ?? IsLicenseeFacingBuild())
				{
					return new NullToolboxTelemetry(sessionId);
				}

				if (deploySettings.DryRun)
				{
					ILogger<LoggingToolboxTelemetry> logger = loggerFactory.CreateLogger<LoggingToolboxTelemetry>();
					return new LoggingToolboxTelemetry(sessionId, logger);
				}

				if (!HasInternalAudience(deploySettings) || !TryCreateDataRouterEndpoint(deploySettings.EndpointUrl, out Uri? endpoint))
				{
					return new NullToolboxTelemetry(sessionId);
				}

				ILogger<DataRouterToolboxTelemetry> dataRouterLogger = loggerFactory.CreateLogger<DataRouterToolboxTelemetry>();
				IToolboxTelemetrySender? telemetrySender = null;
				try
				{
					telemetrySender = createTelemetrySender(endpoint);
					DataRouterToolboxTelemetry telemetry = new DataRouterToolboxTelemetry(sessionId, telemetrySender, deploySettings.MaxQueueLength, dataRouterLogger);
					telemetrySender = null;
					return telemetry;
				}
				finally
				{
					telemetrySender?.Dispose();
				}
			}
			catch (Exception ex)
			{
				ILogger logger = loggerFactory.CreateLogger(typeof(ToolboxTelemetryFactory).FullName!);
				logger.LogWarning(ex, "Telemetry setup failed, falling back to no-op telemetry: {Message}", ex.Message);
				return new NullToolboxTelemetry(sessionId);
			}
		}

		static bool HasInternalAudience(TelemetryDeploySettings deploySettings)
		{
			return deploySettings.Audience.Equals(InternalAudience, StringComparison.OrdinalIgnoreCase);
		}

		static bool TryCreateDataRouterEndpoint(string endpointUrl, [NotNullWhen(true)] out Uri? endpoint)
		{
			if (!Uri.TryCreate(endpointUrl, UriKind.Absolute, out endpoint))
			{
				return false;
			}

			return endpoint.Scheme == Uri.UriSchemeHttps;
		}

		static bool IsLicenseeFacingBuild()
		{
			return IsLicenseeFacingBuild(FindBuildVersionFile());
		}

		internal static bool IsLicenseeFacingBuild(FileInfo? buildVersionFile)
		{
			if (buildVersionFile == null)
			{
				return true;
			}

			try
			{
				using FileStream stream = buildVersionFile.OpenRead();
				using JsonDocument document = JsonDocument.Parse(stream);
				if (document.RootElement.TryGetProperty("IsLicenseeVersion", out JsonElement value) && value.TryGetInt32(out int isLicenseeVersion))
				{
					return isLicenseeVersion != 0;
				}
			}
			catch
			{
				// If Build.version cannot prove this is a non-licensee build, fail closed for DataRouter.
				return true;
			}

			return true;
		}

		static FileInfo? FindBuildVersionFile()
		{
			DirectoryInfo? directory = new DirectoryInfo(AppContext.BaseDirectory);
			while (directory != null)
			{
				FileInfo buildVersionFile = new FileInfo(Path.Combine(directory.FullName, "Build", "Build.version"));
				if (buildVersionFile.Exists)
				{
					return buildVersionFile;
				}

				buildVersionFile = new FileInfo(Path.Combine(directory.FullName, "Engine", "Build", "Build.version"));
				if (buildVersionFile.Exists)
				{
					return buildVersionFile;
				}

				directory = directory.Parent;
			}

			return null;
		}
	}
}
