// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFLayerContentProviderBase.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFCachedPoseProvider.generated.h"

class UUAFLayer;
class SWidget;

// Layer content provider to support applying cached poses
USTRUCT(DisplayName="Cached Pose Layer")
struct FUAFCachedPoseProvider : public FUAFLayerContentProviderBase
{
	GENERATED_BODY()
public:
	virtual URigVMPin* CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext) override;
	virtual bool CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) override;
	virtual TSharedRef<SWidget> CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) override;

#if WITH_EDITORONLY_DATA
	// No FUAFAnimNodeDescEx holds ModifierNodes, so the provider converts old modifiers itself when it loads or imports
	void PostSerialize(const FArchive& Ar);
	bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);
#endif

private:
	// The name of the cached pose to use 
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	FBindableName CachedPoseName;
	
	// Optional list of modifiers to apply to the cached pose 
	// Modifiers are applied in the order they are added (first wraps the cached pose)
	UPROPERTY(EditAnywhere, Category = "Data", meta = (ExcludeBaseStruct))
	TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>> ModifierNodes;
};

template<>
struct TStructOpsTypeTraits<FUAFCachedPoseProvider> : public TStructOpsTypeTraitsBase2<FUAFCachedPoseProvider>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithPostSerialize = true,
		WithImportTextItem = true,
	};
#endif
};