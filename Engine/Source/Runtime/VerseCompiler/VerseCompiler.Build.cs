// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO; // for Path

public class VerseCompiler : ModuleRules
{
	public VerseCompiler(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bRequiresImplementModule = false;

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"uLangCore",
				"uLangJSON"
			}
		);

		// See no reference to this elsewhere. Remove after green-tests.
		//
		//string ModuleName = this.GetType().Name.ToUpper();
		//if (Target.Configuration != UnrealTargetConfiguration.Shipping)
		//{
		//	PublicDefinitions.Add(ModuleName + "_TESTAPI=" + ModuleName + "_API");
		//}
		//else
		//{
		//	PublicDefinitions.Add(ModuleName + "_TESTAPI=");
		//}

		bDisableAutoRTFMInstrumentation = true;

		CppCompileWarningSettings.SwitchUnhandledEnumeratorWarningLevel = WarningLevel.Error;
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
	}
}
