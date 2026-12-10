// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "SkeletalMeshEditorSubsystem.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkeletalMeshEditorSubsystemSlotOverlayMaterialTest, "Editor.SkeletalMeshEditor.Subsystem.SetMaterialSlotOverlayMaterial", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkeletalMeshEditorSubsystemSlotOverlayMaterialTest::RunTest(const FString& Parameters)
{
	USkeletalMeshEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<USkeletalMeshEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	UMaterialInterface* Material = UMaterial::GetDefaultMaterial(MD_Surface);
	UMaterialInterface* Overlay = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
	const FName SlotName(TEXT("Body"));
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	Mesh->GetMaterials().Add(FSkeletalMaterial(Material, SlotName, SlotName));

	TestTrue(TEXT("SetMaterialSlotOverlayMaterial succeeds"), Subsystem->SetMaterialSlotOverlayMaterial(Mesh, 0, Overlay));
	const FSkeletalMaterial& Slot = Mesh->GetMaterials()[0];
	TestEqual(TEXT("The slot has the overlay material"), Slot.OverlayMaterialInterface.Get(), Overlay);
	TestEqual(TEXT("The slot keeps its material"), Slot.MaterialInterface.Get(), Material);
	TestEqual(TEXT("The slot keeps its name"), Slot.MaterialSlotName, SlotName);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
