// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class UAFACLPlugin_Android : UAFACLPlugin
	{
		public UAFACLPlugin_Android(ReadOnlyTargetRules Target) : base(Target)
		{
			// The Android toolchain does NOT fully support C++20, it lacks support for std::bit_cast
			PrivateDefinitions.Add("UE_RTM_NO_BIT_CAST");
		}
	}
}
