// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAFLayerContentProviderBase.h"
#include "BindableValue/UAFBindableTypes.h"
#include "LayeringUncookedOnlyTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "Widgets/SNullWidget.h"

#include "UAFLayerContentProviderWithInput.generated.h"

class IPropertyRowGenerator;
class SWidget;
class UUAFLayer;

// Base for layer content providers whose content node consumes an input pose itself e.g. a montage slot.
USTRUCT(meta = (Hidden))
struct FUAFLayerContentProviderWithInput : public FUAFLayerContentProviderBase
{
	GENERATED_BODY()

public:
	virtual bool CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) override final;
	virtual TSharedRef<SWidget> CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) override final;

protected:
	// Creates the content node for this layer, populating their input with InputPoseNodeDesc if applicable.
	virtual bool CreateContentAnimNodeDescWithInput(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, const UE::UAF::FUAFAnimNodeDescEx& InputPoseNodeDesc, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) { return false; }

	// Creates the provider specific part of this layer's content widget. The input pose type row is placed above it.
	virtual TSharedRef<SWidget> CreateContentBodyWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) { return SNullWidget::NullWidget; }

	// Whether the content consumes the input pose. If not, the input row is hidden and no input pose is compiled.
	virtual bool UsesInputPose() const { return true; }

private:
	// Creates the anim node desc that produces the input pose for the content node.
	bool CreateInputPoseAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutInputPoseNodeDesc) const;

protected:
	// Where the content node of this layer reads its input pose from.
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	EUAFLayerContentInputSource InputSource = EUAFLayerContentInputSource::NestedInput;

	// The name of the cached pose to feed into the content node.
	UPROPERTY(EditAnywhere, Category = "Layer|Content", meta = (EditCondition = "InputSource == EUAFLayerContentInputSource::CachedPose", EditConditionHides))
	FBindableName InputCachedPoseName;

	// The subtree to feed into the content node. Edited in the details panel, as it does not fit the layer row.
	UPROPERTY(EditAnywhere, Category = "Layer|Content", meta = (EditCondition = "InputSource == EUAFLayerContentInputSource::Custom", EditConditionHides))
	UE::UAF::FUAFAnimNodeDescEx CustomInputPose;
};
