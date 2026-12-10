// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace UnrealGameSyncCmd
{
	internal class CommandInfo
	{
		public string Name { get; }
		public Type Type { get; }
		public Type? OptionsType { get; }
		public string? Usage { get; }
		public string? Brief { get; }

		public CommandInfo(string name, Type type, Type? optionsType, string? usage, string? brief)
		{
			Name = name;
			Type = type;
			OptionsType = optionsType;
			Usage = usage;
			Brief = brief;
		}
	}
}
