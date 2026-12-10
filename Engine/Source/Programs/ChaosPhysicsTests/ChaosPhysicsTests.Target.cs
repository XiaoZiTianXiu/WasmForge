// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.All)]
 public class ChaosPhysicsTestsTarget : ChaosTestHarnessTarget
 {
     public ChaosPhysicsTestsTarget(TargetInfo Target) : base(Target)
     {
		TestTargetRules.bTestsRequireEngine = true;
     }
 }