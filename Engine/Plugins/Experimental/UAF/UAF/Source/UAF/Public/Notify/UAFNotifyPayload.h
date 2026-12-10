// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifyQueue.h"
#include "UAFNotifyPayload.generated.h"

#define UE_API UAF_API

class UAnimSequenceBase;
class UUAFComponent;
class UAbstractSkeletonLabelBinding;
struct FAnimNextGraphLODPose;
struct FUAFAssetInstance;

/** 
 * Notify context passed to UUAFNotifyHandler events.
 * 
 * Per-instance parameters arrive as pins from FRigVMTrait_UAFNotifyParameters.
 * Native C++ handlers can cast the provided notify to their expected type for this info.
 * 
 * Provides Pose / label binding for convience, to keep Native handlers from re-deriving this per notify.
 * For RigVM events, use FRigUnit_UAFGetNotifyValueBundle for the same info.
 */
USTRUCT(BlueprintType)
struct FUAFNotifyPayload
{
	GENERATED_BODY()

public:

	// Get authored start time of the notify in the animation, in seconds.
	UE_API float GetNotifyStartTime() const;

	// Sets the authored start time in the animation, in seconds.
	UE_API void SetNotifyStartTime(float InNotifyStartTime);

	// Get total span duration in seconds (0 for point notifies).
	UE_API float GetNotifyTotalDuration() const;

	// Sets the total span duration in seconds (0 for point notifies).
	UE_API void SetNotifyTotalDuration(float InNotifyTotalDuration);

	// Get seconds elapsed within the span.
	UE_API float GetNotifyActiveTime() const;

	// Sets the seconds elapsed within the span.
	UE_API void SetNotifyActiveTime(float InNotifyActiveTime);

	// Get blend weight of the source that produced this notify.
	UE_API float GetCurrentWeight() const;

	// Sets the blend weight of the source that produced this notify.
	UE_API void SetCurrentWeight(float InCurrentWeight);

	// Get frame delta time for this dispatch.
	UE_API float GetDeltaTime() const;

	// Sets the frame delta time for this dispatch.
	UE_API void SetDeltaTime(float InDeltaTime);

	// Get the animation sequence this notify was placed on.
	UE_API UAnimSequenceBase* GetAnimation() const;

	// Sets the animation sequence this notify was placed on.
	UE_API void SetAnimation(UAnimSequenceBase* InAnimation);

	// Get per-track notify instance (Notify or NotifyState).
	UE_API UObject* GetNotifyInstance() const;

	// Sets the per-track notify instance (Notify or NotifyState).
	UE_API void SetNotifyInstance(UObject* InNotifyInstance);

	// Get event reference for this dispatch; identifies the firing instance.
	UE_API const FAnimNotifyEventReference& GetEventReference() const;

	// Sets the event reference for this dispatch.
	UE_API void SetEventReference(const FAnimNotifyEventReference& InEventReference);

	// Get the hosting UUAFComponent, if any; gives world/bone-label context.
	UE_API UUAFComponent* GetHostComponent() const;

	// Sets the hosting UUAFComponent.
	UE_API void SetHostComponent(UUAFComponent* InHostComponent);

	// Get if this notify is blending out anywhere in the parent anim node tree.
	UE_API bool GetIsBlendingOut() const;

	// Sets if this notify is blending out anywhere in the parent anim node tree.
	UE_API void SetIsBlendingOut(bool bInIsBlendingOut);

	// Get live pose for label reads. Raw ptr into transient WT data, do not cache.
	UE_API FAnimNextGraphLODPose* GetEvaluatedPose() const;

	// Sets the live pose ptr for label reads (transient WT data, do not cache).
	UE_API void SetEvaluatedPose(FAnimNextGraphLODPose* InEvaluatedPose);

	// Get the label binding the graph ran with. Raw ptr into transient WT data, do not cache.
	UE_API const UAbstractSkeletonLabelBinding* GetLabelBinding() const;

	// Sets the executing label binding ptr for label reads (transient WT data).
	UE_API void SetLabelBinding(const UAbstractSkeletonLabelBinding* InLabelBinding);

	// Get live instance owning variables. Raw ptr into transient WT data, do not cache.
	UE_API FUAFAssetInstance* GetVariablesOwner() const;

	// Sets the variables owner ptr (transient WT data).
	UE_API void SetVariablesOwner(FUAFAssetInstance* InVariablesOwner);

	// Address of the nearest injection site above the node that produced this notify, or null (see FUAFNotifyDispatchEntry::InjectionSite).
	// The site is alive while the notify's Begin is dispatched. Afterwards, compare it only: it can name a destroyed site.
	// Only an inline handler (RunNativeHandlerOnGameThread() returns false) may dereference it, as a game thread handler runs later.
	UE_API const void* GetInjectionSite() const;

	// Sets the injection site of the notify.
	void SetInjectionSite(const void* InInjectionSite);

private:

	// Authored start time of the notify in the animation, in seconds.
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	float NotifyStartTime = 0.f;

	// Total span duration in seconds (0 for point notifies).
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	float NotifyTotalDuration = 0.f;

	// Seconds elapsed within the span.
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	float NotifyActiveTime = 0.f;

	// Blend weight of the source that produced this notify at dispatch time.
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	float CurrentWeight = 1.f;

	// Frame delta time for this dispatch.
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	float DeltaTime = 0.f;

	// The animation sequence this notify was placed on.
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UAnimSequenceBase> Animation = nullptr;

	// Per-track notify instance. UObject-typed because it may be Notify or NotifyState. 
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UObject> NotifyInstance = nullptr;

	// Event reference for this dispatch. Use to identify a later firing notify as the same instance.
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	FAnimNotifyEventReference EventReference;

	// The hosting UUAFComponent, if any. Lets a handler read bone labels and world context.
	UPROPERTY(BlueprintReadOnly, Category="Notify", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UUAFComponent> HostComponent = nullptr;

	// True if this notify is blending out anywher in it's parent anim node tree.
	UPROPERTY(BlueprintReadOnly, Category = "Notify", meta = (AllowPrivateAccess = "true"))
	bool bIsBlendingOut = false;

private:

	// Live pose for bone/abstract-skeleton label reads. Raw ptr into temp WT data, do not cache.
	FAnimNextGraphLODPose* EvaluatedPose = nullptr;

	// Label binding used to map labels to pose attributes. Owned by the system instance.
	const UAbstractSkeletonLabelBinding* LabelBinding = nullptr;

	// Live shared variable owner the handler can read / write. Raw ptr into temp WT data, do not cache.
	FUAFAssetInstance* VariablesOwner = nullptr;

	// See FUAFNotifyDispatchEntry::InjectionSite.
	const void* InjectionSite = nullptr;
};

#undef UE_API