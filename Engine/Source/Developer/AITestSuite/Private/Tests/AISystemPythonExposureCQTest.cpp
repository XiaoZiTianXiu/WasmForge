// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Guards the reflection preconditions of unreal.AISystem. The Python wrapper generator exports the class through
// its PythonType meta, and the Project Settings page properties are then read and written through
// get_editor_property / set_editor_property, which only reach properties that carry CPF_Edit and not CPF_EditConst.

// AITestSuite is PrecompileForTargets.Any, so this file also builds into targets that have no CQTest.
#if WITH_AITESTSUITE_CQTEST

#include "CQTest.h"

#include "AISystem.h"
#include "UObject/UnrealType.h"

// WITH_AUTOMATION_TESTS is defined by Misc/AutomationTest.h, which CQTest.h pulls in, so this test cannot
// be hoisted above the includes.
#if WITH_AUTOMATION_TESTS

TEST_CLASS(FAISystemPythonExposureCQTest, "System.AI.AISystem.PythonExposure")
{
	TEST_METHOD(Class_IsMarkedPythonType)
	{
		ASSERT_THAT(IsTrue(UAISystem::StaticClass()->HasMetaData(TEXT("PythonType"))));
	}

	TEST_METHOD(ConfigProperties_AreEditableThroughPropertyAccess)
	{
		int32 NumConfigProperties = 0;
		for (TFieldIterator<FProperty> It(UAISystem::StaticClass(), EFieldIterationFlags::None); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_GlobalConfig) == false)
			{
				continue;
			}

			++NumConfigProperties;
			ASSERT_THAT(IsTrue(It->HasAllPropertyFlags(CPF_Edit), FString::Printf(TEXT("%s is not CPF_Edit"), *It->GetName())));
			ASSERT_THAT(IsFalse(It->HasAnyPropertyFlags(CPF_EditConst), FString::Printf(TEXT("%s is CPF_EditConst"), *It->GetName())));
		}

		ASSERT_THAT(IsTrue(NumConfigProperties > 0));
	}
};

#endif // WITH_AUTOMATION_TESTS
#endif // WITH_AITESTSUITE_CQTEST
