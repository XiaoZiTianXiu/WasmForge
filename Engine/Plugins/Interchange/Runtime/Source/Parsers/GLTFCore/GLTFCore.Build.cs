// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;

namespace UnrealBuildTool.Rules
{
	public class GLTFCore : ModuleRules
	{
		public GLTFCore(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddAll(
				"Core",
				"CoreUObject"
			);

			PrivateDependencyModuleNames.AddAll(
				"Draco",
				"Engine",
				"MeshDescription",
				"StaticMeshDescription",
				"Json",
				"RenderCore",
				"HTTP",
				"InterchangeCore"
			);
		}
	}
}
