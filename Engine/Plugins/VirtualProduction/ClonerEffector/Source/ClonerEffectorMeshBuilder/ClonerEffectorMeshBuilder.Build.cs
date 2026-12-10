// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ClonerEffectorMeshBuilder : ModuleRules
{
    public ClonerEffectorMeshBuilder(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core"
            }
        );

        PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "CoreUObject",
                "DynamicMesh",
                "Engine",
                "GeometryCore",
                "GeometryFramework",
                "GeometryScriptingCore",
                "MeshConversion",
				"MeshDescription",
				"ModelingComponents",
                "Niagara",
                "NiagaraCore",
                "ProceduralMeshComponent",
                "StaticMeshDescription"
            }
        );
        
        ShortName = "CEMB";
    }
}