// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "MassEQSBlueprintLibrary.h"
#include "MassEQSTypes.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMassEQSScriptAccessTest, "System.AI.Mass.EQS.ScriptAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMassEQSScriptAccessTest::RunTest(const FString& Parameters)
{
	// Scripts and Blueprints copy the entity info by its reflected properties (results returned to Python, values passed back,
	// Blueprint Equals); with nothing reflected those copies came back empty: handle i:0 sn:0 at the origin.
	const FMassEnvQueryEntityInfoBlueprintWrapper Source(FMassEnvQueryEntityInfo(5, 3, FTransform(FVector(10.0, 20.0, 30.0))));
	FMassEnvQueryEntityInfoBlueprintWrapper Copy;
	for (TFieldIterator<FProperty> It(FMassEnvQueryEntityInfoBlueprintWrapper::StaticStruct()); It; ++It)
	{
		It->CopyCompleteValue_InContainer(&Copy, &Source);
	}
	TestTrue(TEXT("A reflected copy keeps the entity handle"), Copy.GetEntityHandle() == FMassEntityHandle(5, 3));
	TestTrue(TEXT("and the cached position"), Copy.GetCachedEntityPosition().Equals(FVector(10.0, 20.0, 30.0)));
	TestTrue(TEXT("Reflected copies compare equal"), UMassEQSBlueprintLibrary::EntityComparison(Copy, Source));

	// Blueprint Equals, array Contains and Python compare by entity, like operator==: the cached transform does not count.
	const UScriptStruct* WrapperStruct = FMassEnvQueryEntityInfoBlueprintWrapper::StaticStruct();
	const FMassEnvQueryEntityInfoBlueprintWrapper Moved(FMassEnvQueryEntityInfo(5, 3, FTransform(FVector(99.0, 0.0, 0.0))));
	const FMassEnvQueryEntityInfoBlueprintWrapper Other(FMassEnvQueryEntityInfo(6, 1, FTransform(FVector(10.0, 20.0, 30.0))));
	TestTrue(TEXT("The same entity elsewhere is identical"), WrapperStruct->CompareScriptStruct(&Source, &Moved, 0));
	TestFalse(TEXT("Another entity at the same place is not"), WrapperStruct->CompareScriptStruct(&Source, &Other, 0));
	// Python's == falls back to CompareScriptStruct only for structs with native value equality, and to identity otherwise.
	TestTrue(TEXT("Python compares copies by value"), (WrapperStruct->StructFlags & STRUCT_IdenticalNative) != 0);

	AddExpectedError(TEXT("GetEnviromentQueryResultAsEntityInfo needs a query instance"), EAutomationExpectedErrorFlags::Contains, 1);
#if DO_BLUEPRINT_GUARD
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 1);
#endif
	TestTrue(TEXT("No query instance raises and returns nothing, instead of asserting"), UMassEQSBlueprintLibrary::GetEnviromentQueryResultAsEntityInfo(nullptr).IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
