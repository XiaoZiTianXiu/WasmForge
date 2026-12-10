// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "Components/ActorTestSpawner.h"
#include "Components/CompositeMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "CompositeActor.h"
#include "CompositeMaterialOverrideAssetUserData.h"
#include "CompositeMeshActor.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Layers/CompositeLayerPlate.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ScopedTransaction.h"

TEST_CLASS_WITH_FLAGS(FCompositeMaterialRestorationTests, "Composite.UnitTests.MaterialRestoration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
{
	TUniquePtr<FActorTestSpawner> Spawner;
	ACompositeActor* Composite = nullptr;
	UCompositeLayerPlate* Plate = nullptr;
	AStaticMeshActor* MeshActor = nullptr;
	UStaticMeshComponent* Mesh = nullptr;
	UMaterial* Original = nullptr;
	UMaterial* Projection = nullptr;
	UMaterial* UserMaterial = nullptr;

	BEFORE_EACH()
	{
		Spawner = MakeUnique<FActorTestSpawner>();
		Composite = &Spawner->SpawnActor<ACompositeActor>();
		MeshActor = &Spawner->SpawnActor<AStaticMeshActor>();
		Mesh = MeshActor->GetStaticMeshComponent();
		Original = NewObject<UMaterial>();
		Projection = NewObject<UMaterial>();
		UserMaterial = NewObject<UMaterial>();
		UStaticMesh* Asset = NewObject<UStaticMesh>();
		Asset->GetStaticMaterials().Add(FStaticMaterial(Original, TEXT("First")));
		Asset->GetStaticMaterials().Add(FStaticMaterial(Original, TEXT("Second")));
		Mesh->SetStaticMesh(Asset);
		Plate = NewObject<UCompositeLayerPlate>(Composite);
		Composite->SetCompositeLayers({ Plate });
		Plate->SetCompositeMeshes({ MeshActor });
	}

	AFTER_EACH()
	{
		Spawner.Reset();
	}

	TEST_METHOD(CompositeReadyMaterialsAreCapturedBeforePlateBinding)
	{
		Plate->SetCompositeMeshes({});
		UMaterialInterface* ReadyMaterial = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Composite/Materials/M_CompositeMesh_Lit_Masked.M_CompositeMesh_Lit_Masked"));
		ASSERT_THAT(IsNotNull(ReadyMaterial));
		Mesh->GetStaticMesh()->GetStaticMaterials()[0].MaterialInterface = ReadyMaterial;
		UMaterialInstanceDynamic* OriginalMID = UMaterialInstanceDynamic::Create(ReadyMaterial, Mesh);
		UTexture2D* OriginalTexture = NewObject<UTexture2D>();
		OriginalMID->SetTextureParameterValue(TEXT("CompositeTexture"), OriginalTexture);
		OriginalMID->SetScalarParameterValue(TEXT("UseCompositeProjection"), 0.0f);
		Mesh->SetMaterial(1, OriginalMID);
		UTexture2D* PlateTexture = NewObject<UTexture2D>();
		Plate->SetTexture(PlateTexture);

		// Adding a composite-ready mesh binds the plate before any explicit material application.
		Plate->SetCompositeMeshes({ MeshActor });
		UMaterialInstanceDynamic* PlateMID = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(1));
		ASSERT_THAT(IsNotNull(PlateMID));
		ASSERT_THAT(IsTrue(PlateMID != OriginalMID));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(PlateTexture), PlateMID->K2_GetTextureParameterValue(TEXT("CompositeTexture"))));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(OriginalTexture), OriginalMID->K2_GetTextureParameterValue(TEXT("CompositeTexture"))));
		ASSERT_THAT(IsTrue(FMath::IsNearlyZero(OriginalMID->K2_GetScalarParameterValue(TEXT("UseCompositeProjection")))));
		Plate->SetTexture(PlateTexture);
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(PlateMID), Mesh->GetMaterial(1)));

		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Mesh, Projection);
		Composite->SetCompositeLayers({});
		ASSERT_THAT(AreEqual(ReadyMaterial, Mesh->GetMaterial(0)));
		ASSERT_THAT(IsNull(Mesh->OverrideMaterials[0].Get()));
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(OriginalMID), Mesh->GetMaterial(1)));
		ASSERT_THAT(AreEqual(static_cast<UTexture*>(OriginalTexture), OriginalMID->K2_GetTextureParameterValue(TEXT("CompositeTexture"))));
	}

	TEST_METHOD(CompositeMeshMaterialTypeUpdatesBeforeRenderStateRefresh)
	{
		ACompositeMeshActor& Card = Spawner->SpawnActor<ACompositeMeshActor>();
		UCompositeMeshComponent* CardMesh = Card.FindComponentByClass<UCompositeMeshComponent>();
		ASSERT_THAT(IsNotNull(CardMesh));
		CardMesh->SetMaterialType(ECompositeMeshMaterialType::DefaultLitMasked);
		Plate->SetCompositeMeshes({ &Card });
		UMaterialInterface* UnlitMaterial = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Composite/Materials/M_CompositeMesh_Unlit_AlphaComposite.M_CompositeMesh_Unlit_AlphaComposite"));
		ASSERT_THAT(IsNotNull(UnlitMaterial));

		// These reads must be correct before the deferred render-state task can run.
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*CardMesh, UnlitMaterial);
		ASSERT_THAT(AreEqual(ECompositeMeshMaterialType::DefaultUnlitAlphaComposite, CardMesh->GetMaterialType()));
		UMaterialInstanceDynamic* MID = UCompositeMaterialOverrideAssetUserData::GetOrCreateMaterialInstance(*CardMesh, 0);
		ASSERT_THAT(IsNotNull(MID));
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(MID), CardMesh->GetMaterial(0)));
		ASSERT_THAT(AreEqual(ECompositeMeshMaterialType::DefaultUnlitAlphaComposite, CardMesh->GetMaterialType()));

		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*CardMesh, UserMaterial);
		ASSERT_THAT(AreEqual(ECompositeMeshMaterialType::Custom, CardMesh->GetMaterialType()));
		Plate->SetCompositeMeshes({});
		ASSERT_THAT(AreEqual(ECompositeMeshMaterialType::DefaultLitMasked, CardMesh->GetMaterialType()));
	}

	TEST_METHOD(NonMeshPrimitiveRestoresOriginalAssignment)
	{
		UTextRenderComponent* Text = NewObject<UTextRenderComponent>(MeshActor);
		MeshActor->AddInstanceComponent(Text);
		Text->SetMaterial(0, Original);
		Text->RegisterComponent();
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Text, Projection);
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Projection), Text->GetMaterial(0)));
		Plate->SetCompositeMeshes({});
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Original), Text->GetMaterial(0)));
		ASSERT_THAT(IsFalse(Text->HasAssetUserDataOfClass(UCompositeMaterialOverrideAssetUserData::StaticClass())));
	}

	TEST_METHOD(RemovalRestoresInheritedAndExplicitOverrides)
	{
		Mesh->SetMaterial(1, UserMaterial);
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Mesh, Projection);
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Projection), Mesh->GetMaterial(0)));
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Projection), Mesh->GetMaterial(1)));
		// Reapplying must retain the assignments from before the first application.
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Mesh, UserMaterial);
		Plate->SetCompositeMeshes({});
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Original), Mesh->GetMaterial(0)));
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(UserMaterial), Mesh->GetMaterial(1)));
		ASSERT_THAT(IsNull(Mesh->OverrideMaterials[0].Get()));
		ASSERT_THAT(IsFalse(Mesh->HasAssetUserDataOfClass(UCompositeMaterialOverrideAssetUserData::StaticClass())));
	}

	TEST_METHOD(DisableRetainsAssignmentsAndLayerDeletionRestores)
	{
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Mesh, Projection);
		Composite->SetIsActive(false);
		Plate->SetIsEnabled(false);
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Projection), Mesh->GetMaterial(0)));
		Composite->SetCompositeLayers({});
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Original), Mesh->GetMaterial(0)));
	}

	TEST_METHOD(InactiveOtherCompositeRetainsOwnershipUntilLastRemoval)
	{
		ACompositeActor& Other = Spawner->SpawnActor<ACompositeActor>();
		UCompositeLayerPlate* OtherPlate = NewObject<UCompositeLayerPlate>(&Other);
		Other.SetCompositeLayers({ OtherPlate });
		OtherPlate->SetCompositeMeshes({ MeshActor });
		Other.SetIsActive(false);
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Mesh, Projection);
		Plate->SetCompositeMeshes({});
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Projection), Mesh->GetMaterial(0)));
		OtherPlate->SetCompositeMeshes({});
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Original), Mesh->GetMaterial(0)));
	}

	TEST_METHOD(RemovalUndoRedoRestoresBothAssignmentsAndRecoveryData)
	{
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Mesh, Projection);
		{
			FScopedTransaction Transaction(NSLOCTEXT("CompositeTests", "RemoveMaterialMesh", "Remove material mesh"));
			Plate->SetFlags(RF_Transactional);
			Plate->Modify();
			Plate->SetCompositeMeshes({});
		}
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Original), Mesh->GetMaterial(0)));
		GEditor->UndoTransaction();
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Projection), Mesh->GetMaterial(0)));
		ASSERT_THAT(IsTrue(Mesh->HasAssetUserDataOfClass(UCompositeMaterialOverrideAssetUserData::StaticClass())));
		GEditor->RedoTransaction();
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Original), Mesh->GetMaterial(0)));
	}

	TEST_METHOD(ReplacingMeshAssetSkipsRestoration)
	{
		UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Mesh, Projection);
		UStaticMesh* Replacement = NewObject<UStaticMesh>();
		Replacement->GetStaticMaterials() = Mesh->GetStaticMesh()->GetStaticMaterials();
		Mesh->SetStaticMesh(Replacement);
		Plate->SetCompositeMeshes({});
		ASSERT_THAT(AreEqual(static_cast<UMaterialInterface*>(Projection), Mesh->GetMaterial(0)));
	}
};

#endif
