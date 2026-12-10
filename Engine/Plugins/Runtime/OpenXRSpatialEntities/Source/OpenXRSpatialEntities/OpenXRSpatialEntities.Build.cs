// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class OpenXRSpatialEntities : ModuleRules
	{
		public OpenXRSpatialEntities(ReadOnlyTargetRules Target)
			: base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"ApplicationCore",
					"HeadMountedDisplay",
					"OpenXRHMD",
					"XRBase",
				}
			);

			AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenXR");

			if (Target.Platform == UnrealTargetPlatform.Android)
			{
				// Inject the Horizon OS permissions the Meta Quest OpenXR loader
				// requires before it will advertise the XR_EXT_spatial_entity
				// family. The APL XML lives next to this Build.cs; register it
				// with a path relative to the engine root so packaged builds
				// can locate it at any project depth.
				string PluginPath = Utils.MakePathRelativeTo(ModuleDirectory, Target.RelativeEnginePath);
				AdditionalPropertiesForReceipt.Add("AndroidPlugin", Path.Combine(PluginPath, "OpenXRSpatialEntities_APL.xml"));
			}
		}
	}
}
