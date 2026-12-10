// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/AmbientLightingVolumeComponent.h"
#include "Engine/AmbientLightingVolume.h"
#include "AmbientLightingVolumeSceneProxy.h"
#include "Components/ArrowComponent.h"
#include "Components/BillboardComponent.h"
#include "MeshElementCollector.h"
#include "SceneInterface.h"
#include "PrimitiveDrawingUtils.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/Texture2D.h"
#include "RenderingThread.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AmbientLightingVolumeComponent)

UAmbientLightingVolumeComponent::UAmbientLightingVolumeComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, AmbientLightingVolumeSceneProxy(nullptr)
{
	Mobility = EComponentMobility::Movable;

	SetRelativeScale3D(FVector(500.0f, 500.0f, 500.0f));
}

UAmbientLightingVolumeComponent::~UAmbientLightingVolumeComponent()
{
}

void UAmbientLightingVolumeComponent::SendRenderTransformCommand()
{
	if (AmbientLightingVolumeSceneProxy)
	{
		FTransform ComponentTransform = GetComponentTransform();
		FAmbientLightingVolumeSceneProxy* SceneProxy = AmbientLightingVolumeSceneProxy;
		ENQUEUE_RENDER_COMMAND(FUpdateAmbientLightingVolumeSceneProxyTransformCommand)(
			[SceneProxy, ComponentTransform](FRHICommandList& RHICmdList)
			{
				SceneProxy->UpdateComponentTransform(ComponentTransform);
			});
	}
}

void UAmbientLightingVolumeComponent::CreateRenderState_Concurrent(FRegisterComponentContext* Context)
{
	Super::CreateRenderState_Concurrent(Context);

	bool bHidden = false;
#if WITH_EDITORONLY_DATA
	bHidden = GetOwner() ? GetOwner()->bHiddenEdLevel : false;
#endif // WITH_EDITORONLY_DATA
	if (!ShouldComponentAddToScene())
	{
		bHidden = true;
	}

	if (GetVisibleFlag() && !bHidden && ShouldComponentAddToScene() && ShouldRender() && IsRegistered() && (GetOuter() == NULL || !GetOuter()->HasAnyFlags(RF_ClassDefaultObject)))
	{
		AmbientLightingVolumeSceneProxy = CreateSceneProxy();
		GetWorld()->Scene->AddAmbientLightingVolume(AmbientLightingVolumeSceneProxy);
	}
}

void UAmbientLightingVolumeComponent::SendRenderTransform_Concurrent()
{
	Super::SendRenderTransform_Concurrent();
	SendRenderTransformCommand();
}

void UAmbientLightingVolumeComponent::DestroyRenderState_Concurrent()
{
	Super::DestroyRenderState_Concurrent();

	if (AmbientLightingVolumeSceneProxy)
	{
		GetWorld()->Scene->RemoveAmbientLightingVolume(AmbientLightingVolumeSceneProxy);

		FAmbientLightingVolumeSceneProxy* SceneProxy = AmbientLightingVolumeSceneProxy;
		ENQUEUE_RENDER_COMMAND(FDestroyAmbientLightingVolumeSceneProxyCommand)(
			[SceneProxy](FRHICommandList& RHICmdList)
			{
				delete SceneProxy;
			});

		AmbientLightingVolumeSceneProxy = nullptr;
	}
}

#define ALV_BLUEPRINT_SETFUNCTION_LINEARCOLOR01(MemberName) void UAmbientLightingVolumeComponent::Set##MemberName(FLinearColor NewValue)\
{\
	if (AreDynamicDataChangesAllowed() && MemberName != NewValue)\
	{\
		MemberName = NewValue.GetClamped(0.0f, 1.0f); \
		MarkRenderStateDirty();\
	}\
}\

ALV_BLUEPRINT_SETFUNCTION_LINEARCOLOR01(Tint);


#if WITH_EDITOR

void UAmbientLightingVolumeComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	FProperty* Property = PropertyChangedEvent.Property;
	const FName PropertyName = Property ? Property->GetFName() : NAME_None;

	if (PropertyName == TEXT("RelativeLocation") ||
		PropertyName == TEXT("RelativeRotation") ||
		PropertyName == TEXT("RelativeScale3D"))
	{
		SendRenderTransformCommand();
	}
	else
	{
		MarkRenderStateDirty();
	}
}

#endif // WITH_EDITOR

FAmbientLightingVolumeSceneProxy* UAmbientLightingVolumeComponent::CreateSceneProxy()
{
	return new FAmbientLightingVolumeSceneProxy(this);
}

#if WITH_EDITOR
#include "ObjectEditorUtils.h"
#endif

AAmbientLightingVolume::AAmbientLightingVolume(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UAmbientLightingVolumeComponent>(TEXT("NewAmbientLightingVolumeComponent")))
{
	AmbientLightingVolume = CreateDefaultSubobject<UAmbientLightingVolumeComponent>(TEXT("AmbientLightingVolumeComponent"));
	RootComponent = AmbientLightingVolume;

#if WITH_EDITORONLY_DATA

	if (!IsRunningCommandlet())
	{
		// Structure to hold one-time initialization
		struct FConstructorStatics
		{
			ConstructorHelpers::FObjectFinderOptional<UTexture2D> AmbientLightingVolumeTextureObject;
			FName ID_AmbientLightingVolume;
			FText NAME_AmbientLightingVolume;
			FConstructorStatics()
				: AmbientLightingVolumeTextureObject(TEXT("/Engine/EditorResources/S_SkyAtmosphere"))
				, ID_AmbientLightingVolume(TEXT("Lighting"))
				, NAME_AmbientLightingVolume(NSLOCTEXT("SpriteCategory", "Lighting", "Lighting"))
			{
			}
		};
		static FConstructorStatics ConstructorStatics;

		if (GetSpriteComponent())
		{
			GetSpriteComponent()->Sprite = ConstructorStatics.AmbientLightingVolumeTextureObject.Get();
			GetSpriteComponent()->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
			GetSpriteComponent()->SpriteInfo.Category = ConstructorStatics.ID_AmbientLightingVolume;
			GetSpriteComponent()->SpriteInfo.DisplayName = ConstructorStatics.NAME_AmbientLightingVolume;
			GetSpriteComponent()->SetupAttachment(AmbientLightingVolume);
		}
	}
#endif // WITH_EDITORONLY_DATA

	PrimaryActorTick.bCanEverTick = false;

	SetHidden(false);
}
