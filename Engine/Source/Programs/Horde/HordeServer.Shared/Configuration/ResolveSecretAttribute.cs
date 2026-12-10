// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Configuration;

/// <summary>
/// Convert a string representation of a secret to a concrete value during config updates
/// </summary>
[AttributeUsage(AttributeTargets.Property)]
public sealed class ResolveSecretAttribute : Attribute;
