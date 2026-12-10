// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimNextTest.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::UAF::Tests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetCollectionTest, "Animation.UAF.AbstractSkeleton.SetCollection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FSetCollectionTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		UAbstractSkeletonSetCollection* Original = NewObject<UAbstractSkeletonSetCollection>();

		const FUAFSetGuid OriginalParentGuid = Original->AddSet(FName("ParentSet"));
		const FUAFSetGuid OriginalChildGuid = Original->AddSet(FName("ChildSet"), OriginalParentGuid);

		UE_RETURN_ON_ERROR(Original->GetSetHierarchy().Num() == 2, TEXT("Expected 2 sets after AddSet calls"));

		UAbstractSkeletonSetCollection* Duplicate = DuplicateObject<UAbstractSkeletonSetCollection>(Original, GetTransientPackage());
		UE_RETURN_ON_ERROR(Duplicate != nullptr, TEXT("DuplicateObject returned null"));

		UE_RETURN_ON_ERROR(Duplicate->GetSetHierarchy().Num() == 2, TEXT("Duplicate has a different number of sets than the original"));

		const FUAFSetGuid DuplicateParentGuid = Duplicate->FindSetGuid(FName("ParentSet"));
		const FUAFSetGuid DuplicateChildGuid = Duplicate->FindSetGuid(FName("ChildSet"));

		UE_RETURN_ON_ERROR(DuplicateParentGuid.IsValid(), TEXT("ParentSet not found in duplicate"));
		UE_RETURN_ON_ERROR(DuplicateChildGuid.IsValid(), TEXT("ChildSet not found in duplicate"));

		AddErrorIfFalse(DuplicateParentGuid != OriginalParentGuid, TEXT("Duplicate ParentSet GUID was not regenerated"));
		AddErrorIfFalse(DuplicateChildGuid != OriginalChildGuid, TEXT("Duplicate ChildSet GUID was not regenerated"));

		const FUAFSet* DuplicateChildSet = const_cast<const UAbstractSkeletonSetCollection*>(Duplicate)->FindSet(DuplicateChildGuid);
		UE_RETURN_ON_ERROR(DuplicateChildSet != nullptr, TEXT("ChildSet not found in duplicate"));

		AddErrorIfFalse(DuplicateChildSet->ParentGuid == DuplicateParentGuid, TEXT("Duplicate ChildSet ParentGuid does not point to the duplicate's ParentSet GUID"));
		AddErrorIfFalse(DuplicateChildSet->ParentGuid != OriginalParentGuid, TEXT("Duplicate ChildSet ParentGuid still points to the original ParentSet GUID"));

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
