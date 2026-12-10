// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.Analytics.Telemetry
{
	/// <summary>
	/// Attribute to annoatate that table generation should run on the type.
	/// </summary>
	[AttributeUsage(AttributeTargets.Class | AttributeTargets.Struct)]
	public sealed class AnalyticsTableGenAttribute : System.Attribute { }
}