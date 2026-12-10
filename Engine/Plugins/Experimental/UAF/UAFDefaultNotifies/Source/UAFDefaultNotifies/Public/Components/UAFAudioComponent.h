// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/AudioComponent.h"
#include "UAF/AbstractSkeleton/LabelBinding.h"
#include "UObject/WeakObjectPtr.h"
#include "UAFAudioComponent.generated.h"

class UUAFComponent;

/** 
 * UAudioComponent with UAF bone-transform label support 
 * 
 * @TODO: Long term this may become uncessary if audio natively supports UAF bone labels or we don't use components altogether.
 */
UCLASS(MinimalAPI)
class UUAFAudioComponent : public UAudioComponent
{
	GENERATED_BODY()

public:
	UAFDEFAULTNOTIFIES_API UUAFAudioComponent(const FObjectInitializer& ObjectInitializer);

	// Bind to a bone-transform label on the given UAF system
	UAFDEFAULTNOTIFIES_API void SetBoneTarget(UUAFComponent* InUAFComponent, const FUAFBoneTransformLabelBinding& InBinding, const FTransform& InLocalOffset = FTransform::Identity);

	// When false, the effect keeps simulating but stops following the bone (stays at spawn).
	UAFDEFAULTNOTIFIES_API void SetUpdateTransformEachTick(bool bInUpdateTransformEachTick) { bUpdateTransformEachTick = bInUpdateTransformEachTick; }

	//~ Begin UActorComponent interface
	UAFDEFAULTNOTIFIES_API virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	UAFDEFAULTNOTIFIES_API virtual void OnUnregister() override;
	//~ End UActorComponent interface

private:

	// Resolve the bound label against the live UAF system if possible and move there.
	void UpdateTransformFromBoneTarget();

private:

	// Weak: UAF cannot own this component's lifetime, so a dead system must not keep it alive.
	TWeakObjectPtr<UUAFComponent> WeakUAFComponent;

	// Abstract skeleton bone to bind against. If any.
	FUAFBoneTransformLabelBinding BoneBinding;

	// Optional offset param from notify
	FTransform LocalOffset = FTransform::Identity;

	// True if we need to upate our transform each tick. Once with a binding implies fire and linger.
	bool bUpdateTransformEachTick = true;
};
