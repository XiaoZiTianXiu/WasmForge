// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GaussianSplatNiagara : ModuleRules
	{
		public GaussianSplatNiagara(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new[]
				{
					"Core",
					"GaussianSplat",
					"Niagara",
					"NiagaraCore"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new[]
				{
					"CoreUObject",
					"Engine",
					"Projects",
					"Renderer",
					"RenderCore",
					"RHI",
					"Slate",
					"SlateCore",
					"VectorVM",
					"GaussianSplatShader",
					"GaussianSplatSceneViewExtension",
					"GaussianSplatNiagaraShader"
				}
			);
		}
	}
}
