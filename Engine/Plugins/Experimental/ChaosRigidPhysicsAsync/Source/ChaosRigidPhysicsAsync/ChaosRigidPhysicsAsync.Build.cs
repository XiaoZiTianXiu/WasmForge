// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Linq;
using System.Collections.Generic;

namespace UnrealBuildTool.Rules
{
    public class ChaosRigidPhysicsAsync : ModuleRules
    {
        public ChaosRigidPhysicsAsync(ReadOnlyTargetRules Target) : base(Target)
        {
            PublicDependencyModuleNames.AddRange(
                new string[] {
                "Core",
                "CoreUObject",
				"Engine",
                "RigidPhysics",
				}
			);

			SetupModulePhysicsSupport(Target);
			
			//CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
			//StaticAnalyzerDisabledCheckers.Add("cplusplus.NewDeleteLeaks"); // To be reevalulated, believed to be invalid warnings.
			//StaticAnalyzerDisabledCheckers.Add("core.UndefinedBinaryOperatorResult"); // Invalid warning in mass property calculation.
		}
    }
}
