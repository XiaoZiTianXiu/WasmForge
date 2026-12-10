// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "ReferencePose.h"

#include "UAFRetargetAnimOp.generated.h"

struct FAnimNextGraphLODPose;

namespace UE::UAF
{
	// Runtime input shared by retarget methods.
	USTRUCT(MinimalAPI)
	struct FUAFRetargetAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFRetargetAnimOp)

		FUAFRetargetAnimOp()
			: FUAFAnimOp(1, 1)
		{
			InitializeAs<FUAFRetargetAnimOp>();
		}

		// Input pointers are valid for the current evaluation. Null clears the input.
		void SetInputPose(const FAnimNextGraphLODPose* InSourcePose, const FReferencePose* InTargetRefPose)
		{
			SourcePose = InSourcePose;
			TargetRefPose = InTargetRefPose;
		}

	protected:
		const FAnimNextGraphLODPose* SourcePose = nullptr;
		const FReferencePose* TargetRefPose = nullptr;
	};
}
