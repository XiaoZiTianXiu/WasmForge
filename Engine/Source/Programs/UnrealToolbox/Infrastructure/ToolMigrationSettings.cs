// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Horde.Tools;

namespace UnrealToolbox
{
	class ToolMigrationEntry
	{
		public ToolId UgsToolId { get; set; }
		public ToolId HordeToolId { get; set; }
		public string DisplayName { get; set; } = String.Empty;
	}

	class ToolMigrationSettings
	{
		public List<ToolMigrationEntry> Migrations { get; set; } = new List<ToolMigrationEntry>();
	}
}
