// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterLightCardEditorSubsystem.h"

#include "DisplayClusterLightCardEditor.h"
#include "DisplayClusterLightCardEditorHelper.h"
#include "DisplayClusterLightCardEditorModule.h"
#include "DisplayClusterLightCardActor.h"
#include "DisplayClusterLightCardEditorScriptUtils.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterRootActorContainers.h"
#include "DisplayClusterScriptErrors.h"
#include "IDisplayClusterScenePreview.h"
#include "Settings/DisplayClusterLightCardEditorSettings.h"
#include "StageActor/IDisplayClusterStageActor.h"

#include "CanvasTypes.h"
#include "Components/MeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/SpringArmComponent.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "SceneInterface.h"
#include "TextureResource.h"

namespace UE::DisplayClusterLightCardEditor::Script::Private
{
	bool IsValidProjection(EDisplayClusterLightCardEditorProjection Projection)
	{
		return static_cast<uint8>(Projection) <= static_cast<uint8>(EDisplayClusterLightCardEditorProjection::OrthographicBottom);
	}

	/** Whether the projection is a linear orthographic view, whose side is set by the camera rotation. */
	bool IsOrthographicFace(const FProjectionViewSettings& ViewSettings)
	{
		return ViewSettings.ProjectionType == EDisplayClusterMeshProjectionType::Linear && ViewSettings.IsOrthographic();
	}

	/**
	 * Moves the spring arms of the actors to where their next tick would. A light card hangs its mesh off a spring arm, which only
	 * applies a new distance when it ticks, so a card spawned or moved earlier in the same script call would render at its old distance.
	 * Ticking the arm with no elapsed time changes no saved state; re-registering it would also cycle its registration and render state.
	 */
	void UpdateSpringArms(TConstArrayView<AActor*> Actors)
	{
		TInlineComponentArray<USpringArmComponent*> SpringArms;
		for (AActor* Actor : Actors)
		{
			if (Actor == nullptr)
			{
				continue;
			}

			bool bMovedSpringArm = false;
			Actor->GetComponents(SpringArms);
			for (USpringArmComponent* SpringArm : SpringArms)
			{
				// With lag, an arm ticked with no elapsed time stays where it is
				if (SpringArm && SpringArm->IsRegistered() && !SpringArm->bEnableCameraLag && !SpringArm->bEnableCameraRotationLag)
				{
					SpringArm->TickComponent(0.f, LEVELTICK_All, nullptr);
					bMovedSpringArm = true;
				}
			}

			// A UV light card places its mesh in world space against the arm's end point, which the arm just moved; place it again, as
			// the card's next tick would
			IDisplayClusterStageActor* StageActor = Cast<IDisplayClusterStageActor>(Actor);
			if (bMovedSpringArm && StageActor)
			{
				StageActor->UpdateStageActorTransform();
			}
		}
	}

	/**
	 * Shows the hidden meshes of the UV light cards among the actors, and adds them to OutShownMeshComponents to hide again after the
	 * render. A UV light card hides its mesh unless it is a Light Card Editor proxy (ADisplayClusterLightCardActor::UpdateLightCardVisibility);
	 * nDisplay's own UV light card render shows it the same way (FDisplayClusterViewportLightCardManager::RenderUVLightCard).
	 */
	void ShowHiddenUVLightCardMeshes(TConstArrayView<AActor*> Actors, TArray<UPrimitiveComponent*>& OutShownMeshComponents)
	{
		TArray<UMeshComponent*> MeshComponents;
		for (AActor* Actor : Actors)
		{
			const ADisplayClusterLightCardActor* LightCard = Cast<ADisplayClusterLightCardActor>(Actor);
			if (LightCard == nullptr || !LightCard->IsUVActor() || LightCard->IsHidden())
			{
				continue;
			}

			MeshComponents.Reset();
			LightCard->GetLightCardMeshComponents(MeshComponents);
			for (UMeshComponent* MeshComponent : MeshComponents)
			{
				if (MeshComponent && !MeshComponent->IsVisible())
				{
					MeshComponent->SetVisibility(true);
					MeshComponent->RecreateRenderState_Concurrent();
					OutShownMeshComponents.Add(MeshComponent);
				}
			}
		}
	}
}

EDisplayClusterLightCardEditorProjection UDisplayClusterLightCardEditorSubsystem::GetLightCardEditorProjection()
{
	using namespace UE::DisplayClusterLightCardEditor::Script;

	// An open editor shows the live view, including a side chosen with its view orientation commands
	if (FDisplayClusterLightCardEditorModule* Module = FDisplayClusterLightCardEditorModule::GetLoaded())
	{
		for (const TSharedRef<FDisplayClusterLightCardEditor>& LightCardEditor : Module->GetLightCardEditors())
		{
			EDisplayClusterMeshProjectionType ProjectionMode = EDisplayClusterMeshProjectionType::Linear;
			ELevelViewportType ViewportType = LVT_Perspective;
			FRotator ViewRotation = FRotator::ZeroRotator;
			if (LightCardEditor->GetProjectionMode(ProjectionMode, ViewportType, ViewRotation))
			{
				return GetScriptProjection(ProjectionMode, ViewportType, ViewRotation);
			}
		}
	}

	const UDisplayClusterLightCardEditorSettings* Settings = GetDefault<UDisplayClusterLightCardEditorSettings>();
	if (Settings == nullptr || Settings->ProjectionMode > static_cast<uint8>(EDisplayClusterMeshProjectionType::UV))
	{
		// Unknown (old) data
		return EDisplayClusterLightCardEditorProjection::Perspective;
	}

	return GetScriptProjection(static_cast<EDisplayClusterMeshProjectionType>(Settings->ProjectionMode),
		static_cast<ELevelViewportType>(Settings->RenderViewportType), Settings->OrthographicViewRotation);
}

void UDisplayClusterLightCardEditorSubsystem::SetLightCardEditorProjection(EDisplayClusterLightCardEditorProjection Projection)
{
	using namespace UE::DisplayClusterLightCardEditor::Script;

	if (!Private::IsValidProjection(Projection))
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("SetLightCardEditorProjection: %d is not a projection"), static_cast<int32>(Projection)));
		return;
	}

	const FProjectionViewSettings ViewSettings = GetProjectionViewSettings(Projection);
	const bool bIsOrthographicFace = Private::IsOrthographicFace(ViewSettings);

	// Per-user view state, as the toolbar saves it; not transacted
	UDisplayClusterLightCardEditorSettings* Settings = GetMutableDefault<UDisplayClusterLightCardEditorSettings>();
	if (Settings == nullptr)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("SetLightCardEditorProjection: the Light Card Editor settings don't exist"));
		return;
	}

	Settings->ProjectionMode = static_cast<uint8>(ViewSettings.ProjectionType);
	Settings->RenderViewportType = static_cast<uint8>(ViewSettings.ViewportType);
	if (bIsOrthographicFace)
	{
		Settings->OrthographicViewRotation = ViewSettings.ViewRotation;
	}
	Settings->SaveConfig();

	if (FDisplayClusterLightCardEditorModule* Module = FDisplayClusterLightCardEditorModule::GetLoaded())
	{
		const TOptional<FRotator> ViewRotation = bIsOrthographicFace ? TOptional<FRotator>(ViewSettings.ViewRotation) : TOptional<FRotator>();
		for (const TSharedRef<FDisplayClusterLightCardEditor>& LightCardEditor : Module->GetLightCardEditors())
		{
			// An editor whose viewport isn't created yet reads the settings when it is
			LightCardEditor->SetProjectionMode(ViewSettings.ProjectionType, ViewSettings.ViewportType, ViewRotation);
		}
	}
}

void UDisplayClusterLightCardEditorSubsystem::RenderStageProjection(ADisplayClusterRootActor* RootActor, EDisplayClusterLightCardEditorProjection Projection, UTextureRenderTarget2D* RenderTarget)
{
	using namespace UE::DisplayClusterLightCardEditor::Script;
	using UE::DisplayCluster::Script::RaiseError;

	if (RootActor == nullptr)
	{
		RaiseError(TEXT("RenderStageProjection: RootActor is null"));
		return;
	}

	if (RenderTarget == nullptr)
	{
		RaiseError(TEXT("RenderStageProjection: RenderTarget is null"));
		return;
	}

	if (!Private::IsValidProjection(Projection))
	{
		RaiseError(FString::Printf(TEXT("RenderStageProjection: %d is not a projection"), static_cast<int32>(Projection)));
		return;
	}

	const FIntPoint Size(RenderTarget->SizeX, RenderTarget->SizeY);
	if (Size.X <= 0 || Size.Y <= 0)
	{
		RaiseError(FString::Printf(TEXT("RenderStageProjection: RenderTarget %s has zero size (%dx%d)"), *RenderTarget->GetName(), Size.X, Size.Y));
		return;
	}

	UWorld* World = RootActor->GetWorld();
	if (World == nullptr || World->Scene == nullptr || RootActor->IsTemplate())
	{
		RaiseError(FString::Printf(TEXT("RenderStageProjection: %s is not in a world that renders"), *RootActor->GetName()));
		return;
	}

	if (GUsingNullRHI)
	{
		RaiseError(TEXT("RenderStageProjection: rendering isn't available (the editor runs with the null RHI)"));
		return;
	}

	FTextureRenderTargetResource* RenderTargetResource = RenderTarget->GameThread_GetRenderTargetResource();
	if (RenderTargetResource == nullptr)
	{
		RaiseError(FString::Printf(TEXT("RenderStageProjection: RenderTarget %s has no render resource"), *RenderTarget->GetName()));
		return;
	}

	// A renderer of our own, showing the stage and its light cards, as the Light Card Editor's viewport does. The default
	// property overrides leave the stage's preview settings untouched.
	IDisplayClusterScenePreview& ScenePreview = IDisplayClusterScenePreview::Get();
	const int32 RendererId = ScenePreview.CreateRenderer();
	ON_SCOPE_EXIT
	{
		ScenePreview.DestroyRenderer(RendererId);
	};

	ScenePreview.SetRendererRootActor(RendererId, RootActor, FDisplayClusterRootActorPropertyOverrides(), EDisplayClusterScenePreviewFlags::AutoUpdateStageActors);

	// The Light Card Editor ticks its preview world before each draw; a script may render right after spawning or moving cards
	TArray<AActor*> StageActors;
	ScenePreview.GetActorsInRendererScene(RendererId, /*bIncludeRoot*/ false, StageActors);
	Private::UpdateSpringArms(StageActors);

	// The editor's default camera for the projection ("reset view")
	const FProjectionViewSettings ViewSettings = GetProjectionViewSettings(Projection);
	FVector ViewLocation = FVector::ZeroVector;
	FRotator ViewRotation = ViewSettings.ViewRotation;
	if (ViewSettings.ProjectionType != EDisplayClusterMeshProjectionType::UV)
	{
		// UV light cards and the UV plane live around the world origin; every other view looks out from the stage's view point
		const USceneComponent* ViewPoint = RootActor->GetCommonViewPoint();
		ViewLocation = ViewPoint ? ViewPoint->GetComponentLocation() : RootActor->GetActorLocation();
		ViewRotation = (RootActor->GetActorQuat() * ViewSettings.ViewRotation.Quaternion()).Rotator();
	}

	FDisplayClusterMeshProjectionRenderSettings RenderSettings;
	{
		// The helper only does the view math here; it uses our renderer and doesn't own it
		FDisplayClusterLightCardEditorHelper ProjectionHelper(RendererId);
		ProjectionHelper.SetProjectionMode(ViewSettings.ProjectionType);
		ProjectionHelper.SetIsOrthographic(ViewSettings.IsOrthographic());

		RenderSettings.RenderType = EDisplayClusterMeshProjectionOutput::Color;
		ProjectionHelper.ConfigureRenderProjectionSettings(RenderSettings, ViewLocation);
		RenderSettings.PrimitiveFilter.ShouldRenderPrimitiveDelegate = ProjectionHelper.CreateDefaultShouldRenderPrimitiveFilter();
		RenderSettings.PrimitiveFilter.ShouldApplyProjectionDelegate = ProjectionHelper.CreateDefaultShouldApplyProjectionToPrimitiveFilter();
		ProjectionHelper.GetSceneViewInitOptions(RenderSettings.ViewInitOptions, ViewSettings.FOV, Size, ViewLocation, ViewRotation);
	}

	// A one-shot render that is read back: wait for shaders a first draw would leave out, and keep the editor selection out of the image
	RenderSettings.bCompileMissingShaders = true;
	RenderSettings.EngineShowFlags.SetSelectionOutline(false);

	TArray<UPrimitiveComponent*> ShownMeshComponents;
	ON_SCOPE_EXIT
	{
		for (UPrimitiveComponent* MeshComponent : ShownMeshComponents)
		{
			MeshComponent->SetVisibility(false);
			MeshComponent->RecreateRenderState_Concurrent();
		}
	};

	if (ViewSettings.ProjectionType == EDisplayClusterMeshProjectionType::UV)
	{
		Private::ShowHiddenUVLightCardMeshes(StageActors, ShownMeshComponents);
	}

	FCanvas Canvas(RenderTargetResource, nullptr, FGameTime::GetTimeSinceAppStart(), World->Scene->GetFeatureLevel());
	Canvas.Clear(FLinearColor::Black);

	const bool bRendered = ScenePreview.Render(RendererId, RenderSettings, Canvas);
	Canvas.Flush_GameThread();
	FlushRenderingCommands();

	if (!bRendered)
	{
		RaiseError(FString::Printf(TEXT("RenderStageProjection: the stage %s couldn't be rendered"), *RootActor->GetActorLabel()));
	}
}
