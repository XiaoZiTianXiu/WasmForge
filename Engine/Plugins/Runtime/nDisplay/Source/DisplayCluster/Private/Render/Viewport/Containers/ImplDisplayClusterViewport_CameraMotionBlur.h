// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "SceneView.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_CameraMotionBlur.h"
#include "Render/Viewport/Containers/DisplayClusterViewport_Context.h"

class FImplDisplayClusterViewport_CameraMotionBlur
{
public:
	inline void SetupSceneView(const FDisplayClusterViewport_Context& ViewportContext, FSceneView& InOutView) const
	{
		switch (BlurSetup.Mode)
		{
		case EDisplayClusterViewport_CameraMotionBlur::Off:
			//The value in shader maps to this: CAMERA_MOTION_BLUR_MODE = 0
			InOutView.bCameraMotionBlur = false;
			break;

		case EDisplayClusterViewport_CameraMotionBlur::On:
			//The value in shader maps to this: CAMERA_MOTION_BLUR_MODE = 1
			InOutView.bCameraMotionBlur = true;
			break;

		case EDisplayClusterViewport_CameraMotionBlur::Override:
			//The value in shader maps to this: CAMERA_MOTION_BLUR_MODE = 2
			InOutView.bCameraMotionBlur = true;
			{
				const FTransform ReferenceToWorld(BlurSetup.CameraRotation, BlurSetup.CameraLocation);

				if (!PrevReferenceToWorld.IsValidIndex(ViewportContext.ContextNum))
				{
					PrevReferenceToWorld.SetNum(ViewportContext.ContextNum + 1);
				}

				TOptional<FTransform>& PrevContextReferenceToWorld = PrevReferenceToWorld[ViewportContext.ContextNum];
				if (!PrevContextReferenceToWorld.IsSet())
				{
					PrevContextReferenceToWorld = ReferenceToWorld;
				}

				// The rendered view can face any direction relative to the reference (an ICVFX camera turned toward a
				// side wall), so both frames are built from the rendered view. The previous frame keeps the view's
				// current pose relative to the reference, which leaves only the reference's own motion in the blur.
				const FVector& ViewLocation = ViewportContext.ViewData.RenderLocation;
				const FRotator& ViewRotation = ViewportContext.ViewData.RenderRotation;
				const FTransform PrevViewToWorld = FTransform(ViewRotation, ViewLocation).GetRelativeTransform(ReferenceToWorld) * PrevContextReferenceToWorld.GetValue();

				const FMatrix& ProjectionMatrix = ViewportContext.GetRenderProjectionMatrix();
				const FViewMatrices ViewMatrices = MakeViewMatrices(ViewLocation, ViewRotation, ProjectionMatrix);
				const FViewMatrices PrevViewMatrices = MakeViewMatrices(PrevViewToWorld.GetLocation(), PrevViewToWorld.Rotator(), ProjectionMatrix);

				const FVector DeltaTranslation = (PrevViewMatrices.GetPreViewTranslation() - ViewMatrices.GetPreViewTranslation()) * BlurSetup.TranslationScale;

				const FMatrix InvViewProj = ViewMatrices.ComputeInvProjectionNoAAMatrix() * ViewMatrices.GetTranslatedViewMatrix().GetTransposed();
				const FMatrix PrevViewProj = FTranslationMatrix(DeltaTranslation) * PrevViewMatrices.GetTranslatedViewMatrix() * PrevViewMatrices.ComputeProjectionNoAAMatrix();

				InOutView.ClipToPrevClipOverride = InvViewProj * PrevViewProj;

				PrevContextReferenceToWorld = ReferenceToWorld;
			}
			break;

		case EDisplayClusterViewport_CameraMotionBlur::Undefined:
		default:
			break;
		}
	}

	void BeginUpdateSettings()
	{
		BlurSetup = FDisplayClusterViewport_CameraMotionBlur();
	}

public:
	FDisplayClusterViewport_CameraMotionBlur BlurSetup;

private:
	static FViewMatrices MakeViewMatrices(const FVector& InViewOrigin, const FRotator& InViewRotation, const FMatrix& InProjectionMatrix)
	{
		FViewMatrices::FMinimalInitializer Initializer;
		Initializer.ViewRotationMatrix = FInverseRotationMatrix(InViewRotation) * FMatrix(
			FPlane(0, 0, 1, 0),
			FPlane(1, 0, 0, 0),
			FPlane(0, 1, 0, 0),
			FPlane(0, 0, 0, 1));
		Initializer.ViewOrigin = InViewOrigin;
		Initializer.ProjectionMatrix = InProjectionMatrix;

		return FViewMatrices(Initializer);
	}

private:
	/** Reference transform (BlurSetup.CameraLocation/Rotation) from the previous frame, per context. */
	mutable TArray<TOptional<FTransform>> PrevReferenceToWorld;
};

