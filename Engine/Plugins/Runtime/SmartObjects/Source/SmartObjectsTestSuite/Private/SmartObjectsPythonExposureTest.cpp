// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "SmartObjectDefinition.h"
#include "SmartObjectSettings.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "WorldConditionBase.h"
#include "WorldConditionSchema.h"
#include "WorldConditionTypes.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_METADATA

namespace UE::SmartObject::Tests::PythonExposure
{
	bool IsPythonTypeOnly(const UStruct& Struct)
	{
		bool bHasPythonType = false;
		for (const UStruct* Parent = &Struct; Parent != nullptr && !bHasPythonType; Parent = Parent->GetSuperStruct())
		{
			bHasPythonType = Parent->HasMetaData(TEXT("PythonType"));
		}
		return bHasPythonType && !Struct.GetBoolMetaData(TEXT("BlueprintType"));
	}
}

// PythonType meta exports these types (and their subclasses) to Python without adding Blueprint exposure.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsPythonExposureTypesTest, "System.AI.SmartObjects.PythonExposure.Types",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsPythonExposureTypesTest::RunTest(const FString& Parameters)
{
	using namespace UE::SmartObject::Tests::PythonExposure;

	const UClass* SmartObjectTestClass = FindObject<UClass>(nullptr, TEXT("/Script/SmartObjectsModule.SmartObjectSimpleQueryTest"));
	const UClass* SchemaClass = FindObject<UClass>(nullptr, TEXT("/Script/SmartObjectsModule.SmartObjectWorldConditionSchema"));
	const UScriptStruct* ObjectTagCondition = FindObject<UScriptStruct>(nullptr, TEXT("/Script/SmartObjectsModule.SmartObjectWorldConditionObjectTagQuery"));
	const UScriptStruct* SlotTagCondition = FindObject<UScriptStruct>(nullptr, TEXT("/Script/SmartObjectsModule.SmartObjectWorldConditionSlotTagQuery"));
	const UScriptStruct* ActorTagCondition = FindObject<UScriptStruct>(nullptr, TEXT("/Script/SmartObjectsModule.WorldCondition_SmartObjectActorTagQuery"));
	if (!TestNotNull(TEXT("SmartObjectSimpleQueryTest"), SmartObjectTestClass)
		|| !TestNotNull(TEXT("SmartObjectWorldConditionSchema"), SchemaClass)
		|| !TestNotNull(TEXT("SmartObjectWorldConditionObjectTagQuery"), ObjectTagCondition)
		|| !TestNotNull(TEXT("SmartObjectWorldConditionSlotTagQuery"), SlotTagCondition)
		|| !TestNotNull(TEXT("WorldCondition_SmartObjectActorTagQuery"), ActorTagCondition))
	{
		return false;
	}

	const UStruct* Types[] = {
		USmartObjectSettings::StaticClass(), USmartObjectBehaviorDefinition::StaticClass(), SmartObjectTestClass,
		UWorldConditionSchema::StaticClass(), SchemaClass, ObjectTagCondition, SlotTagCondition, ActorTagCondition,
		FWorldConditionContextDataRef::StaticStruct() };
	for (const UStruct* Type : Types)
	{
		TestTrue(FString::Printf(TEXT("%s is exported to Python only"), *Type->GetName()), IsPythonTypeOnly(*Type));
	}

	// Conditions are marked one by one: project conditions derive from the shared bases and keep their own exposure.
	TestFalse(TEXT("FWorldConditionBase is not marked"), FWorldConditionBase::StaticStruct()->HasMetaData(TEXT("PythonType")));

	// The details panel's combo writes Name; Index is resolved by the schema and stays out of reach.
	const FProperty* NameProperty = FWorldConditionContextDataRef::StaticStruct()->FindPropertyByName(TEXT("Name"));
	const FProperty* IndexProperty = FWorldConditionContextDataRef::StaticStruct()->FindPropertyByName(TEXT("Index"));
	if (TestNotNull(TEXT("Name property"), NameProperty) && TestNotNull(TEXT("Index property"), IndexProperty))
	{
		TestTrue(TEXT("Name is editable"), NameProperty->HasAnyPropertyFlags(CPF_Edit) && !NameProperty->HasAnyPropertyFlags(CPF_EditConst));
		TestFalse(TEXT("Index is not editable"), IndexProperty->HasAnyPropertyFlags(CPF_Edit));
	}
	return true;
}

// A Smart Object test created outside a testing actor (now easy from script) logs an error and stays inert instead of asserting.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmartObjectsPythonExposureStrayTestObjectTest, "System.AI.SmartObjects.PythonExposure.TestOutsideTestingActor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmartObjectsPythonExposureStrayTestObjectTest::RunTest(const FString& Parameters)
{
	const UClass* SmartObjectTestClass = FindObject<UClass>(nullptr, TEXT("/Script/SmartObjectsModule.SmartObjectSimpleQueryTest"));
	if (!TestNotNull(TEXT("SmartObjectSimpleQueryTest"), SmartObjectTestClass))
	{
		return false;
	}

	AddExpectedMessagePlain(TEXT("expected to be used only in ASmartObjectTestingActor"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 1);
	const UObject* Stray = NewObject<UObject>(GetTransientPackage(), SmartObjectTestClass);
	if (!TestNotNull(TEXT("The test object is created"), Stray))
	{
		return false;
	}

	const FObjectProperty* ActorProperty = CastField<FObjectProperty>(SmartObjectTestClass->FindPropertyByName(TEXT("SmartObjectTestingActor")));
	if (TestNotNull(TEXT("SmartObjectTestingActor property"), ActorProperty))
	{
		TestNull(TEXT("A test outside a testing actor has no actor"), ActorProperty->GetObjectPropertyValue_InContainer(Stray));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_METADATA
