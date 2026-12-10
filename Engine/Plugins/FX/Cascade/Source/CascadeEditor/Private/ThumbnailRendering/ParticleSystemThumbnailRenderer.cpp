// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ThumbnailRendering/ParticleSystemThumbnailRenderer.h"
#include "Misc/App.h"
#include "UObject/ConstructorHelpers.h"
#include "ShowFlags.h"
#include "SceneView.h"
#include "SceneInterface.h"
#include "Editor/UnrealEdEngine.h"
#include "Engine/Canvas.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "ThumbnailHelpers.h"
#include "FXSystem.h"
#include "UnrealEdGlobals.h"

// FPreviewScene derived helpers for rendering

#include "CanvasTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ParticleSystemThumbnailRenderer)

/**
 * Thumbnail-only scene used to render UParticleSystem previews. Previously declared in
 * UnrealEd/Public/ThumbnailHelpers.h — relocated alongside the renderer so UnrealEd has
 * no Cascade dependency.
 */
class FParticleSystemThumbnailScene : public FThumbnailPreviewScene
{
public:
	FParticleSystemThumbnailScene()
		: FThumbnailPreviewScene()
	{
		bForceAllUsedMipsResident = false;
		PartComponent = nullptr;

		ThumbnailFXSystem = FFXSystemInterface::Create(GetScene()->GetFeatureLevel(), GetScene());
		GetScene()->SetFXSystem(ThumbnailFXSystem.Get());
	}

	virtual ~FParticleSystemThumbnailScene()
	{
		FFXSystemInterface::MarkPendingKill(ThumbnailFXSystem.Get());
	}

	void SetParticleSystem(UParticleSystem* ParticleSystem)
	{
		// If no preview component currently existing - create it now and warm it up.
		if (ParticleSystem && !ParticleSystem->PreviewComponent)
		{
			ParticleSystem->PreviewComponent = NewObject<UParticleSystemComponent>();
			ParticleSystem->PreviewComponent->Template = ParticleSystem;
			ParticleSystem->PreviewComponent->SetComponentToWorld(FTransform::Identity);
		}

		if (ParticleSystem == nullptr || PartComponent != ParticleSystem->PreviewComponent)
		{
			if (PartComponent != nullptr)
			{
				PartComponent->ResetParticles(/*bEmptyInstances=*/ true);
				FPreviewScene::RemoveComponent(PartComponent);
			}

			if (ParticleSystem != nullptr)
			{
				PartComponent = ParticleSystem->PreviewComponent;
				check(PartComponent);

				FPreviewScene::AddComponent(PartComponent, FTransform::Identity);

				PartComponent->InitializeSystem();
				PartComponent->ActivateSystem();

				if (PartComponent->WarmupTime == 0.0f)
				{
					ParticleSystem->PreviewComponent->ResetBurstLists();

					float WarmupElapsed = 0.f;
					float WarmupTimestep = 0.02f;
					while (WarmupElapsed < ParticleSystem->ThumbnailWarmup)
					{
						ParticleSystem->PreviewComponent->TickComponent(WarmupTimestep, LEVELTICK_All, nullptr);
						WarmupElapsed += WarmupTimestep;
						ThumbnailFXSystem->Tick(ParticleSystem->PreviewComponent->GetWorld(), WarmupTimestep);
					}
				}
			}
		}
	}

protected:
	virtual void GetViewMatrixParameters(const float InFOVDegrees, FVector& OutOrigin, float& OutOrbitPitch, float& OutOrbitYaw, float& OutOrbitZoom) const override
	{
		check(PartComponent);
		check(PartComponent->Template);

		UParticleSystem* ParticleSystem = PartComponent->Template;

		OutOrigin = FVector::ZeroVector;
		OutOrbitPitch = -11.25f;
		OutOrbitYaw = -157.5f;
		OutOrbitZoom = ParticleSystem->ThumbnailDistance;
	}

private:
	UParticleSystemComponent* PartComponent;
	TSharedPtr<FFXSystemInterface> ThumbnailFXSystem;
};

UParticleSystemThumbnailRenderer::UParticleSystemThumbnailRenderer(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Structure to hold one-time initialization
	struct FConstructorStatics
	{
		ConstructorHelpers::FObjectFinder<UTexture2D> PSysThumbnail_NoImage;
		ConstructorHelpers::FObjectFinder<UTexture2D> PSysThumbnail_OOD;
		FConstructorStatics()
			: PSysThumbnail_NoImage(TEXT("/Engine/EditorMaterials/ParticleSystems/PSysThumbnail_NoImage"))
			, PSysThumbnail_OOD(TEXT("/Engine/EditorMaterials/ParticleSystems/PSysThumbnail_OOD"))
		{
		}
	};
	static FConstructorStatics ConstructorStatics;

	NoImage = ConstructorStatics.PSysThumbnail_NoImage.Object;
	OutOfDate = ConstructorStatics.PSysThumbnail_OOD.Object;
	ThumbnailScene = nullptr;
}

void UParticleSystemThumbnailRenderer::GetThumbnailSize(UObject* Object, float Zoom, uint32& OutWidth, uint32& OutHeight) const
{
	// Particle system thumbnails will be 1024x1024 at 100%.
	UParticleSystem* PSys = Cast<UParticleSystem>(Object);
	if (PSys != nullptr)
	{
		if ((PSys->bUseRealtimeThumbnail) ||
			(PSys->ThumbnailImage) || 
			(NoImage))
		{
			OutWidth = FMath::TruncToInt(1024 * Zoom);
			OutHeight = FMath::TruncToInt(1024 * Zoom);
		}
		else
		{
			// Nothing valid to display
			OutWidth = OutHeight = 0;
		}
	}
	else
	{
		OutWidth = OutHeight = 0;
	}
}

void UParticleSystemThumbnailRenderer::Draw(UObject* Object, int32 X, int32 Y, uint32 Width, uint32 Height, FRenderTarget* RenderTarget, FCanvas* Canvas, bool bAdditionalViewFamily)
{
	if (GUnrealEd->GetThumbnailManager())
	{
		UParticleSystem* ParticleSystem = Cast<UParticleSystem>(Object);
		if (ParticleSystem != nullptr)
		{
			if ( ParticleSystem->bUseRealtimeThumbnail )
			{
				if ( ThumbnailScene == nullptr )
				{
					ThumbnailScene = new FParticleSystemThumbnailScene();
				}

				ThumbnailScene->SetParticleSystem(ParticleSystem);
				FSceneViewFamilyContext ViewFamily( FSceneViewFamily::ConstructionValues( RenderTarget, ThumbnailScene->GetScene(), FEngineShowFlags(ESFIM_Game))
					.SetTime(UThumbnailRenderer::GetTime())
					.SetAdditionalViewFamily(bAdditionalViewFamily));
			
				ViewFamily.EngineShowFlags.DisableAdvancedFeatures();
				ViewFamily.EngineShowFlags.MotionBlur = 0;

				RenderViewFamily(Canvas, &ViewFamily, ThumbnailScene->CreateView(&ViewFamily, X, Y, Width, Height));
				ThumbnailScene->SetParticleSystem(nullptr);
			}
			else if (ParticleSystem->ThumbnailImage)
			{
				Canvas->DrawTile(X,Y,Width,Height,0.f,0.f,1.f,1.f,FLinearColor::White,
					ParticleSystem->ThumbnailImage->GetResource(),false);
				if (ParticleSystem->ThumbnailImageOutOfDate == true)
				{
					Canvas->DrawTile(X,Y,Width/2,Height/2,0.f,0.f,1.f,1.f,FLinearColor::White,
						OutOfDate->GetResource(),true);
				}
			}
			else if (NoImage)
			{
				// Use the texture interface to draw
				Canvas->DrawTile(X,Y,Width,Height,0.f,0.f,1.f,1.f,FLinearColor::White,
					NoImage->GetResource(),false);
			}
		}
	}
}

void UParticleSystemThumbnailRenderer::BeginDestroy()
{
	if ( ThumbnailScene != nullptr )
	{
		delete ThumbnailScene;
		ThumbnailScene = nullptr;
	}

	Super::BeginDestroy();
}
