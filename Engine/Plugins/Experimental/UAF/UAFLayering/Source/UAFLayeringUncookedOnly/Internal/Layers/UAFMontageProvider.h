// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/NotNull.h"
#include "UAFLayerContentProviderWithInput.h"

#include "UAFMontageProvider.generated.h"

class UUAFLayer;
class SWidget;

// Layer content provider to support legacy montages
USTRUCT(DisplayName="Montage Layer")
struct FUAFMontageProvider : public FUAFLayerContentProviderWithInput
{
	GENERATED_BODY()
public:
	virtual URigVMPin* CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext) override;

	// The slot name of the montage provider InLayer uses, NAME_None when it uses another content provider.
	// Resolved through the layer because the provider lives in the layer's instanced struct buffer, which is reallocated when the content provider type changes.
	static UAFLAYERINGUNCOOKEDONLY_API FName GetSlotName(TNotNull<UUAFLayer*> InLayer);

	// Transacted edit of the slot name of the montage provider InLayer uses.
	// Returns false, without dirtying the asset, when the layer uses another content provider or the name is unchanged.
	static UAFLAYERINGUNCOOKEDONLY_API bool SetSlotName(TNotNull<UUAFLayer*> InLayer, FName InSlotName);

protected:
	virtual bool CreateContentAnimNodeDescWithInput(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, const UE::UAF::FUAFAnimNodeDescEx& InputPoseNodeDesc, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) override;
	virtual TSharedRef<SWidget> CreateContentBodyWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) override;

private:
	// The name of this slot.
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	FName SlotName = NAME_None;

	// If true it will always update the source input, even when montages are fully blended in.
	// Only applicable for trait data, anim nodes currently have no equivalent.
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	bool bAlwaysUpdateSource = false;

	// Disables synchronization for this slot even if the playing montage has a sync group setup.
	// Only applicable for trait data, anim nodes currently have no equivalent.
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	bool bDisableSynchronization = false;
};


