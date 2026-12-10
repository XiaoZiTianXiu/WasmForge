// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "Components/ActorTestSpawner.h"
#include "Components/CompositeMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CompositeActor.h"
#include "CompositeAssetUserData.h"
#include "CompositeMeshActor.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Layers/CompositeLayerMainRender.h"
#include "Layers/CompositeLayerPlate.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/UnrealType.h"

TEST_CLASS_WITH_FLAGS(FCompositePlatePropertyTests, "Composite.UnitTests.PlateProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
{
	TUniquePtr<FActorTestSpawner> Spawner;
	ACompositeActor* Actor = nullptr;
	UCompositeLayerPlate* Plate = nullptr;
	AStaticMeshActor* FirstMesh = nullptr;
	AStaticMeshActor* SecondMesh = nullptr;

	BEFORE_EACH()
	{
		Spawner = MakeUnique<FActorTestSpawner>();
		Actor = &Spawner->SpawnActor<ACompositeActor>();
		FirstMesh = &Spawner->SpawnActor<AStaticMeshActor>();
		SecondMesh = &Spawner->SpawnActor<AStaticMeshActor>();
		Plate = NewObject<UCompositeLayerPlate>(Actor);
		Actor->SetCompositeLayers({ Plate });
	}

	AFTER_EACH()
	{
		Actor->SetCompositeLayers({});
		Spawner.Reset();
	}

	void EditMeshList(UCompositeLayerPlate* InPlate, TArray<TSoftObjectPtr<AActor>> Meshes, bool bEditorEdit)
	{
		if (bEditorEdit)
		{
			FArrayProperty* Property = FindFProperty<FArrayProperty>(InPlate->GetClass(), TEXT("CompositeMeshes"));
			ASSERT_THAT(IsNotNull(Property));
			InPlate->PreEditChange(Property);
			*Property->ContainerPtrToValuePtr<TArray<TSoftObjectPtr<AActor>>>(InPlate) = MoveTemp(Meshes);
			FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
			InPlate->PostEditChangeProperty(Event);
		}
		else
		{
			InPlate->SetCompositeMeshes(MoveTemp(Meshes));
		}
	}

	TEST_METHOD(BlueprintAndEditorReplacementReleaseOldMeshesImmediately)
	{
		for (bool bEditorEdit : { false, true })
		{
			Plate->SetCompositeMeshes({ FirstMesh });
			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->bHoldout));

			if (bEditorEdit)
			{
				FArrayProperty* Property = FindFProperty<FArrayProperty>(Plate->GetClass(), TEXT("CompositeMeshes"));
				ASSERT_THAT(IsNotNull(Property));
				Plate->PreEditChange(Property);
				*Property->ContainerPtrToValuePtr<TArray<TSoftObjectPtr<AActor>>>(Plate) = { SecondMesh };
				FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
				Plate->PostEditChangeProperty(Event);
			}
			else
			{
				Plate->SetCompositeMeshes({ SecondMesh });
			}

			ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->bHoldout));
			ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->HasAssetUserDataOfClass(UCompositeAssetUserData::StaticClass())));
			ASSERT_THAT(IsTrue(SecondMesh->GetStaticMeshComponent()->bHoldout));
		}
	}

	TEST_METHOD(SetterPreservesComponentSelectionAndRejectsMeshesUsedByAnotherPlate)
	{
		Plate->SetCompositeMeshes({ FirstMesh });
		Plate->SetPrimitiveIncluded(FirstMesh->GetStaticMeshComponent(), true);
		Plate->SetCompositeMeshes({ FirstMesh, SecondMesh });
		ASSERT_THAT(AreEqual(1, Plate->GetIncludedPrimitivesForActor(FirstMesh).Num()));

		UCompositeLayerPlate* OtherPlate = NewObject<UCompositeLayerPlate>(Actor);
		Actor->SetCompositeLayers({ Plate, OtherPlate });
		OtherPlate->SetCompositeMeshes({ FirstMesh });
		ASSERT_THAT(IsTrue(OtherPlate->GetCompositeMeshes()[0].IsNull()));
		ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->bHoldout));
	}

	TEST_METHOD(RenderingPlateShowsMeshesPreviouslyHiddenByInactivePlate)
	{
		ACompositeActor& InactiveActor = Spawner->SpawnActor<ACompositeActor>();
		InactiveActor.SetIsActive(false);
		Actor->SetIsActive(true);
		UCompositeLayerPlate* InactivePlate = NewObject<UCompositeLayerPlate>(&InactiveActor);
		InactiveActor.SetCompositeLayers({ InactivePlate });
		ASSERT_THAT(IsTrue(Actor->IsRendering()));
		ASSERT_THAT(IsFalse(InactiveActor.IsRendering()));

		for (bool bEditorEdit : { false, true })
		{
			Plate->SetCompositeMeshes({});
			InactivePlate->SetCompositeMeshes({ FirstMesh });
			ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));

			EditMeshList(Plate, { FirstMesh }, bEditorEdit);

			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));
			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->bHoldout));
			// Reapplying or removing the inactive plate's list must preserve the active mesh's state.
			EditMeshList(InactivePlate, { FirstMesh }, bEditorEdit);
			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));
			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->bHoldout));
			EditMeshList(InactivePlate, {}, bEditorEdit);
			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));
			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->bHoldout));
			const UCompositeAssetUserData* AssetUserData = FirstMesh->GetStaticMeshComponent()->GetAssetUserData<UCompositeAssetUserData>();
			ASSERT_THAT(IsNotNull(AssetUserData));
			ASSERT_THAT(IsTrue(AssetUserData->OnPostEditChangeOwner.IsBoundToObject(Plate)));
		}
		InactiveActor.SetCompositeLayers({});
	}

	TEST_METHOD(RenderingPlateRemovalClearsItsHoldoutWhenAnotherActorReferencesTheMesh)
	{
		ACompositeActor& OtherActor = Spawner->SpawnActor<ACompositeActor>();
		// Simulate deserialization bypassing the activation setter's exclusivity guarantee.
		FBoolProperty* ActiveProperty = FindFProperty<FBoolProperty>(ACompositeActor::StaticClass(), TEXT("bIsActive"));
		ASSERT_THAT(IsNotNull(ActiveProperty));
		ActiveProperty->SetPropertyValue_InContainer(&OtherActor, true);
		UCompositeLayerPlate* OtherPlate = NewObject<UCompositeLayerPlate>(&OtherActor);
		OtherActor.SetCompositeLayers({ OtherPlate });
		OtherPlate->SetPlateMode(ECompositePlateMode::Texture);
		OtherPlate->SetIsHoldoutEnabled(false);
		OtherPlate->SetCompositeMeshes({ FirstMesh });
		ASSERT_THAT(IsTrue(Actor->IsRendering()));
		ASSERT_THAT(IsTrue(OtherActor.IsRendering()));

		for (bool bEditorEdit : { false, true })
		{
			Plate->SetCompositeMeshes({ FirstMesh });
			ASSERT_THAT(IsTrue(FirstMesh->GetStaticMeshComponent()->bHoldout));
			EditMeshList(Plate, {}, bEditorEdit);
			ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->bHoldout));
		}
		// A removed plate's callback can survive release while another actor still uses the mesh.
		// Removing the final mesh reference must discard that stale callback too.
		Plate->SetCompositeMeshes({ FirstMesh });
		OtherPlate->SetCompositeMeshes({ FirstMesh });
		OtherActor.SetCompositeLayers({});
		Plate->SetCompositeMeshes({});
		ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->HasAssetUserDataOfClass(UCompositeAssetUserData::StaticClass())));
	}

	TEST_METHOD(MeshListEditsPreserveRetainedMeshVisibility)
	{
		Actor->SetIsActive(true);
		for (bool bEditorEdit : { false, true })
		{
			Plate->SetCompositeMeshes({ FirstMesh });
			FirstMesh->GetStaticMeshComponent()->SetVisibility(false);
			SecondMesh->GetStaticMeshComponent()->SetVisibility(false);

			EditMeshList(Plate, { FirstMesh, SecondMesh }, bEditorEdit);
			ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));
			ASSERT_THAT(IsTrue(SecondMesh->GetStaticMeshComponent()->GetVisibleFlag()));

			EditMeshList(Plate, { FirstMesh, SecondMesh }, bEditorEdit);
			ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));

			EditMeshList(Plate, { FirstMesh }, bEditorEdit);
			ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));
		}
	}

	TEST_METHOD(RenderingPlateRespectsDisabledVisibilityControlWhenAddingHiddenMesh)
	{
		Actor->SetIsActive(true);
		Plate->SetControlMeshVisibility(false);
		FirstMesh->GetStaticMeshComponent()->SetVisibility(false);
		Plate->SetCompositeMeshes({ FirstMesh });
		ASSERT_THAT(IsFalse(FirstMesh->GetStaticMeshComponent()->GetVisibleFlag()));
	}

	TEST_METHOD(LayerStackSetterUpdatesPlateMode)
	{
		UCompositeLayerMainRender* MainRender = NewObject<UCompositeLayerMainRender>(Actor);
		Actor->SetCompositeLayers({ MainRender, Plate });
		ASSERT_THAT(AreEqual(ECompositePlateMode::CompositeMesh, Plate->GetPlateMode()));
		Actor->SetCompositeLayers({ Plate, MainRender });
		ASSERT_THAT(AreEqual(ECompositePlateMode::Texture, Plate->GetPlateMode()));
	}

	TEST_METHOD(TextureAndModeSettersUpdateProjectedMaterialsImmediately)
	{
		ACompositeMeshActor& MeshActor = Spawner->SpawnActor<ACompositeMeshActor>();
		UCompositeMeshComponent* Mesh = MeshActor.FindComponentByClass<UCompositeMeshComponent>();
		ASSERT_THAT(IsNotNull(Mesh));
		Mesh->SetMaterialType(ECompositeMeshMaterialType::DefaultLitMasked);
		Plate->SetCompositeMeshes({ &MeshActor });
		UTexture* Texture = NewObject<UTexture2D>();
		Plate->SetTexture(Texture);
		Plate->SetPlateMode(ECompositePlateMode::Texture);

		UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0));
		ASSERT_THAT(IsNotNull(Material));
		UTexture* BoundTexture = nullptr;
		ASSERT_THAT(IsTrue(Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("CompositeTexture")), BoundTexture)));
		ASSERT_THAT(AreEqual(Texture, BoundTexture));
		float Projection = -1.0f;
		ASSERT_THAT(IsTrue(Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("UseCompositeProjection")), Projection)));
		ASSERT_THAT(IsNear(0.0f, Projection, UE_SMALL_NUMBER));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
