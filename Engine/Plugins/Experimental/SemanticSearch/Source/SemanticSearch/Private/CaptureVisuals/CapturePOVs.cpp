// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureVisuals/CaptureVisuals.h"
#include "CaptureVisualsShared.h"

#include "Editor.h"
#include "Engine/World.h"
#include "RenderingThread.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY(LogSemanticSearchCapture);

constexpr int32 MAX_CUSTOM_SHOT_RESOLUTION = 2048;

// ---------------------------------------------------------------------------
// FCaptureVisuals::POV — synchronous, one render per transform
// ---------------------------------------------------------------------------

void FCaptureVisuals::POV(
	const TArray<FTransform>& Transforms,
	int32 Width,
	int32 Height,
	float FOV,
	bool  bDisableShadows,
	FCaptureVisualsCallback OnComplete)
{
	if (Transforms.IsEmpty())
	{
		OnComplete({}, TEXT("No transforms provided for POVCapture."));
		return;
	}

	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		OnComplete({}, TEXT("No editor world available for POV capture."));
		return;
	}

	const int32 W          = FMath::Clamp(Width,  1, MAX_CUSTOM_SHOT_RESOLUTION);
	const int32 H          = FMath::Clamp(Height, 1, MAX_CUSTOM_SHOT_RESOLUTION);
	const float ClampedFOV = FMath::Clamp(FOV, 5.f, 170.f);

	TArray<FCaptureResult> Images;

	for (int32 i = 0; i < Transforms.Num(); ++i)
	{
		FCaptureActorSetup Setup = SpawnCaptureActor(World, W, H, ClampedFOV, bDisableShadows);
		if (!Setup)
		{
			OnComplete({}, FString::Printf(
				TEXT("Failed to spawn capture actor for POV %d."), i));
			return;
		}

		Setup.Actor->SetActorTransform(Transforms[i]);
		Setup.Comp->CaptureScene();
		FlushRenderingCommands();

		FTextureRenderTargetResource* RTRes = Setup.RT->GameThread_GetRenderTargetResource();
		TArray<FColor> Pixels;
		if (RTRes && RTRes->ReadPixels(Pixels) && !Pixels.IsEmpty())
		{
			for (FColor& C : Pixels) C.A = 255;
			TArray<uint8> PNGBytes;
			if (BitmapToPNG(Pixels, FIntPoint(W, H), PNGBytes))
			{
				FCaptureResult R;
				R.Media.Data     = MoveTemp(PNGBytes);
				R.Media.MimeType = TEXT("image/png");
				R.CameraPosition = Transforms[i].GetLocation();
				R.CameraRotation = Transforms[i].GetRotation().Rotator();
				R.FOVDegrees     = ClampedFOV;
				Images.Add(MoveTemp(R));
			}
			else
			{
				UE_LOGF(LogSemanticSearchCapture, Warning,
					"[POVCapture] Failed to encode image for POV %d — skipping.", i);
			}
		}
		else
		{
			UE_LOGF(LogSemanticSearchCapture, Warning,
				"[POVCapture] ReadPixels failed for POV %d — skipping.", i);
		}
		FlushRenderingCommands();
		Setup.Actor->Destroy();
	}

	if (Images.IsEmpty())
		OnComplete({}, TEXT("No POV images were captured."));
	else
		OnComplete(MoveTemp(Images), {});
}
