// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/Framing/BaseFramingCameraNode.h"

#include "DollyFramingCameraNode.generated.h"

/**
 * A camera node that frames a target by moving along a sideways rail (left/right relative to 
 * the camera transform) and optionally also up and down.
 */
UCLASS(MinimalAPI)
class UDollyFramingCameraNode : public UBaseFramingCameraNode
{
	GENERATED_BODY()

public:

	/** Whether the dolly can move laterally. */
	UPROPERTY(EditAnywhere, Category="Dolly")
	FBooleanCameraParameter CanMoveLaterally;

	/** Whether the dolly can move vertically. */
	UPROPERTY(EditAnywhere, Category="Dolly")
	FBooleanCameraParameter CanMoveVertically;

public:

	GAMEPLAYCAMERAS_API UDollyFramingCameraNode(const FObjectInitializer& ObjectInit);

protected:

	// UCameraNode interface.
	virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
};

namespace UE::Cameras
{

	class FDollyFramingCameraNodeEvaluator : public FBaseFramingCameraNodeEvaluator
	{
		UE_DECLARE_CAMERA_NODE_EVALUATOR_EX(GAMEPLAYCAMERAS_API, FDollyFramingCameraNodeEvaluator, FBaseFramingCameraNodeEvaluator)

	protected:

		GAMEPLAYCAMERAS_API virtual void OnInitialize(const FCameraNodeEvaluatorInitializeParams& Params, FCameraNodeEvaluationResult& OutResult) override;
		GAMEPLAYCAMERAS_API virtual void OnRun(const FCameraNodeEvaluationParams& Params, FCameraNodeEvaluationResult& OutResult) override;

#if UE_GAMEPLAY_CAMERAS_DEBUG
		GAMEPLAYCAMERAS_API virtual void OnBuildDebugBlocks(const FCameraDebugBlockBuildParams& Params, FCameraDebugBlockBuilder& Builder) override;
#endif  // UE_GAMEPLAY_CAMERAS_DEBUG

	private:

		FTransform3d BuildDollyShotTransform(const FCameraPose& CameraPose) const;
		FVector3d ComputeFramingTranslation(const FCameraPose& CameraPose, TSharedPtr<const FCameraEvaluationContext> EvaluationContext);

	private:

		TCameraParameterReader<bool> CanMoveLaterallyReader;
		TCameraParameterReader<bool> CanMoveVerticallyReader;

		FVector2d DollyPosition;

#if UE_GAMEPLAY_CAMERAS_DEBUG
		FVector3d DebugNextDesiredTarget;
		FVector2d DebugDollyCorrection;
#endif  // UE_GAMEPLAY_CAMERAS_DEBUG
	};

}