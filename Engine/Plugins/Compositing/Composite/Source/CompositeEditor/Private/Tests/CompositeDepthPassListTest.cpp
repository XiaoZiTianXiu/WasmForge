// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CompositeDepthMeshComponent.h"
#include "Layers/CompositeLayerPlate.h"
#include "Misc/AutomationTest.h"
#include "Passes/CompositePassColorGrading.h"
#include "Passes/CompositePassDistortion.h"
#include "Passes/CompositePassMasking.h"
#include "Passes/CompositePassMaterial.h"
#include "UI/CompositeDepthPassListOwner.h"
#include "UI/CompositePlatePassListOwner.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeDepthPassListTest, "Composite.UnitTests.DepthPassListFiltering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeDepthPassListTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UCompositeDepthMeshComponent> Component(NewObject<UCompositeDepthMeshComponent>());
	FCompositeDepthPassListOwner Owner(Component.Get());
	TestTrue(TEXT("Offer distortion"), Owner.CanAddPass(UCompositePassDistortion::StaticClass(), INDEX_NONE, 0));
	TestTrue(TEXT("Offer post-process materials"), Owner.CanAddPass(UCompositePassMaterial::StaticClass(), INDEX_NONE, 0));
	TestFalse(TEXT("Exclude alpha masking"), Owner.CanAddPass(UCompositePassMasking::StaticClass(), INDEX_NONE, 0));
	TestEqual(TEXT("Add also rejects incompatible types"), Owner.AddPass(UCompositePassMasking::StaticClass(), INDEX_NONE, 0), INDEX_NONE);
	TestEqual(TEXT("Add valid type"), Owner.AddPass(UCompositePassMaterial::StaticClass(), INDEX_NONE, 0), 0);

	TStrongObjectPtr<UCompositePassMasking> Mask(NewObject<UCompositePassMasking>());
	TStrongObjectPtr<UCompositePassDistortion> Distortion(NewObject<UCompositePassDistortion>());
	const TArray<int32> Copies = Owner.CopyPasses({ Mask.Get(), Distortion.Get() }, INDEX_NONE, 1);
	TestEqual(TEXT("Paste skips incompatible types"), Copies.Num(), 1);
	TestEqual(TEXT("Only valid passes are stored"), Component->DepthPasses.Num(), 2);
	if (Component->DepthPasses.Num() == 2)
	{
		TestTrue(TEXT("Copied pass is component-owned"), Component->DepthPasses[1]->GetOuter() == Component.Get());
		TestTrue(TEXT("Copied pass is the compatible type"), Component->DepthPasses[1]->IsA<UCompositePassDistortion>());
		Owner.MovePass(INDEX_NONE, 1, INDEX_NONE, 0);
		TestTrue(TEXT("Reordering uses bottom-up stack positions"), Component->DepthPasses[0]->IsA<UCompositePassDistortion>());
		Owner.RemovePasses(INDEX_NONE, { 0, 1 });
		TestTrue(TEXT("Removal clears the stack"), Component->DepthPasses.IsEmpty());
	}

	// Exercise the picker callback itself: owner-level validation alone missed the
	// no-selection bypass and the shared tree's unconditional distortion exclusion.
	TSharedRef<FCompositeDepthPassListOwner> PickerOwner = MakeShared<FCompositeDepthPassListOwner>(Component.Get());
	TSharedRef<SCompositePassTree> Tree = SNew(SCompositePassTree, PickerOwner);
	auto TestDepthPicker = [this, &Tree]()
	{
		TestFalse(TEXT("Picker offers distortion/undistortion"), Tree->OnFilterNewPassType(UCompositePassDistortion::StaticClass()));
		TestFalse(TEXT("Picker offers post-process material"), Tree->OnFilterNewPassType(UCompositePassMaterial::StaticClass()));
		TestTrue(TEXT("Picker hides alpha masking"), Tree->OnFilterNewPassType(UCompositePassMasking::StaticClass()));
		TestTrue(TEXT("Picker hides color grading"), Tree->OnFilterNewPassType(UCompositePassColorGrading::StaticClass()));
	};
	TestDepthPicker(); // Empty stack, no selection.
	Tree->OnPassAdded(UCompositePassMaterial::StaticClass());
	TestEqual(TEXT("Picker adds material"), Component->DepthPasses.Num(), 1);
	TestEqual(TEXT("Added pass is selected"), Tree->GetSelectedPasses().Num(), 1);
	TestDepthPicker(); // Selected row.
	Tree->SelectPasses({});
	TestTrue(TEXT("Picker selection cleared"), Tree->GetSelectedPasses().IsEmpty());
	TestDepthPicker(); // Populated stack, no selection.
	Tree->OnPassAdded(UCompositePassDistortion::StaticClass());
	TestEqual(TEXT("Picker adds explicit depth distortion"), Component->DepthPasses.Num(), 2);

	TStrongObjectPtr<UCompositeLayerPlate> Plate(NewObject<UCompositeLayerPlate>());
	TSharedRef<FCompositePlatePassListOwner> PlateOwner = MakeShared<FCompositePlatePassListOwner>(Plate.Get());
	TSharedRef<SCompositePassTree> PlateTree = SNew(SCompositePassTree, PlateOwner);
	TestTrue(TEXT("Plate picker still hides implicit distortion"), PlateTree->OnFilterNewPassType(UCompositePassDistortion::StaticClass()));
	TestFalse(TEXT("Plate picker still offers material"), PlateTree->OnFilterNewPassType(UCompositePassMaterial::StaticClass()));

	TStrongObjectPtr<UCompositeDepthMeshComponent> ReplacedComponent(NewObject<UCompositeDepthMeshComponent>());
	TSharedRef<FCompositeDepthPassListOwner> ReplacedOwner = MakeShared<FCompositeDepthPassListOwner>(ReplacedComponent.Get());
	TSharedRef<SCompositePassTree> ReplacedTree = SNew(SCompositePassTree, ReplacedOwner);
	ReplacedTree->OnPassAdded(UCompositePassMaterial::StaticClass());
	ReplacedComponent->MarkAsGarbage();
	TestFalse(TEXT("Reconstruction invalidates the old owner"), ReplacedOwner->IsObjectValid());
	ReplacedTree->RefreshGroup(INDEX_NONE);
	TestTrue(TEXT("Refreshing an invalid owner clears its selected passes"), ReplacedTree->GetSelectedPasses().IsEmpty());
	return true;
}

#endif
