// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API UAF_API

class UUAFAttributeSchema;

namespace UE::UAF
{
	// A pose a node holds beyond the evaluation pass that produced it.
	// GetPose() compares against the current schema being evaluated with, if mismatched then the pose is thrown away.
	class FPoseValueBundleSnapshot
	{
	public:
		UE_API FPoseValueBundleSnapshot();
		UE_API explicit FPoseValueBundleSnapshot(const FPoseValueBundle& InPose);
		UE_API explicit FPoseValueBundleSnapshot(FPoseValueBundleHeap&& InPose);

		// Copies InPose's contents in and remembers the schema its sets index into
		UE_API void SetPose(const FPoseValueBundle& InPose);

		// Returns the captured pose if it was captured against CurrentSchema, otherwise nullptr
		[[nodiscard]] UE_API const FPoseValueBundle* GetPose(const UUAFAttributeSchema* CurrentSchema) const;

	private:
		TOptional<FPoseValueBundleHeap> Pose;

		// The schema the stored pose uses. Intentionally weak.
		TWeakObjectPtr<const UUAFAttributeSchema> Schema;
	};
}

#undef UE_API
