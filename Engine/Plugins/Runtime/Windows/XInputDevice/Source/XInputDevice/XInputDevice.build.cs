// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace UnrealBuildTool.Rules
{
	public class XInputDevice : ModuleRules
	{
		public XInputDevice(ReadOnlyTargetRules Target) : base(Target)
		{
			// Uncomment this line to make for easier debugging
			//OptimizeCode = CodeOptimization.Never;
						
			// Enable cast warnings as errors
			CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
			
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"ApplicationCore",
					"Engine",
					"InputDevice",
				}
			);

			// XInput is only supported on Windows
			if (Target.IsInPlatformGroup(UnrealPlatformGroup.Windows))
			{
				AddEngineThirdPartyPrivateStaticDependencies(Target,
					"XInput"
				);
			}
			else
			{
				Console.Error.Write("XInput is only supported on the Windows target platform group!");
			}
		}
	}
}