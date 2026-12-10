// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Nodes/Framing/BaseFramingCameraNode.h"

#include "PanningFramingCameraNode.generated.h"

/**
 * A camera node that frames a target by rotating in place.
 */
UCLASS(MinimalAPI)
class UPanningFramingCameraNode : public UBaseFramingCameraNode
{
	GENERATED_BODY()

public:

	/** Whether the camera can rotate laterally (yaw). */
	UPROPERTY(EditAnywhere, Category="Panning")
	FBooleanCameraParameter CanPanLaterally;

	/** Whether the camera can rotate vertically (pitch). */
	UPROPERTY(EditAnywhere, Category="Panning")
	FBooleanCameraParameter CanPanVertically;

public:

	GAMEPLAYCAMERAS_API UPanningFramingCameraNode(const FObjectInitializer& ObjectInit);

protected:

	// UCameraNode interface.
	virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
};


namespace UE::Cameras
{
	class FPanningFramingCameraNodeEvaluator : public FBaseFramingCameraNodeEvaluator
	{
		UE_DECLARE_CAMERA_NODE_EVALUATOR_EX(GAMEPLAYCAMERAS_API, FPanningFramingCameraNodeEvaluator, FBaseFramingCameraNodeEvaluator)

	protected:

		GAMEPLAYCAMERAS_API virtual void OnInitialize(const FCameraNodeEvaluatorInitializeParams& Params, FCameraNodeEvaluationResult& OutResult) override;
		GAMEPLAYCAMERAS_API virtual void OnRun(const FCameraNodeEvaluationParams& Params, FCameraNodeEvaluationResult& OutResult) override;

#if UE_GAMEPLAY_CAMERAS_DEBUG
		GAMEPLAYCAMERAS_API virtual void OnBuildDebugBlocks(const FCameraDebugBlockBuildParams& Params, FCameraDebugBlockBuilder& Builder) override;
#endif  // UE_GAMEPLAY_CAMERAS_DEBUG

	private:

		FTransform3d BuildPanningShotTransform(const FCameraPose& CameraPose) const;

	private:

		TCameraParameterReader<bool> CanPanLaterallyReader;
		TCameraParameterReader<bool> CanPanVerticallyReader;

		FRotator3d PanningRotation;

#if UE_GAMEPLAY_CAMERAS_DEBUG
		FRotator3d DebugPanningCorrection;
#endif  // UE_GAMEPLAY_CAMERAS_DEBUG
	};
}