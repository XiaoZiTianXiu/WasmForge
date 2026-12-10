// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimPose.h"

class UAnimSequence;
class UIKRetargeter;
struct FIKRetargetProcessor;

namespace UE::IKRigEditor::Private
{
	// Retargets source poses with an initialized processor, the one way the batch retarget and the scripting evaluation both do it.
	// Frames of a sequence are meant to be evaluated in order from frame 0, because some ops (speed planting, stride warping, filters)
	// carry state from one frame to the next.
	class FRetargetFrameEvaluator
	{
	public:
		FRetargetFrameEvaluator(FIKRetargetProcessor& InProcessor, const UIKRetargeter& InRetargeter, const TArray<FName>& InOverrideSetNames);

		// get ready to evaluate the frames of this sequence (resets the ops' playback state)
		void BeginSequence(UAnimSequence& InSequence);

		// retarget one frame of the current sequence and return the target pose in component space
		const TArray<FTransform>& EvaluateFrame(const int32 InFrameIndex);

		// retarget a single source pose (component space, one transform per source bone) and return the target pose in component space
		const TArray<FTransform>& EvaluatePose(const TArray<FTransform>& InSourceComponentPose);

		// the speed curves that the speed planting ops need and that were missing from a sequence (sequence name to curve names)
		const TMap<FString, TSet<FName>>& GetMissingSpeedCurves() const { return MissingSpeedCurves; }

	private:
		// scale the source pose and run the retargeter, with the bound curve values already gathered
		const TArray<FTransform>& Run(const float InDeltaTime);

		FIKRetargetProcessor& Processor;
		const UIKRetargeter& Retargeter;
		TArray<FName> OverrideSetNames;

		UAnimSequence* Sequence = nullptr;
		FAnimPoseEvaluationOptions EvaluationOptions;
		TArray<FTransform> SourceComponentPose;

		TArray<FName> SpeedCurveNames;
		TArray<FName> BoundCurveNames;
		TMap<FName, float> BoundCurveValues;
		TMap<FString, TSet<FName>> MissingSpeedCurves;
	};
}
