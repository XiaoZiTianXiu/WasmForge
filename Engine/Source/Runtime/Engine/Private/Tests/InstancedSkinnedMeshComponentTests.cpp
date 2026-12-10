// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/InstancedSkinnedMeshComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FInstancedSkinnedMeshComponentModifyTest,
	"System.Engine.Components.InstancedSkinnedMeshComponent.ModifyOnlyOnChange",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FInstancedSkinnedMeshComponentModifyTest::RunTest(const FString& Parameters)
{
	UInstancedSkinnedMeshComponent* Component = NewObject<UInstancedSkinnedMeshComponent>();
	Component->SetNumCustomDataFloats(2);
	const FPrimitiveInstanceId InstanceId = Component->AddInstance(FTransform::Identity, 0);

	int32 NumModifies = 0;
	const FDelegateHandle ModifiedHandle = FCoreUObjectDelegates::OnObjectModified.AddLambda([Component, &NumModifies](UObject* Object)
	{
		if (Object == Component)
		{
			++NumModifies;
		}
	});

	// Modified objects are reported once per frame, so each operation starts a new frame for the component.
	const auto CountModifies = [Component, &NumModifies](TFunctionRef<void()> Operation)
	{
		FCoreUObjectDelegates::ObjectsModifiedThisFrame.Remove(Component);
		NumModifies = 0;
		Operation();
		return NumModifies;
	};

	const TArray<FPrimitiveInstanceId> NoInstances;
	TestEqual(TEXT("Removing no instances does not modify"), CountModifies([&] { Component->RemoveInstances(NoInstances); }), 0);

	const float Values[] = { 1.0f, 2.0f };
	TestEqual(TEXT("Changing custom data modifies"), CountModifies([&] { Component->SetCustomData(InstanceId, MakeArrayView(Values)); }), 1);
	TestEqual(TEXT("Setting unchanged custom data does not modify"), CountModifies([&] { Component->SetCustomData(InstanceId, MakeArrayView(Values)); }), 0);

	TestEqual(TEXT("Changing a custom data value modifies"), CountModifies([&] { Component->SetCustomDataValue(InstanceId, 1, 3.0f); }), 1);
	TestEqual(TEXT("Setting an unchanged custom data value does not modify"), CountModifies([&] { Component->SetCustomDataValue(InstanceId, 1, 3.0f); }), 0);

	float StoredValues[2] = {};
	Component->GetCustomData(InstanceId, MakeArrayView(StoredValues));
	TestEqual(TEXT("Custom data keeps the latest values"), StoredValues[0], 1.0f);
	TestEqual(TEXT("Custom data value keeps the latest value"), StoredValues[1], 3.0f);

	const TArray<FPrimitiveInstanceId> OneInstance = { InstanceId };
	TestEqual(TEXT("Removing an instance modifies"), CountModifies([&] { Component->RemoveInstances(OneInstance); }), 1);
	TestEqual(TEXT("Removed instance is gone"), Component->GetInstanceCount(), 0);

	FCoreUObjectDelegates::OnObjectModified.Remove(ModifiedHandle);

	// A listener that adds instances during Modify reallocates the custom data before the setter writes it.
	{
		UInstancedSkinnedMeshComponent* GrowingComponent = NewObject<UInstancedSkinnedMeshComponent>();
		GrowingComponent->SetNumCustomDataFloats(2);
		const FPrimitiveInstanceId GrowingInstanceId = GrowingComponent->AddInstance(FTransform::Identity, 0);

		constexpr int32 NumInstancesAddedOnModify = 64;
		bool bAddInstancesOnModify = false;
		const FDelegateHandle GrowHandle = FCoreUObjectDelegates::OnObjectModified.AddLambda([GrowingComponent, &bAddInstancesOnModify](UObject* Object)
		{
			if (Object != GrowingComponent || !bAddInstancesOnModify)
			{
				return;
			}

			bAddInstancesOnModify = false;
			for (int32 AddIndex = 0; AddIndex < NumInstancesAddedOnModify; ++AddIndex)
			{
				GrowingComponent->AddInstance(FTransform::Identity, 0);
			}
		});

		const float GrownValues[] = { 4.0f, 5.0f };
		FCoreUObjectDelegates::ObjectsModifiedThisFrame.Remove(GrowingComponent);
		bAddInstancesOnModify = true;
		GrowingComponent->SetCustomData(GrowingInstanceId, MakeArrayView(GrownValues));

		FCoreUObjectDelegates::ObjectsModifiedThisFrame.Remove(GrowingComponent);
		bAddInstancesOnModify = true;
		GrowingComponent->SetCustomDataValue(GrowingInstanceId, 1, 6.0f);

		FCoreUObjectDelegates::OnObjectModified.Remove(GrowHandle);

		TestEqual(TEXT("Both setters grew the component"), GrowingComponent->GetInstanceCount(), 1 + 2 * NumInstancesAddedOnModify);
		float GrownStoredValues[2] = {};
		GrowingComponent->GetCustomData(GrowingInstanceId, MakeArrayView(GrownStoredValues));
		TestEqual(TEXT("Custom data lands in the reallocated storage"), GrownStoredValues[0], 4.0f);
		TestEqual(TEXT("Custom data value lands in the reallocated storage"), GrownStoredValues[1], 6.0f);
	}

	return true;
}

#endif
