// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class D3D12VideoDecodersElectra : ModuleRules
	{
		protected virtual bool bIsDefaultDisabledOnPlatform
		{
			get
			{
				return false;
			}
		}
		protected virtual bool bIsDefaultIgnoredOnPlatform
		{
			get
			{
				return true;
			}
		}

		public D3D12VideoDecodersElectra(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDefinitions.Add("ELECTRA_DECODERS_D3D12VIDEO_DISABLED_ON_PLATFORM=" + (bIsDefaultDisabledOnPlatform ? "1" : "0"));
			PublicDefinitions.Add("ELECTRA_DECODERS_D3D12VIDEO_IGNORED_ON_PLATFORM=" + (bIsDefaultIgnoredOnPlatform ? "1" : "0"));
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
                    "RHI",
					"ElectraBase",
                    "ElectraSamples",
					"ElectraCodecFactory",
					"ElectraDecoders"
                });

			PrivateIncludePathModuleNames.Add("D3D12RHI");
		}
	}
}
