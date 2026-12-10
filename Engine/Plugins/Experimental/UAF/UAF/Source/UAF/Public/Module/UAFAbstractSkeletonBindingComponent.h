// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Module/UAFModuleInstanceComponent.h"

#include "UAFAbstractSkeletonBindingComponent.generated.h"

class UAbstractSkeletonLabelBinding;
class UAbstractSkeletonSetBinding;

// UAF module-instance component holding the abstract skeleton bindings the system evaluates against.
USTRUCT()
struct FUAFAbstractSkeletonBindingComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// The current label binding being used.
	const UAbstractSkeletonLabelBinding* GetLabelBinding() const { return LabelBinding; }
	UAbstractSkeletonLabelBinding* GetLabelBinding() { return LabelBinding; }

	void SetLabelBinding(UAbstractSkeletonLabelBinding* InLabelBinding) { LabelBinding = InLabelBinding; }

	// The current set binding being used.
	const UAbstractSkeletonSetBinding* GetSetBinding() const { return SetBinding; }
	UAbstractSkeletonSetBinding* GetSetBinding() { return SetBinding; }

	void SetSetBinding(UAbstractSkeletonSetBinding* InSetBinding) { SetBinding = InSetBinding; }

private:
	UPROPERTY(Transient)
	TObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;

	UPROPERTY(Transient)
	TObjectPtr<UAbstractSkeletonSetBinding> SetBinding;
};
