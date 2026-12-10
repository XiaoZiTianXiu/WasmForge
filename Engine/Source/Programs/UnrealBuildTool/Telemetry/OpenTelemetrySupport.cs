// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

global using static UnrealBuildTool.OpenTelemetrySupport;
using OpenTelemetry.Trace;

namespace UnrealBuildTool;

/// <summary>
/// Helpers for using OpenTelemetry.
/// </summary>
public static class OpenTelemetrySupport
{
	/// <summary>
	/// The OpenTelemetry tracer for UnrealBuildTool.
	/// </summary>
	public static Tracer UbtTracer => OpenTelemetrySupportInternal.UbtTracerProvider.GetTracer("UnrealBuildTool");
}

internal static class OpenTelemetrySupportInternal
{
	/// <summary>
	/// The tracer provider for UBT. Important: do not set this outside of UBT's Main method.
	///
	/// Initialized to a no-op tracer to allow existing calls from e.g. UAT to function without
	/// having to re-architect everything for dependency injection.
	/// </summary>
	internal static TracerProvider UbtTracerProvider { get; set; } = TracerProvider.Default;
}