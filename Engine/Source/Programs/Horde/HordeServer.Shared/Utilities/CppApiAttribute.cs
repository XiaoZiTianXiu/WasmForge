// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace HordeServer.Utilities
{
	/// <summary>
	/// Indicates that requests and responses should be included in the exported C++ API
	/// </summary>
	[AttributeUsage(AttributeTargets.Class)]
	public sealed class CppApiAttribute : Attribute
	{
	}
}
