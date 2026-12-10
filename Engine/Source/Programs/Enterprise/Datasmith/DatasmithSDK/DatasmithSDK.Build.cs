// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class DatasmithSDK : ModuleRules
	{
		public DatasmithSDK(ReadOnlyTargetRules Target)
			: base(Target)
		{
			CppStandard = CppStandardVersion.Cpp20;

			PublicIncludePathModuleNames.Add("Launch");

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"DatasmithCore",
					"DatasmithExporter",
					"DatasmithExporterUI",
					// Network layer
					"UdpMessaging",
				}
			);
		}
	}
}