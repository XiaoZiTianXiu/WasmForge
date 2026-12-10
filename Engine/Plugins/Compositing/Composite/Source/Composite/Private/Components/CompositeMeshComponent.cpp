// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/CompositeMeshComponent.h"

#include "Async/Async.h"
#include "CompositeAssetUserData.h"
#include "CompositeMaterialOverrideAssetUserData.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "Composite"

UCompositeMeshComponent::UCompositeMeshComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	struct FConstructorStatics
	{
		ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultMesh;
		ConstructorHelpers::FObjectFinder<UMaterialInterface> DefaultLitMaskedMaterial;
		ConstructorHelpers::FObjectFinder<UMaterialInterface> DefaultUnlitAlphaCompositeMaterial;
		FConstructorStatics()
			: DefaultMesh(TEXT("/Composite/Meshes/SM_DefaultCompositeMesh.SM_DefaultCompositeMesh"))
			, DefaultLitMaskedMaterial(TEXT("/Composite/Materials/M_CompositeMesh_Lit_Masked.M_CompositeMesh_Lit_Masked"))
			, DefaultUnlitAlphaCompositeMaterial(TEXT("/Composite/Materials/M_CompositeMesh_Unlit_AlphaComposite.M_CompositeMesh_Unlit_AlphaComposite"))
		{
		}
	};

	static FConstructorStatics ConstructorStatics;
	if (ensure(ConstructorStatics.DefaultMesh.Object != nullptr))
	{
		SetStaticMesh(ConstructorStatics.DefaultMesh.Object);
		SetCastShadow(false);
	}

	if (ensure(ConstructorStatics.DefaultLitMaskedMaterial.Object))
	{
		DefaultLitMaskedMaterial = ConstructorStatics.DefaultLitMaskedMaterial.Object;
	}

	if (ensure(ConstructorStatics.DefaultUnlitAlphaCompositeMaterial.Object))
	{
		DefaultUnlitAlphaCompositeMaterial = ConstructorStatics.DefaultUnlitAlphaCompositeMaterial.Object;
	}
}

void UCompositeMeshComponent::PostInitProperties()
{
	Super::PostInitProperties();
}

void UCompositeMeshComponent::OnRegister()
{
	Super::OnRegister();
}

void UCompositeMeshComponent::PostDuplicate(bool bDuplicateForPIE)
{
	Super::PostDuplicate(bDuplicateForPIE);
}

void UCompositeMeshComponent::PostEditImport()
{
	Super::PostEditImport();

#if WITH_EDITOR
	// Editor actor duplication imports a copy of the plate's component state, but does not register the copy with the plate.
	if (HasAssetUserDataOfClass(UCompositeAssetUserData::StaticClass()))
	{
		RemoveUserDataOfClass(UCompositeAssetUserData::StaticClass());
		SetHoldout(false);
		UCompositeMaterialOverrideAssetUserData::RestoreMaterials(*this, nullptr);
	}
#endif
}

void UCompositeMeshComponent::PostLoad()
{
	Super::PostLoad();
}

void UCompositeMeshComponent::OnUnregister()
{
	Super::OnUnregister();
}

void UCompositeMeshComponent::SetMaterialType(ECompositeMeshMaterialType InMaterialType)
{
	MaterialType = InMaterialType;

	switch (MaterialType)
	{
	case ECompositeMeshMaterialType::DefaultLitMasked:
		for (int32 ElementIndex = 0; ElementIndex < GetMaterials().Num(); ++ElementIndex)
		{
			SetMaterial(ElementIndex, DefaultLitMaskedMaterial);
		}
		break;
	case ECompositeMeshMaterialType::DefaultUnlitAlphaComposite:
		for (int32 ElementIndex = 0; ElementIndex < GetMaterials().Num(); ++ElementIndex)
		{
			SetMaterial(ElementIndex, DefaultUnlitAlphaCompositeMaterial);
		}
		break;
	case ECompositeMeshMaterialType::Custom:
	default:
		// no-op
		break;
	}
}

void UCompositeMeshComponent::SetMaterial(int32 ElementIndex, UMaterialInterface* Material)
{
	Super::SetMaterial(ElementIndex, Material);
	if (ElementIndex == 0)
	{
		UpdateMaterialType();
	}
}

void UCompositeMeshComponent::UpdateMaterialType()
{
	UMaterialInterface* CurrentMaterial = GetMaterial(0);
	if (IsValid(CurrentMaterial))
	{
		UMaterial* ParentMaterial = CurrentMaterial->GetBaseMaterial();
		if (ParentMaterial == DefaultLitMaskedMaterial)
		{
			MaterialType = ECompositeMeshMaterialType::DefaultLitMasked;
		}
		else if (ParentMaterial == DefaultUnlitAlphaCompositeMaterial)
		{
			MaterialType = ECompositeMeshMaterialType::DefaultUnlitAlphaComposite;
		}
		else
		{
			MaterialType = ECompositeMeshMaterialType::Custom;
		}
	}
}

void UCompositeMeshComponent::CreateRenderState_Concurrent(FRegisterComponentContext* Context)
{
	Super::CreateRenderState_Concurrent(Context);

	TWeakObjectPtr<UCompositeMeshComponent> WeakThis = this;

	// Catch any material change here, and keep our material type enum up-to-date.
	AsyncTask(ENamedThreads::GameThread, [WeakThis = MoveTemp(WeakThis)]()
		{
			TStrongObjectPtr<UCompositeMeshComponent> CompositeMesh = WeakThis.Pin();

			if (CompositeMesh.IsValid())
			{
				CompositeMesh->UpdateMaterialType();
			}
		});
}

#if WITH_EDITOR
void UCompositeMeshComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	const FName PropertyName = PropertyChangedEvent.GetMemberPropertyName();
	// Construction scripts rerun by Super can assign a material and change the inferred type.
	const ECompositeMeshMaterialType SelectedMaterialType = MaterialType;
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyName == GET_MEMBER_NAME_CHECKED(ThisClass, MaterialType))
	{
		SetMaterialType(SelectedMaterialType);
	}
}
#endif

#undef LOCTEXT_NAMESPACE
