// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SNullWidget.h"
#include "LayeringUncookedOnlyTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"

#include "UAFLayerContentProviderBase.generated.h"

class IPropertyRowGenerator;
class URigVMPin;
class SWidget;
class UUAFLayer;

USTRUCT(meta=(Hidden, PythonType))
struct FUAFLayerContentProviderBase
{
	GENERATED_BODY()
public:		
	FUAFLayerContentProviderBase() = default;
	virtual ~FUAFLayerContentProviderBase() = default;

	// Responsible for creating the traits to play the content of this layer 
	// @return The output pin of this layers content trait stack which can be linked to the blend trait stack of this layer 
	virtual URigVMPin* CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext)  { return nullptr; };
	
	// Creates the anim node description to represent the content of this layer 
	virtual bool CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) { return false; }
	
	// Responsible for creating the widget to represent this layers content in the layer stack editor
	virtual TSharedRef<SWidget> CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) { return SNullWidget::NullWidget; };

	// Optional override of the containing layers color indicator - includes overriding the color as well as the tooltip.
	// Content provider overrides get priority over blend provider overrides.
	virtual bool GetIndicatorConfigOverride(UE::UAF::Layering::FLayerIndicatorConfig& OutIndicator) const { return false; };

	// Which layers of the stack this provider may be placed on.
	virtual UE::UAF::Layering::ESupportedLayers GetSupportedLayers() const { return UE::UAF::Layering::ESupportedLayers::AllLayers; };

#if WITH_EDITOR
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const {};
#endif
	
};

