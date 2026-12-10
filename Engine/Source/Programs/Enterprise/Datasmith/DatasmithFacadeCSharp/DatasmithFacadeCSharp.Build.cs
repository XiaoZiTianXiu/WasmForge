// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DatasmithFacadeCSharp : ModuleRules
	{
		public DatasmithFacadeCSharp(ReadOnlyTargetRules Target)
			: base(Target)
		{
			bUseRTTI = true;

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"DatasmithCore",
					"DatasmithExporter",
					"DatasmithExporterUI",
					"DatasmithFacade",
					"UdpMessaging", // required for DirectLink networking
				}
			);

			bRequiresImplementModule = false;
		}
	}
}
