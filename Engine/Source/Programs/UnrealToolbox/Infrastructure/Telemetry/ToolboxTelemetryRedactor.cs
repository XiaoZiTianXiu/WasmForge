// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	static class ToolboxTelemetryRedactor
	{
		const string UnknownValue = "unknown";

		static readonly HashSet<string> s_enumStringProperties = new HashSet<string>(StringComparer.Ordinal)
		{
			"authState",
			"errorKind",
			"installKind",
			"launchKind",
			"os",
			"platformRid",
			"reason",
			"shutdownReason",
			"sourceKind",
			"stage",
			"startupCatalogState",
			"startupFailureKind",
			"toolKind",
		};

		static readonly HashSet<string> s_identifierProperties = new HashSet<string>(StringComparer.Ordinal)
		{
			"deploymentId",
			"fromDeploymentId",
			"fromVersion",
			"toDeploymentId",
			"toVersion",
			"toolId",
		};

		static readonly HashSet<string> s_identifierListProperties = new HashSet<string>(StringComparer.Ordinal)
		{
			"enabledPlugins",
			"enabledSources",
		};

		static readonly HashSet<string> s_scalarProperties = new HashSet<string>(StringComparer.Ordinal)
		{
			"durationMs",
			"exitCode",
			"pendingUpdateOnClose",
			"requiresElevation",
			"returnedToolCount",
			"sourceConfigured",
			"success",
			"uptimeSeconds",
		};

		public static IReadOnlyDictionary<string, object?> RedactProperties(IReadOnlyDictionary<string, object?>? properties)
		{
			Dictionary<string, object?> redactedProperties = new Dictionary<string, object?>();
			if (properties == null)
			{
				return redactedProperties;
			}

			foreach ((string propertyName, object? propertyValue) in properties)
			{
				if (!IsSafePropertyName(propertyName))
				{
					continue;
				}

				if (TryRedactValue(propertyName, propertyValue, out object? redactedValue))
				{
					redactedProperties[propertyName] = redactedValue;
				}
			}

			return redactedProperties;
		}

		public static ToolboxTelemetryEvent RedactEvent(ToolboxTelemetryEvent telemetryEvent)
		{
			// Sinks can defensively re-run redaction so dry-run logs and transport payloads share one privacy boundary.
			string eventName = IsSafeEventName(telemetryEvent.EventName) ? telemetryEvent.EventName : "Toolbox.Unknown";
			string sessionId = IsSafeIdentifier(telemetryEvent.TelemetrySessionId) ? telemetryEvent.TelemetrySessionId.Trim() : UnknownValue;
			string appVersion = RedactCommonString(telemetryEvent.AppVersion);
			string buildChannel = RedactCommonString(telemetryEvent.BuildChannel);

			return new ToolboxTelemetryEvent(
				eventName,
				ToolboxTelemetrySchema.SchemaVersion,
				sessionId,
				appVersion,
				buildChannel,
				telemetryEvent.TimestampUtc.ToUniversalTime(),
				RedactProperties(telemetryEvent.Properties));
		}

		public static string RedactCommonString(string? value)
		{
			if (String.IsNullOrWhiteSpace(value))
			{
				return UnknownValue;
			}

			string trimmedValue = value.Trim();
			if (IsSafeIdentifier(trimmedValue))
			{
				return trimmedValue;
			}

			return UnknownValue;
		}

		public static bool IsSafeIdentifier(string? value)
		{
			if (String.IsNullOrWhiteSpace(value))
			{
				return false;
			}

			string trimmedValue = value.Trim();
			if (trimmedValue.Length > 128
				|| trimmedValue.Contains("://", StringComparison.Ordinal)
				|| trimmedValue.Contains('\\', StringComparison.Ordinal)
				|| trimmedValue.Contains('/', StringComparison.Ordinal)
				|| trimmedValue.Contains('@', StringComparison.Ordinal))
			{
				return false;
			}

			for (int idx = 0; idx < trimmedValue.Length; idx++)
			{
				char character = trimmedValue[idx];
				if (!Char.IsAsciiLetterOrDigit(character) && character != '.' && character != '_' && character != '-' && character != '+')
				{
					return false;
				}
			}

			return true;
		}

		public static bool IsSafeEventName(string? value)
		{
			if (String.IsNullOrWhiteSpace(value) || !value.StartsWith("Toolbox.", StringComparison.Ordinal) || value.Length > 128)
			{
				return false;
			}

			for (int idx = 0; idx < value.Length; idx++)
			{
				char character = value[idx];
				if (!Char.IsAsciiLetterOrDigit(character) && character != '.')
				{
					return false;
				}
			}

			return true;
		}

		static bool TryRedactValue(string propertyName, object? propertyValue, out object? redactedValue)
		{
			redactedValue = null;

			if (propertyValue == null)
			{
				return false;
			}

			if (propertyValue is Enum enumValue)
			{
				if (!s_enumStringProperties.Contains(propertyName))
				{
					return false;
				}

				redactedValue = ToTelemetryString(enumValue);
				return true;
			}

			if (propertyValue is string stringValue)
			{
				return TryRedactString(propertyName, stringValue, out redactedValue);
			}

			if (propertyValue is IEnumerable<string> stringValues)
			{
				return TryRedactStringList(propertyName, stringValues, out redactedValue);
			}

			if (!s_scalarProperties.Contains(propertyName))
			{
				return false;
			}

			// Non-finite values can fail strict JSON serialization, which would risk dropping a whole event batch.
			if (propertyValue is float floatValue)
			{
				if (!Single.IsFinite(floatValue))
				{
					return false;
				}

				redactedValue = propertyValue;
				return true;
			}

			if (propertyValue is double doubleValue)
			{
				if (!Double.IsFinite(doubleValue))
				{
					return false;
				}

				redactedValue = propertyValue;
				return true;
			}

			// Safe property names are not enough. Keep runtime shapes narrow so trusted fields cannot carry paths or exception objects.
			if (propertyValue is bool
				|| propertyValue is byte
				|| propertyValue is sbyte
				|| propertyValue is short
				|| propertyValue is ushort
				|| propertyValue is int
				|| propertyValue is uint
				|| propertyValue is long
				|| propertyValue is ulong
				|| propertyValue is decimal)
			{
				redactedValue = propertyValue;
				return true;
			}

			return false;
		}

		static bool TryRedactString(string propertyName, string value, out object? redactedValue)
		{
			redactedValue = null;

			if (s_identifierProperties.Contains(propertyName))
			{
				if (IsSafeIdentifier(value))
				{
					redactedValue = value.Trim();
					return true;
				}

				return false;
			}

			if (s_enumStringProperties.Contains(propertyName) && IsSafeIdentifier(value))
			{
				redactedValue = value.Trim();
				return true;
			}

			return false;
		}

		static bool TryRedactStringList(string propertyName, IEnumerable<string> values, out object? redactedValue)
		{
			redactedValue = null;
			if (!s_identifierListProperties.Contains(propertyName))
			{
				return false;
			}

			List<string> redactedValues = new List<string>();
			foreach (string value in values)
			{
				if (IsSafeIdentifier(value))
				{
					redactedValues.Add(value.Trim());
				}
			}

			if (redactedValues.Count == 0)
			{
				return false;
			}

			redactedValue = redactedValues;
			return true;
		}

		static bool IsSafePropertyName(string value)
		{
			if (String.IsNullOrWhiteSpace(value) || !Char.IsAsciiLetterLower(value[0]) || value.Length > 64)
			{
				return false;
			}

			for (int idx = 0; idx < value.Length; idx++)
			{
				char character = value[idx];
				if (!Char.IsAsciiLetterOrDigit(character))
				{
					return false;
				}
			}

			return true;
		}

		static string ToTelemetryString(Enum value)
		{
			string enumName = value.ToString();
			return Char.ToLowerInvariant(enumName[0]) + enumName.Substring(1);
		}
	}
}
