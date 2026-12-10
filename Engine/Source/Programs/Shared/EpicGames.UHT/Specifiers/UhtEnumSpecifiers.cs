// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Diagnostics.CodeAnalysis;
using EpicGames.Core;
using EpicGames.UHT.Tables;
using EpicGames.UHT.Types;
using EpicGames.UHT.Utils;

namespace EpicGames.UHT.Parsers
{

	/// <summary>
	/// Collection of UENUM specifiers
	/// </summary>
	[UnrealHeaderTool]
	[SuppressMessage("CodeQuality", "IDE0051:Remove unused private members", Justification = "Attribute accessed method")]
	public static class UhtEnumSpecifiers
	{
		[UhtSpecifier(Extends = UhtTableNames.Enum, ValueType = UhtSpecifierValueType.None)]
		private static void FlagsSpecifier(UhtSpecifierContext specifierContext)
		{
			UhtEnum enumObj = (UhtEnum)specifierContext.Type;
			enumObj.EnumFlags |= EEnumFlags.Flags;
		}

		[UhtSpecifier(Extends = UhtTableNames.Enum, ValueType = UhtSpecifierValueType.None)]
		private static void MinimalAPISpecifier(UhtSpecifierContext specifierContext)
		{
			UhtEnum enumObj = (UhtEnum)specifierContext.Type;
			enumObj.EnumExportFlags |= UhtEnumExportFlags.MinimalAPI;
		}
	}
}
