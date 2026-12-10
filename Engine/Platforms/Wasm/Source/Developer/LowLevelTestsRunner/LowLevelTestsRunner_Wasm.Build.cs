// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The web platform's low-level test runner: main() on the program's pthread (-sPROXY_TO_PTHREAD), Private/Platform/WasmTestRunner.cpp.

namespace UnrealBuildTool.Rules
{
	public class LowLevelTestsRunner_Wasm : LowLevelTestsRunner
	{
		public LowLevelTestsRunner_Wasm(ReadOnlyTargetRules Target) : base(Target)
		{
		}
	}
}
