// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "GameplayViewportClient.h"
#include "InputCoreTypes.h"
#include "UObject/GCObject.h"
#include "SceneTypes.h"

#define UE_API MODULARVIEWPORTS_API

class UCameraComponent;
class FSceneViewFamilyContext;
struct FSceneViewInitOptions;

namespace UE
{
	/** A Viewport Client that renders a single UCameraComponent. */
	class FCameraViewportClient : public FGameplayViewportClient, public FGCObject
	{
		TWeakObjectPtr<const UCameraComponent> Camera;
		TWeakObjectPtr<UWorld> ViewStateWorld;
		FSceneViewStateReference ViewState;
		ETouchEventFamilies EnabledTouchEventFamilies;
		ECollisionChannel TouchTraceChannel;
		float TouchTraceDistance;
		TWeakObjectPtr<UPrimitiveComponent> TouchedPrimitives[EKeys::NUM_TOUCH_KEYS];

	public:
		UE_API FCameraViewportClient(
			const UCameraComponent&,
			ETouchEventFamilies EnabledTouchEventFamilies = ETouchEventFamilies::All,
			ECollisionChannel TouchTraceChannel = ECC_Visibility,
			float TouchTraceDistance = 100000.0f);

		ECollisionChannel GetTouchTraceChannel() const
		{
			return TouchTraceChannel;
		}

		float GetTouchTraceDistance() const
		{
			return TouchTraceDistance;
		}

		const TWeakObjectPtr<const UCameraComponent>& GetCameraComponent() const
		{
			return Camera;
		}

		/** Extracts projection data (view rect, rotation matrix, projection matrix) from the camera.
		 *
		 * Only safe to call within GC Lock.
		 */
		UE_API void CalculateProjectionData(const FViewport& Viewport, FSceneViewProjectionData& OutProjectionData) const;

		// FGCObject interface
		UE_API virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		UE_API virtual FString GetReferencerName() const override;
		// ~FGCObject interface

		// FViewportClient interface
		UE_API virtual UWorld* GetWorld() const override;
		UE_API virtual void Draw(FViewport* Viewport, FCanvas* Canvas) override;
		UE_API virtual bool InputTouch(FViewport* const Viewport, const FTouchId TouchId, const ETouchType::Type Type,
			const FVector2D& TouchLocation, const float Force, const uint64 Timestamp) override;
		// ~FViewportClient interface

	protected:
		/** Fills the scene view init options for this camera's view. Returns false if no valid view can be produced.
		 *  Override (calling Super) to customize the FSceneView - for example OutInitOptions.HiddenPrimitives.Add(...) to
		 *  cull specific primitives from this view. Mirrors ULocalPlayer::CalcSceneViewInitOptions, the equivalent seam
		 *  on the player-driven view path. */
		UE_API virtual bool CalcSceneViewInitOptions(FSceneViewInitOptions& OutInitOptions, const FViewport& Viewport) const;

		/** Builds the view family (and its single FSceneView) for this camera, sourcing options from CalcSceneViewInitOptions. */
		TUniquePtr<FSceneViewFamilyContext> BuildViewFamily(const FViewport& Viewport);

		void SetTouchTraceChannel(ECollisionChannel InTouchTraceChannel)
		{
			TouchTraceChannel = InTouchTraceChannel;
		}

		void SetTouchTraceDistance(float InTouchTraceDistance)
		{
			TouchTraceDistance = InTouchTraceDistance;
		}
	};
}

#undef UE_API
