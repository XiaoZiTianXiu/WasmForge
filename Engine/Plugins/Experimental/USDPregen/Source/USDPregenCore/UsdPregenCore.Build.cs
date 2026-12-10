// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using System.Linq;

namespace UnrealBuildTool.Rules
{
	public class USDPregenCore : ModuleRules
	{
		public USDPregenCore(ReadOnlyTargetRules Target) : base(Target)
		{
			bUseRTTI = true;
			bLegalToDistributeObjectCode = true;
			bUseUnity = false;
			
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"UnrealUSDWrapper",
				}
			);

			UnrealUSDWrapper.CheckAndSetupUsdSdk(Target, this);
		}
	}
}