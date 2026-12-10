// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
namespace UnrealBuildTool.Rules
{
	public class RigLogicLib_Android : RigLogicLib
	{
		public RigLogicLib_Android(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDefinitions.Add("RL_AUTODETECT_SSE");
			PrivateDefinitions.Add("RL_AUTODETECT_NEON");
			PrivateDefinitions.Add("RL_AUTODETECT_HALF_FLOATS");
		}
	}
}