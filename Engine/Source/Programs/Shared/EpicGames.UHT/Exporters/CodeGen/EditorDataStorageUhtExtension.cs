// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Text;
using EpicGames.UHT.Tables;
using EpicGames.UHT.Types;
using EpicGames.UHT.Utils;

namespace EditorDataStorageUhtExtension
{
	[UnrealHeaderTool]
	sealed class Extension
	{
		private const string DynamicTemplateMetadata = "EditorDataStorage_DynamicColumnTemplate";

		[UhtCodeGeneratorInjector(
			UhtType = typeof(UhtScriptStruct),
			Location = UhtCodeGeneratorInjectionLocation.GeneratedMacro)]
		public static void InjectDynamicColumnTemplateStaticAttribute(StringBuilder builder, UhtType uhtType, int leadingTabs, string eolSequence)
		{
			if (uhtType.MetaData.ContainsKey(DynamicTemplateMetadata))
			{
				builder.Append('\t', leadingTabs).Append("struct EditorDataStorage_DynamicColumnTemplate{};").Append(eolSequence);
			}
		}
	}
}