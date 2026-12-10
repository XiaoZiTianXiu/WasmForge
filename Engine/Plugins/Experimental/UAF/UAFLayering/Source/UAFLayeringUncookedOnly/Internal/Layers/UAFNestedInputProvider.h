// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAFLayerContentProviderBase.h"

#include "UAFNestedInputProvider.generated.h"

class UUAFLayer;
class SWidget;

// Layer content provider that uses the parents input as content for this layer e.g. using an outer layer stack's layer output as input to this layer stack.
USTRUCT(DisplayName="Nested Input Layer")
struct FUAFNestedInputProvider : public FUAFLayerContentProviderBase
{
	GENERATED_BODY()
public:
	virtual URigVMPin* CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext) override;
	virtual bool CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) override;
	virtual TSharedRef<SWidget> CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) override;
	virtual UE::UAF::Layering::ESupportedLayers GetSupportedLayers() const override { return UE::UAF::Layering::ESupportedLayers::BaseLayerOnly; }
};
