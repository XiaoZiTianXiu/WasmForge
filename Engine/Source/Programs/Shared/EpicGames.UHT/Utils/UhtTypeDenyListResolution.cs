// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;

namespace EpicGames.UHT.Utils;

/// <summary>
/// The result of resolving a target's type deny list (UHTTargetSettings.TypeDenyListFile)
/// </summary>
/// <param name="Denied">The names that get no compiled-in registration</param>
/// <param name="Kept">Listed names that stay registered, each with the field that first referenced it, sorted by name</param>
public sealed record UhtTypeDenyListResolution(IReadOnlySet<string> Denied, IReadOnlyList<(string Type, string Field)> Kept);
