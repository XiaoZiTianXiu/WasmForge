// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "CoreMinimal.h"
#include "LayeringUncookedOnlyTypes.h"
#include "UAFLayeringCommonTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "Widgets/SNullWidget.h"
#include "UAFLayerBlendProviderBase.generated.h"

namespace UE::UAF::Layering
{
	struct FUAFDefaultLayerNodeDesc;
}

class IPropertyRowGenerator;
class URigVMPin;
class SWidget;

USTRUCT(meta=(Hidden, PythonType))
struct FUAFLayerBlendProviderBase
{
	GENERATED_BODY()

public:
	FUAFLayerBlendProviderBase() = default;
	virtual ~FUAFLayerBlendProviderBase() = default;
	
	// Responsible for creating traits to represent this blend and link inputs to the relevant traits.
	// @return The final output pin of this layer blend which can be linked as input by other layers or be linked to the result of the graph
	virtual URigVMPin* CreateBlendGraphTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext) { return nullptr; };
	
	// Creates the anim node data needed to represent the blend behavior for this layer 
	virtual bool CreateLayerBlendAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, TInstancedStruct<UE::UAF::Layering::FUAFDefaultLayerNodeDesc>& OutAnimNodeData) { return false; }
	
	// Creates the widget to represent this blend in the layer stack editor
	virtual TSharedRef<SWidget> CreateLayerBlendWidget(const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) { return SNullWidget::NullWidget;} ;
	
	// Optional override of the containing layers background brush 
	virtual const FSlateBrush* GetOverrideLayerBackground() const { return nullptr; };
	
	// Optional override of the outers layers color indicator, only used when the content provider does not override it.
	virtual bool GetIndicatorConfigOverride(UE::UAF::Layering::FLayerIndicatorConfig& OutIndicator) const { return false; };

	// Which layers of the stack this provider may be placed on.
	virtual UE::UAF::Layering::ESupportedLayers GetSupportedLayers() const { return UE::UAF::Layering::ESupportedLayers::AllLayers; };

	// True if the owning layer should only cache its output instead of contributing it downstream.
	virtual bool IsCacheOnly() const { return false; };

	void SetAlwaysUpdateChildren(bool bInAlwaysUpdate) { bAlwaysUpdateChildren = bInAlwaysUpdate; };
	bool GetAlwaysUpdateChildren() const { return bAlwaysUpdateChildren; };
	
#if WITH_EDITOR
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const {};
#endif
	
private:
	bool bAlwaysUpdateChildren = false;	
};


