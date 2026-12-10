// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureVisuals/CaptureVisuals.h"
#include "CaptureVisuals/CaptureSettings.h"
#include "CaptureVisuals/CaptureResult.h"

#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Math/Box.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "PreviewScene.h"

class UAnimationAsset;
class UDirectionalLightComponent;
class UPrimitiveComponent;
class USkeletalMesh;
class UStaticMesh;
class UWorld;

struct FCamSettings
{
	FVector		CamPos = FVector::ZeroVector;
	FRotator	CamRot = FRotator::ZeroRotator;
	float		CamDist = 0.f;
};

// ---------------------------------------------------------------------------
// RAII preview world for SM/SKM orbit and animation capture.
// ---------------------------------------------------------------------------

struct FAssetPreviewScene
{
	FPreviewScene							Scene;
	TObjectPtr<UPrimitiveComponent>			MeshComp;
	TObjectPtr<UDirectionalLightComponent>	SunLightComp;

	explicit FAssetPreviewScene(UStaticMesh* Mesh);
	explicit FAssetPreviewScene(USkeletalMesh* Mesh);

	UWorld*              GetWorld()     const { return Scene.GetWorld(); }
	UPrimitiveComponent* GetComponent() const { return MeshComp; }

	void UpdateForCamera(const FRotator& CamRot);

private:
	void SetupLighting();
};

// ---------------------------------------------------------------------------
// Capture actor bundle — SceneCapture2D + render target + capture component.
// ---------------------------------------------------------------------------

struct FCaptureActorSetup
{
	ASceneCapture2D*          Actor = nullptr;
	UTextureRenderTarget2D*   RT    = nullptr;
	USceneCaptureComponent2D* Comp  = nullptr;
	explicit operator bool() const { return Actor != nullptr; }
};

// ---------------------------------------------------------------------------
// Free function declarations (implemented in CaptureVisualsShared.cpp)
// ---------------------------------------------------------------------------

FCaptureActorSetup SpawnCaptureActor(
	UWorld* World, int32 W, int32 H, float FOV, bool bDisableShadows, float ExposureBias = -1.0f);

bool BitmapToPNG(const TArray<FColor>& Pixels, FIntPoint Dimensions, TArray<uint8>& OutBytes);

FCamSettings ComputeCameraForBox(
	const TArray<FBox>& PrimBoxes,
	const FVector&      TargetPos,
	float               FovDeg,
	float               Padding,
	float               PitchDeg,
	float               YawDeg);

// ---------------------------------------------------------------------------
// FinishAssetReadyForPreview — waits for SM/SKM compilation and streaming.
// Declared here so CaptureOrbit.cpp and CaptureAnimation.cpp can call it;
// defined in CaptureVisualsShared.cpp.
// ---------------------------------------------------------------------------

void FinishAssetReadyForPreview(UObject* Asset);
