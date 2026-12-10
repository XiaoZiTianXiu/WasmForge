// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeSkySphereActor.h"

#include "CompositeMediaProfileSource.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

#if WITH_EDITOR
#include "Misc/TransactionObjectEvent.h"
#endif

ACompositeSkySphereActor::ACompositeSkySphereActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	struct FConstructorStatics
	{
		ConstructorHelpers::FObjectFinder<UStaticMesh> SkySphere;
		ConstructorHelpers::FObjectFinder<UMaterialInterface> SkySphere_Material;
		ConstructorHelpers::FObjectFinder<UTexture2D> DefaultTexture;
		FConstructorStatics()
			: SkySphere(TEXT("/Composite/Meshes/SM_CompositeSkySphere.SM_CompositeSkySphere"))
			, SkySphere_Material(TEXT("/Composite/Materials/M_CompositeSkySphere.M_CompositeSkySphere"))
			, DefaultTexture(TEXT("/Composite/Textures/T_Composite_SMPTE_Color_Bars_16x9.T_Composite_SMPTE_Color_Bars_16x9"))
		{
		}
	};
	static FConstructorStatics ConstructorStatics;

	SkySphereComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SkySphereComponent"));
	SetRootComponent(SkySphereComponent);
	SkySphereComponent->SetCastShadow(false);
	SkySphereComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkySphereComponent->SetEnableGravity(false);
	// SM_CompositeSkySphere has a 100 UU diameter (50 UU radius).
	// Scale 1000 gives a 50,000 UU radius — comfortably beyond the default 15,000 UU sky distance threshold.
	SkySphereComponent->SetRelativeScale3D(FVector(1000.0f));

	if (ensure(ConstructorStatics.SkySphere.Object != nullptr))
	{
		SkySphereComponent->SetStaticMesh(ConstructorStatics.SkySphere.Object);
	}

	if (ConstructorStatics.SkySphere_Material.Object != nullptr)
	{
		SkySphereComponent->SetMaterial(0, ConstructorStatics.SkySphere_Material.Object);
	}

	Texture = Cast<UTexture>(ConstructorStatics.DefaultTexture.Object);

	SkyLightComponent = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLightComponent"));
	SkyLightComponent->SetupAttachment(SkySphereComponent);
	SkyLightComponent->bRealTimeCapture = true;
	SkyLightComponent->bLowerHemisphereIsBlack = false;
}

ACompositeSkySphereActor::~ACompositeSkySphereActor() = default;

void ACompositeSkySphereActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	
	UpdateMaterial();
}

void ACompositeSkySphereActor::PostLoad()
{
	Super::PostLoad();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		UpdateMaterial();
		TryOpenMediaProfileSource();
	}
}

void ACompositeSkySphereActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	TryCloseMediaProfileSource();
	Super::EndPlay(EndPlayReason);
}

void ACompositeSkySphereActor::UpdateMaterial()
{
	UMaterialInterface* CurrentMaterial = SkySphereComponent->GetMaterial(0);
	if (CurrentMaterial == nullptr)
	{
		return;
	}

	UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(CurrentMaterial);
	if (!MID)
	{
		if (Texture == nullptr)
		{
			return; // No texture and no existing MID — nothing to do.
		}
		MID = SkySphereComponent->CreateAndSetMaterialInstanceDynamic(0);
	}

	if (ensure(MID != nullptr))
	{
		MID->SetTextureParameterValue(TextureParameterName, Texture);
	}
}

void ACompositeSkySphereActor::SetTextureParameterName(FName InValue)
{
	TextureParameterName = InValue;
	UpdateMaterial();
}

void ACompositeSkySphereActor::SetTexture(UTexture* InTexture)
{
	TryCloseMediaProfileSource();
	Texture = InTexture;
	UpdateMaterial();
	TryOpenMediaProfileSource();
}

void ACompositeSkySphereActor::GetActiveMediaProfileTextures(TArray<UTexture*>& OutTextures) const
{
	if (Texture != nullptr)
	{
		OutTextures.Add(Texture);
	}
}

void ACompositeSkySphereActor::TryOpenMediaProfileSource()
{
	UE::Composite::MediaProfileSource::RefreshOpenSources(this);
}

void ACompositeSkySphereActor::TryCloseMediaProfileSource()
{
	UE::Composite::MediaProfileSource::TryClose(this);
}

#if WITH_EDITOR
void ACompositeSkySphereActor::PreEditChange(FProperty* PropertyThatWillChange)
{
	Super::PreEditChange(PropertyThatWillChange);

	if (PropertyThatWillChange &&
		PropertyThatWillChange->GetFName() == GET_MEMBER_NAME_CHECKED(ACompositeSkySphereActor, Texture))
	{
		TryCloseMediaProfileSource();
	}
}

void ACompositeSkySphereActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetMemberPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(ACompositeSkySphereActor, Texture) ||
		PropertyName == GET_MEMBER_NAME_CHECKED(ACompositeSkySphereActor, TextureParameterName))
	{
		UpdateMaterial();
	}

	if (PropertyName == GET_MEMBER_NAME_CHECKED(ACompositeSkySphereActor, Texture))
	{
		TryOpenMediaProfileSource();
	}
}

void ACompositeSkySphereActor::PostTransacted(const FTransactionObjectEvent& TransactionEvent)
{
	Super::PostTransacted(TransactionEvent);

	if (TransactionEvent.GetEventType() == ETransactionObjectEventType::UndoRedo
		&& TransactionEvent.GetChangedProperties().Contains(GET_MEMBER_NAME_CHECKED(ACompositeSkySphereActor, Texture)))
	{
		UE::Composite::MediaProfileSource::RefreshOpenSources(this);
	}
}
#endif
