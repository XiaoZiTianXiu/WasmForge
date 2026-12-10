// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAFLayerContentProviderWithInput.h"
#include "BindableValue/UAFBindableTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimNodes/UAFOverrideAssetRequest.h"

#include "UAFOverrideAssetSlotProvider.generated.h"

class IPropertyRowGenerator;
class SWidget;
class UUAFLayer;

namespace UE::UAF::Layering
{
	UENUM(BlueprintType)
	enum class EUAFOverrideSlotBehavior : uint8
	{
		// The layer blends in and out with the slot's requests, and the layer input is not used.
		// When a request stops being valid, the slot holds its last override while the layer blends out.
		// Blends use the layer's blend times unless the request overrides them.
		// Only the duration of a request's blend is used. Until transitions are integrated into layers, the layer
		// fades with its own blend options, so e.g. blend profiles or inertial blends become a plain weight fade.
		// Not supported on cache only layers or the base layer, which have no layer weight to fade.
		LayerDriven	UMETA(DisplayName = "Layer Driven"),

		// The slot blends between the layer input and its requests with DefaultBlendIn and DefaultBlendOut.
		// The layer does not blend with the requests. Without an input the slot gives a T-pose.
		SlotDriven	UMETA(DisplayName = "Slot Driven")
	};
}

// Layer content provider that plays override requests written by gameplay.
// OverrideSlotBehavior picks whether the layer or the slot blends the overrides in and out.
USTRUCT(DisplayName="Override Asset Slot Layer")
struct FUAFOverrideAssetSlotProvider : public FUAFLayerContentProviderWithInput
{
	GENERATED_BODY()
public:
	virtual URigVMPin* CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext) override;

#if WITH_EDITOR
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const override;
#endif

protected:
	virtual bool CreateContentAnimNodeDescWithInput(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, const UE::UAF::FUAFAnimNodeDescEx& InputPoseNodeDesc, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) override;
	virtual TSharedRef<SWidget> CreateContentBodyWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) override;
	virtual bool UsesInputPose() const override;

private:
	// Override requests to play. Bind this to a FUAFOverrideAssetRequest variable that gameplay writes.
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	FBindableStruct Request = FBindableStruct(UE::UAF::FUAFOverrideAssetRequest::StaticStruct());

	// Whether the layer or the slot blends the overrides in and out
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	UE::UAF::Layering::EUAFOverrideSlotBehavior OverrideSlotBehavior = UE::UAF::Layering::EUAFOverrideSlotBehavior::LayerDriven;

	// Blend from one request to the next if the new request has no BlendInOverride.
	// Blending in from and out to nothing uses the layer's blend times instead.
	UPROPERTY(EditAnywhere, NoClear, Category = "Layer|Content", meta = (EditCondition = "OverrideSlotBehavior==EUAFOverrideSlotBehavior::LayerDriven", EditConditionHides))
	TInstancedStruct<UE::UAF::FUAFTransitionDesc> DefaultBlendBetweenRequests = UE::UAF::MakeDefaultTransitionDesc();

	// Blend from the input or a previous request to a request that has no BlendInOverride
	UPROPERTY(EditAnywhere, NoClear, Category = "Layer|Content", meta = (EditCondition = "OverrideSlotBehavior==EUAFOverrideSlotBehavior::SlotDriven", EditConditionHides))
	TInstancedStruct<UE::UAF::FUAFTransitionDesc> DefaultBlendIn = UE::UAF::MakeDefaultTransitionDesc();

	// Blend back to the input when a request without a BlendOutOverride ends
	UPROPERTY(EditAnywhere, NoClear, Category = "Layer|Content", meta = (EditCondition = "OverrideSlotBehavior==EUAFOverrideSlotBehavior::SlotDriven", EditConditionHides))
	TInstancedStruct<UE::UAF::FUAFTransitionDesc> DefaultBlendOut = UE::UAF::MakeDefaultTransitionDesc();
};
