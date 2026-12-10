// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Xunit;

namespace UnrealToolbox.Tests
{
	public class TelemetryFoundationTests
	{
		[Fact]
		public void EventBuilderAddsCommonFields()
		{
			DateTimeOffset timestamp = new(2026, 5, 27, 12, 34, 56, TimeSpan.Zero);
			ToolboxTelemetryEventBuilder builder = new("session-1", "1.2.3", "internal", () => timestamp);

			ToolboxTelemetryEvent telemetryEvent = builder.Create(ToolboxTelemetryEventNames.AppProcessStarted);

			Assert.Equal(ToolboxTelemetryEventNames.AppProcessStarted, telemetryEvent.EventName);
			Assert.Equal(ToolboxTelemetrySchema.SchemaVersion, telemetryEvent.SchemaVersion);
			Assert.Equal("session-1", telemetryEvent.TelemetrySessionId);
			Assert.Equal("1.2.3", telemetryEvent.AppVersion);
			Assert.Equal("internal", telemetryEvent.BuildChannel);
			Assert.Equal(timestamp, telemetryEvent.TimestampUtc);
			Assert.Empty(telemetryEvent.Properties);
		}

		[Fact]
		public void EventBuilderNormalizesSessionId()
		{
			ToolboxTelemetryEventBuilder builder = new(" session-1 ", "1.2.3", "internal");

			ToolboxTelemetryEvent telemetryEvent = builder.Create(ToolboxTelemetryEventNames.AppProcessStarted);

			Assert.Equal("session-1", builder.SessionId);
			Assert.Equal("session-1", telemetryEvent.TelemetrySessionId);
		}

		[Fact]
		public void EventBuilderRedactsUnsafeCommonFields()
		{
			ToolboxTelemetryEventBuilder builder = new("session-1", @"C:\Users\someone\build", "https://example.invalid/channel", () => DateTimeOffset.UtcNow);

			ToolboxTelemetryEvent telemetryEvent = builder.Create(ToolboxTelemetryEventNames.AppProcessStarted);

			Assert.Equal("unknown", telemetryEvent.AppVersion);
			Assert.Equal("unknown", telemetryEvent.BuildChannel);
		}

		[Fact]
		public void EventBuilderRejectsInvalidEventNames()
		{
			ToolboxTelemetryEventBuilder builder = new("session-1", "1.2.3", "internal");

			Assert.Throws<ArgumentException>(() => builder.Create("Toolbox.AppStarted;Bad"));
			Assert.Throws<ArgumentException>(() => builder.Create("Other.AppStarted"));
		}

		[Fact]
		public void RedactorKeepsOnlyApprovedStringPayloads()
		{
			Dictionary<string, object?> properties = new()
			{
				["sourceKind"] = "horde",
				["toolId"] = "unreal-toolbox",
				["deploymentId"] = @"C:\Users\someone\tool",
				["rawException"] = "System.Exception: token=secret",
				["durationMs"] = 123,
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			Assert.Equal("horde", redactedProperties["sourceKind"]);
			Assert.Equal("unreal-toolbox", redactedProperties["toolId"]);
			Assert.Equal(123, redactedProperties["durationMs"]);
			Assert.False(redactedProperties.ContainsKey("deploymentId"));
			Assert.False(redactedProperties.ContainsKey("rawException"));
		}

		[Fact]
		public void RedactorFiltersIdentifierLists()
		{
			Dictionary<string, object?> properties = new()
			{
				["enabledPlugins"] = new[] { "Tools", "GitHubMarketplace", @"C:\Users\someone", "User Name" },
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			List<string> enabledPlugins = Assert.IsType<List<string>>(redactedProperties["enabledPlugins"]);
			string[] expected = ["Tools", "GitHubMarketplace"];
			Assert.Equal(expected, actual: enabledPlugins);
		}

		[Fact]
		public void RedactorConvertsEnumsToTelemetryStrings()
		{
			Dictionary<string, object?> properties = new()
			{
				["sourceKind"] = ToolboxTelemetrySourceKind.UnrealGameSync,
				["errorKind"] = ToolboxTelemetryErrorKind.MsiBusy,
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			Assert.Equal("unrealGameSync", redactedProperties["sourceKind"]);
			Assert.Equal("msiBusy", redactedProperties["errorKind"]);
		}

		[Fact]
		public void RedactorDropsScalarPropertiesWithUnlistedNames()
		{
			Dictionary<string, object?> properties = new()
			{
				["durationMs"] = 123,
				["success"] = true,
				["pid"] = 4567,
				["isAdmin"] = true,
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			Assert.Equal(123, redactedProperties["durationMs"]);
			Assert.Equal(true, redactedProperties["success"]);
			Assert.False(redactedProperties.ContainsKey("pid"));
			Assert.False(redactedProperties.ContainsKey("isAdmin"));
		}

		[Fact]
		public void RedactorDropsValuesWithUnapprovedRuntimeShapes()
		{
			Dictionary<string, object?> properties = new()
			{
				["durationMs"] = @"C:\Users\someone",
				["success"] = new InvalidOperationException("token=secret"),
				["returnedToolCount"] = new[] { "one", "two" },
				["sourceKind"] = new Uri("https://example.invalid/source"),
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			Assert.Empty(redactedProperties);
		}

		[Fact]
		public void RedactorDropsEnumPropertiesWithUnlistedNames()
		{
			Dictionary<string, object?> properties = new()
			{
				["sourceKind"] = ToolboxTelemetrySourceKind.Horde,
				["userKind"] = ToolboxTelemetrySourceKind.Horde,
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			Assert.Equal("horde", redactedProperties["sourceKind"]);
			Assert.False(redactedProperties.ContainsKey("userKind"));
		}

		[Fact]
		public void RedactorDropsNonFiniteFloatingPointValues()
		{
			Dictionary<string, object?> properties = new()
			{
				["durationMs"] = float.NaN,
				["returnedToolCount"] = double.PositiveInfinity,
				["uptimeSeconds"] = 12.5,
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			Assert.False(redactedProperties.ContainsKey("durationMs"));
			Assert.False(redactedProperties.ContainsKey("returnedToolCount"));
			Assert.Equal(12.5, Assert.IsType<double>(redactedProperties["uptimeSeconds"]));
		}

		[Fact]
		public void RedactorKeepsPendingUpdateStateNamedForShutdownBoundary()
		{
			Dictionary<string, object?> properties = new()
			{
				["pendingUpdateOnClose"] = true,
				["pendingUpdateApplied"] = true,
			};

			IReadOnlyDictionary<string, object?> redactedProperties = ToolboxTelemetryRedactor.RedactProperties(properties);

			Assert.Equal(true, redactedProperties["pendingUpdateOnClose"]);
			Assert.False(redactedProperties.ContainsKey("pendingUpdateApplied"));
		}

		[Fact]
		public void NullTelemetryNeverThrowsOrBlocks()
		{
			NullToolboxTelemetry telemetry = new("session-1");
			ToolboxTelemetryEventBuilder builder = new(telemetry.SessionId, "1.2.3", "internal");
			ToolboxTelemetryEvent telemetryEvent = builder.Create(ToolboxTelemetryEventNames.AppProcessStarted);

			telemetry.Record(telemetryEvent);
			Task flushTask = telemetry.FlushAsync(TimeSpan.FromSeconds(1), CancellationToken.None);

			Assert.True(flushTask.IsCompletedSuccessfully);
		}

		[Fact]
		public void SessionIdsAreRandomNormalizedIdentifiers()
		{
			string firstSessionId = ToolboxTelemetrySession.CreateSessionId();
			string secondSessionId = ToolboxTelemetrySession.CreateSessionId();

			Assert.NotEqual(firstSessionId, secondSessionId);
			Assert.True(ToolboxTelemetryRedactor.IsSafeIdentifier(firstSessionId));
			Assert.True(ToolboxTelemetryRedactor.IsSafeIdentifier(secondSessionId));
			Assert.Equal(32, firstSessionId.Length);
			Assert.Equal(32, secondSessionId.Length);
		}
	}
}
