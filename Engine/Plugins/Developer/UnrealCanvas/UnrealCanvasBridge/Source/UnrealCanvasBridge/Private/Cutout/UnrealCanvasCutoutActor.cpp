// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cutout/UnrealCanvasCutoutActor.h"
#include "UnrealCanvasBridgeModule.h"

#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/PlayerCameraManager.h"
#include "UObject/ConstructorHelpers.h"

#if WITH_EDITOR
	#include "Editor.h"
	#include "LevelEditorViewport.h"
#endif

const FString AUnrealCanvasCutoutActor::CutoutMaterialPath =
	TEXT("/UnrealCanvasBridge/Materials/M_UnrealCanvasCutout");

AUnrealCanvasCutoutActor::AUnrealCanvasCutoutActor()
{
	PrimaryActorTick.bCanEverTick = true;

	// Bare SceneComponent root — FaceCamera() rewrites this every tick via
	// SetActorRotation(yaw-only). The plane mesh sits underneath with its own
	// fixed relative rotation, which the yaw rewrite leaves alone.
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	// Engine built-in 100x100 unit plane, scaled via actor transform.
	PlaneMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaneMesh"));
	PlaneMesh->SetupAttachment(SceneRoot);

	// UE plane mesh lies on its local XY plane (normal +Z up). We need to
	// reorient it so its normal points along the actor's +X (forward — the
	// direction FaceCamera yaws toward) AND its texture reads upright in
	// camera view (image U axis horizontal, V axis vertical).
	//
	// The basis change is:
	//   plane-local +X (U)      -> parent +Y  (camera right)
	//   plane-local +Y (V)      -> parent +Z  (camera up)
	//   plane-local +Z (normal) -> parent +X  (forward)
	//
	// Rotation matrix [[0,0,1],[1,0,0],[0,1,0]], which decomposes to
	// FRotator(Pitch=0, Yaw=90, Roll=90) in UE's intrinsic ZYX convention.
	// Lives on the mesh-relative (not actor-relative) so FaceCamera()'s
	// yaw-only SetActorRotation can't clobber it.
	PlaneMesh->SetRelativeRotation(FRotator(0.f, 90.f, 90.f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMeshAsset(
		TEXT("/Engine/BasicShapes/Plane"));
	if (PlaneMeshAsset.Succeeded())
	{
		PlaneMesh->SetStaticMesh(PlaneMeshAsset.Object);
	}

	// No shadows — they'd confuse the image generator the cutout feeds into.
	PlaneMesh->SetCastShadow(false);
	PlaneMesh->bCastDynamicShadow = false;
	PlaneMesh->bCastStaticShadow  = false;

	PlaneMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Stable ID generated once at construction; ordinary non-transient UPROPERTY
	// serialization carries it with the level so MCP callers can refer to a
	// specific cutout across sessions. PostDuplicate/PostEditImport regenerate
	// it on copy/paste/duplicate.
	CutoutID = FGuid::NewGuid();
}

void AUnrealCanvasCutoutActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	UpdateMaterial();
}

void AUnrealCanvasCutoutActor::BeginPlay()
{
	Super::BeginPlay();
	UpdateMaterial();
}

void AUnrealCanvasCutoutActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	FaceCamera();
}

bool AUnrealCanvasCutoutActor::SetActiveVariant(int32 Index)
{
	if (!Variants.IsValidIndex(Index))
	{
		return false;
	}
	ActiveVariantIndex = Index;
	UpdateMaterial();
	return true;
}

UTexture2D* AUnrealCanvasCutoutActor::GetActiveTexture() const
{
	if (!Variants.IsValidIndex(ActiveVariantIndex))
	{
		return nullptr;
	}
	return Variants[ActiveVariantIndex].Texture;
}

void AUnrealCanvasCutoutActor::FaceCamera()
{
	FVector CameraLocation = FVector::ZeroVector;
	bool bHaveCamera = false;

#if WITH_EDITOR
	// In editor (not PIE), follow the user's focused level-editor viewport.
	// We deliberately do NOT walk GEditor->GetActiveViewport()->GetClient(): the
	// active viewport's client is an FViewportClient with no UE-side RTTI, and
	// a static_cast to FEditorViewportClient* is unsafe — it might be a UMG
	// preview, a material editor preview, or a PIE game viewport client.
	// GCurrentLevelEditingViewportClient and GetLevelViewportClients() both
	// return typed FLevelEditorViewportClient pointers, so the cast hazard is
	// gone by construction.
	if (GEditor && GetWorld() && !GetWorld()->IsGameWorld())
	{
		FLevelEditorViewportClient* VPC = GCurrentLevelEditingViewportClient;
		if (!VPC || !VPC->IsPerspective())
		{
			VPC = nullptr;
			for (FLevelEditorViewportClient* Candidate : GEditor->GetLevelViewportClients())
			{
				if (Candidate && Candidate->IsPerspective() && Candidate->IsVisible())
				{
					VPC = Candidate;
					break;
				}
			}
		}
		if (VPC)
		{
			CameraLocation = VPC->GetViewLocation();
			bHaveCamera = true;
		}
	}
#endif

	if (!bHaveCamera)
	{
		if (APlayerCameraManager* CameraManager =
			UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			CameraLocation = CameraManager->GetCameraLocation();
			bHaveCamera = true;
		}
	}

	if (!bHaveCamera)
	{
		return;
	}

	// Yaw-only — keep the plane vertical. Tilting toward the camera would
	// distort foreshortening when used as image-gen conditioning.
	FVector Direction = CameraLocation - GetActorLocation();
	Direction.Z = 0.f;
	if (!Direction.IsNearlyZero())
	{
		const FRotator NewRotation = Direction.Rotation();
		SetActorRotation(FRotator(0.f, NewRotation.Yaw, 0.f));
	}
}

void AUnrealCanvasCutoutActor::UpdateMaterial()
{
	if (!CutoutMaterial)
	{
		UMaterialInterface* BaseMaterial = Cast<UMaterialInterface>(
			StaticLoadObject(UMaterialInterface::StaticClass(), nullptr,
				*CutoutMaterialPath));

		if (BaseMaterial)
		{
			CutoutMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
			PlaneMesh->SetMaterial(0, CutoutMaterial);
		}
		else
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning,
				"[UnrealCanvasCutout] Could not load base material at %ls. "
				"The cutout will render with the engine default until the asset is shipped at this path.",
				*CutoutMaterialPath);
			return;
		}
	}

	if (CutoutMaterial)
	{
		UTexture2D* ActiveTex = GetActiveTexture();
		// Push the texture pointer unconditionally — including null. Skipping the
		// Set when ActiveTex is null would leave the previous variant's texture
		// stuck on the MID, so the "show nothing" contract documented on
		// GetActiveTexture (out-of-range / empty Variants) would be broken.
		CutoutMaterial->SetTextureParameterValue(TEXT("ReferenceTexture"), ActiveTex);
		CutoutMaterial->SetScalarParameterValue(TEXT("Intensity"), Intensity);

		// Hide the plane entirely when there's no texture so the user sees a
		// blank cutout instead of the engine default-texture checkerboard.
		PlaneMesh->SetVisibility(ActiveTex != nullptr);
	}
}

FTransform AUnrealCanvasCutoutActor::GetPivotTransform() const
{
	// Pivot = actor center. Identity-equivalent to GetActorTransform; kept as a
	// dedicated UFUNCTION so downstream consumers (gen pipeline, MCP) don't
	// hard-code the equivalence and we can introduce an offset later if needed.
	return GetActorTransform();
}

void AUnrealCanvasCutoutActor::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);

	// PIE duplicates the editor world into a play world; the PIE actor must
	// keep the editor actor's CutoutID so MCP-side ID-based lookups stay
	// consistent across the editor/play boundary. Only regenerate for true
	// editor duplications (copy/paste, Alt-drag, Ctrl+D, level duplicate).
	if (DuplicateMode != EDuplicateMode::PIE)
	{
		CutoutID = FGuid::NewGuid();
	}
}

#if WITH_EDITOR
void AUnrealCanvasCutoutActor::PostEditImport()
{
	Super::PostEditImport();

	// Paste from the editor clipboard reconstructs the actor via UEdGraph-style
	// import which does NOT route through PostDuplicate. Regenerate here so a
	// pasted cutout is independently addressable from its source.
	CutoutID = FGuid::NewGuid();
}

void AUnrealCanvasCutoutActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(AUnrealCanvasCutoutActor, Intensity) ||
	    PropertyName == GET_MEMBER_NAME_CHECKED(AUnrealCanvasCutoutActor, ActiveVariantIndex))
	{
		UpdateMaterial();
	}
}

void AUnrealCanvasCutoutActor::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent)
{
	Super::PostEditChangeChainProperty(PropertyChangedEvent);

	// Chain event fires for nested USTRUCT field edits — catches FCutoutVariant::Texture
	// and ::Label changes inside the Variants array, plus array add/remove.
	const FName PropertyName = PropertyChangedEvent.GetPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(AUnrealCanvasCutoutActor, Variants) ||
	    PropertyName == GET_MEMBER_NAME_CHECKED(FCutoutVariant, Texture) ||
	    PropertyName == GET_MEMBER_NAME_CHECKED(FCutoutVariant, Label))
	{
		UpdateMaterial();
	}
}
#endif
