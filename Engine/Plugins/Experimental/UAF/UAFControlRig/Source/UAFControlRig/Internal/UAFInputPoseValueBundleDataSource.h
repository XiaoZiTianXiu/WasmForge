// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/Attributes/TypedSetSchema.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "UAFInputPoseValueBundleDataSource.generated.h"

class UAbstractSkeletonLabelBinding;

namespace UE::UAF
{
	class FPoseValueBundle;
}

UCLASS(MinimalAPI)
class UUAFInputPoseValueBundleDataSource : public UObject
{
	GENERATED_BODY()

public:
	// Data source registry key for this type.
	static FName GetKey()
	{
		static const FName Key = FName("UAFInputPoseValueBundleDataSource");
		return Key;
	}

	void SetPoseValueBundle(UE::UAF::FPoseValueBundle* InPose) { Pose = InPose; }
	UE::UAF::FPoseValueBundle* GetPoseValueBundle() { return Pose; }

	// The named set the current evaluation is running with, owned by the schema it was baked into.
	void SetActiveNamedSet(const UE::UAF::FNamedSetSchema& InActiveNamedSet) { ActiveNamedSet = &InActiveNamedSet; }
	const UE::UAF::FNamedSetSchema* GetActiveNamedSet() const { return ActiveNamedSet; }

	// The label binding the current evaluation is running with, used by rig units to resolve abstract labels.
	void SetLabelBinding(const UAbstractSkeletonLabelBinding* InLabelBinding) { LabelBinding = InLabelBinding; }
	const UAbstractSkeletonLabelBinding* GetLabelBinding() const { return LabelBinding; }

	void ClearEvaluationState()
	{
		Pose = nullptr;
		ActiveNamedSet = nullptr;
		LabelBinding = nullptr;
	}

private:
	// Owned by the evaluation context that piped them in, only valid for the duration of a single evaluation.
	UE::UAF::FPoseValueBundle* Pose = nullptr;
	const UE::UAF::FNamedSetSchema* ActiveNamedSet = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<const UAbstractSkeletonLabelBinding> LabelBinding;
};
