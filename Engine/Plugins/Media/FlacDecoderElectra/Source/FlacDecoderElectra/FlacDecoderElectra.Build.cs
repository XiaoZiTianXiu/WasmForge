// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class FlacDecoderElectra : ModuleRules
	{
		public FlacDecoderElectra(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
                    "ElectraBase",
					"ElectraCodecFactory",
					"ElectraDecoders",
                    "MP4Utilities",
					"libFLAC"
                });
		}
	}
}
