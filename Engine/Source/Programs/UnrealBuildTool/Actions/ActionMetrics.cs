// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace UnrealBuildTool;

/// <summary>
/// Metrics for the execution of an action.
/// </summary>
/// <param name="ExecutionTime">The wall-clock time the action took to execute.</param>
/// <param name="ProcessorTime">The amount of CPU time the action took to execute.</param>
/// <param name="PeakMemoryBytes">The peak amount of memory, in bytes, used by the action.</param>
internal readonly record struct ActionMetrics(TimeSpan ExecutionTime, TimeSpan ProcessorTime, ulong PeakMemoryBytes);
