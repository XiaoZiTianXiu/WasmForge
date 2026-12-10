// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFLayerContentProviderBase.h"
#include "Factory/AnimNextFactoryParams.h"
#include "UAF/UAFAssetData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"

#include "UAFLayerAssetProvider.generated.h"

class UUAFLayer;
class UUAFLayerStack_EditorData;
class SWidget;

// Layer content provider to support any pose outputting asset 
USTRUCT(DisplayName="Asset Layer")
struct FUAFLayerAssetProvider : public FUAFLayerContentProviderBase
{
	GENERATED_BODY()

public: 
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	// Note: We need to explicitly disable warnings on these constructors/operators for clang to be happy with deprecated variables
	// this is a requirement for clang to compile without warnings.
	FUAFLayerAssetProvider() = default;
	virtual ~FUAFLayerAssetProvider() override = default;
	FUAFLayerAssetProvider(const FUAFLayerAssetProvider&) = default;
	FUAFLayerAssetProvider(FUAFLayerAssetProvider&&) = default;
	FUAFLayerAssetProvider& operator=(const FUAFLayerAssetProvider&) = default;
	FUAFLayerAssetProvider& operator=(FUAFLayerAssetProvider&&) = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	
	virtual URigVMPin* CreateLayerContentTrait(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext) override;
	virtual bool CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData) override;
	
	virtual TSharedRef<SWidget> CreateLayerContentWidget(UUAFLayer* InLayer, const TSharedRef<IPropertyRowGenerator>& LayerRowGenerator) override;
	virtual bool GetIndicatorConfigOverride(UE::UAF::Layering::FLayerIndicatorConfig& OutIndicator) const override;

	UAFLAYERINGUNCOOKEDONLY_API void SetOwningLayer(UUAFLayer* InOwningLayer);
	// Returns false and leaves the layer as it was when the provider has no owning layer, or when the anim node factory
	// refuses the asset. Only the refusal tells the author
	UAFLAYERINGUNCOOKEDONLY_API bool SetLayerAsset(UObject* InNewAsset);

	/** The asset the layer plays, or null. */
	UObject* GetLayerAsset() const
	{
		return LayerAsset;
	}

	// Whether an asset can be the content of a layer in the stack that EditorData edits, by the rule that SetLayerAsset
	// applies. For the pickers and drop targets, so that they offer no asset that SetLayerAsset then refuses
	static UAFLAYERINGUNCOOKEDONLY_API bool CanUseAsLayerAsset(const FAssetData& InAssetData, const UUAFLayerStack_EditorData* EditorData);
	
#if WITH_EDITOR
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const override;
#endif
	
#if WITH_EDITORONLY_DATA
	void PostSerialize(const FArchive& Ar);
#endif
	
private:
	void OnLayerAssetSelectionChanged(const FAssetData& InAssetData);
	bool IsObjectOwningLayerStack(const FSoftObjectPath& InObjectPath) const;
	bool IsObjectOwningLayerStack(const TObjectPtr<UObject> InObject) const;
	
private:
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	TInstancedStruct<FUAFGraphFactoryAsset> AssetData; 
	
	// Anim node descriptor produced from the LayerAsset and user added modifiers
	UPROPERTY(EditAnywhere, Category = "Layer|Content")
	UE::UAF::FUAFAnimNodeDescEx LayerAssetAnimNodeDesc;

	UPROPERTY()
	TObjectPtr<UObject> LayerAsset = nullptr;

	// Weak back-pointer to the layer that owns this provider
	UPROPERTY()
	TWeakObjectPtr<UUAFLayer> OuterLayer = nullptr;

#if WITH_EDITORONLY_DATA
	UE_DEPRECATED(5.8, "Factory Parameters are not used directly anymore, instead it uses FUAFAssetData internally")
	UPROPERTY()
	FAnimNextFactoryParams Parameters_DEPRECATED;
#endif
	
};

template<>
struct TStructOpsTypeTraits<FUAFLayerAssetProvider> : public TStructOpsTypeTraitsBase2<FUAFLayerAssetProvider>
{
#if WITH_EDITORONLY_DATA
	enum
	{
		WithPostSerialize = true,
	};
#endif
};
