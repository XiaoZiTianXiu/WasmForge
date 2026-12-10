// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CascadeToNiagaraConverter : ModuleRules
{
	public CascadeToNiagaraConverter(ReadOnlyTargetRules Target) : base(Target)
	{
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CascadeRuntime",
				"MessageLog",
			}
		);	
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
              	"NiagaraCore",
				"Engine",
				"AssetRegistry",
				"Niagara",
				"NiagaraEditor",
				"CoreUObject",
				"Slate",
				"SlateCore",
				"PythonScriptPlugin",
			}
		);

        PublicIncludePathModuleNames.AddRange(
            new string[]
            {
				"Sequencer",
			}
		);

	}
}
