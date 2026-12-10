// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace EpicGames.IoStore
{
	public record BulkDataCookedIndex(byte Value = 0)
	{
		public bool IsValid => Value != 0;
	}
}