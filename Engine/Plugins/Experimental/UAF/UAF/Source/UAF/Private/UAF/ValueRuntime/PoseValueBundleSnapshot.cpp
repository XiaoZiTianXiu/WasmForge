// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/Attributes/UAFAttributeSchema.h"

namespace UE::UAF
{
	FPoseValueBundleSnapshot::FPoseValueBundleSnapshot() = default;

	FPoseValueBundleSnapshot::FPoseValueBundleSnapshot(const FPoseValueBundle& InPose)
	{
		SetPose(InPose);
	}

	FPoseValueBundleSnapshot::FPoseValueBundleSnapshot(FPoseValueBundleHeap&& InPose)
		: Pose(MoveTemp(InPose))
	{
		Schema = Pose.GetValue().GetNamedSet().GetAttributeSchema().Get();
	}
	
	void FPoseValueBundleSnapshot::SetPose(const FPoseValueBundle& InPose)
	{
		const FNamedSetSchema& NamedSet = InPose.GetNamedSet();

		if (!Pose.IsSet())
		{
			Pose.Emplace(NamedSet);
		}

		// Assignment rebases us onto the incoming pose's named set
		Pose.GetValue() = InPose;

		// TWeakObjectPtr assignment deduces a raw pointer, so TNonNullPtr's implicit conversion cannot fire
		Schema = NamedSet.GetAttributeSchema().Get();
	}

	const FPoseValueBundle* FPoseValueBundleSnapshot::GetPose(const UUAFAttributeSchema* CurrentSchema) const
	{
		if (!Pose.IsSet() || !Schema.IsValid() || Schema.Get() != CurrentSchema)
		{
			return nullptr;
		}

		return &Pose.GetValue();
	}
}
