// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics;

namespace EpicGames.IoStore
{
	[DebuggerDisplay("{Value,h}")]
	public record PackageId(ulong Value = 0)
	{
		public bool IsValid => Value != 0;
	}
}
