// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "NativeInputVariableTestTypes.h"
#include "Variables/UAFNativeSharedVariablesStructs.h"

TEST_CLASS(FUAFNativeSharedVariablesStructsTests, "Animation.UAF.Editor.NativeSharedVariablesStructs")
{
	TEST_METHOD(IsPickable_BlueprintTypeNativeStruct_IsPickable)
	{
		ASSERT_THAT(IsTrue(UE::UAF::Editor::IsPickableNativeSharedVariablesStruct(FUAFTestNativeInputSharedVariables::StaticStruct())));
	}

	TEST_METHOD(IsPickable_NonBlueprintTypeStruct_IsRejected)
	{
		ASSERT_THAT(IsFalse(UE::UAF::Editor::IsPickableNativeSharedVariablesStruct(FUAFTestNativeInternalSharedVariables::StaticStruct())));
		ASSERT_THAT(IsFalse(UE::UAF::Editor::IsPickableNativeSharedVariablesStruct(nullptr)));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
