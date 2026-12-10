// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "CoreMinimal.h"
#include "LayeringUncookedOnlyTypes.h"
#include "UAFLayeringCommonTypes.h"
#include "Layers/UAFLayerBlendProviderBase.h"
#include "Layers/UAFLayerContentProviderBase.h"
#include "UAFLayerStack_EditorData.h"
#include "UAF/AnimNodes/UAFMakeAndCacheAdditivePoseNode.h"
#include "UAF/AnimOps/UAFMakeDynamicAdditiveAnimOp.h"
#include "UAFLayer.generated.h"

namespace UE::UAF
{
	struct FUAFAnimNodeDesc;
}
namespace UE::UAF::Layering
{
	class SLayerStack;
	class SLayer;
	class SLayerName;
	struct FUAFDefaultLayerNodeDesc;
}

class UAnimNextController;

enum class EAnimNextEditorDataNotifType : uint8;


// The editor representation of a layer in a layer stack
UCLASS(editinlinenew)
class UAFLAYERINGUNCOOKEDONLY_API UUAFLayer : public UObject
{
	GENERATED_BODY()

public:
	UUAFLayer();
	
	// Creates the widget to represent this layer within the layer stack 
	virtual TSharedRef<SWidget> CreateLayerWidget(TWeakPtr<const UE::UAF::Layering::SLayerStack> WeakLayerStackWidget);
	
	// Responsible for creating all traits that describe this layer 
	// Per default this will request the LayerContentProvider and LayerBlendProvider to specify the exact implementation 
	// @return Returns the output pin of the created layer. This can be nullptr if the creation failed. 
	virtual URigVMPin* CreateLayerGraphContentTraits(UE::UAF::Layering::FLayerTraitCreationContext& LayerCreationContext);
	
	// Creates the anim node desc for this layer's content (e.g. the animation asset it plays).
	virtual bool CreateLayerContentAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, UE::UAF::FUAFAnimNodeDescEx& OutAnimNodeData);
	
	// Creates the full anim node desc for this layer, combining blend and content data.
	virtual bool CreateLayerAnimNodeDesc(const UE::UAF::Layering::FLayerAnimNodeCreationContext& LayerCreationContext, TInstancedStruct<UE::UAF::Layering::FUAFDefaultLayerNodeDesc>& OutAnimNodeData);
	
	// Toggles the preview state of this layer 
	void TogglePreviewVisibility();
	
	// Gets the current layer name 
	FName GetLayerName() const;
	
	// Renames this layer 
	void RenameLayer(const FName NewName);
	
	// Checks if the passed in name is a valid name for this layer
	bool IsLayerNameValid(const FName NewName) const;

	// Executes OnRenameRequestedDelegate, used to trigger edit mode on the layers name widget
	void RequestRename() const;
	
	EUAFLayerState GetLayerState() const;
	void SetLayerState(const EUAFLayerState InLayerState);

	// True if this layer should only cache its output instead of contributing it downstream.
	// Queried from the layer's blend provider.
	bool IsCacheOnly() const;

	bool IsLayerBlendProviderValid() const;
	TInstancedStruct<FUAFLayerBlendProviderBase>& GetLayerBlendProvider();
	void SetLayerBlendProvider(const TInstancedStruct<FUAFLayerBlendProviderBase>& InLayerBlendProvider);
	
	bool IsLayerContentProviderValid() const;
	TInstancedStruct<FUAFLayerContentProviderBase>& GetLayerContentProvider();
	void SetLayerContentProvider(const TInstancedStruct<FUAFLayerContentProviderBase>& InLayerContentProvider);
	
	void BroadcastModified(EAnimNextEditorDataNotifType InType, bool bNotifyLayerLayoutChanges = false) const;

	virtual void PostLoad() override;

#if WITH_EDITOR
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent) override;
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const;
#endif
	
protected:
	// True when the used content provider is allowed on this layer based on GetSupportedLayers() of the provider.
	bool VerifyValidContentProviderType(FText& OutErrorMessage) const;

	// True when the used blend provider is allowed on this layer based on GetSupportedLayers() of the provider.
	bool VerifyValidBlendProviderType(FText& OutErrorMessage) const;

	// True when LayerCachedPoseName is bound or has a non-empty constant value.
	// Signals that the content node should be wrapped with a WritePoseToCache modifier on compile.
	bool RequiresCachedPoseModifier() const;

	// True when both AdditiveLayerCachedPoseName and AdditiveCounterCachedPoseName are bound or have non-empty constants. 
	// Signals that the content node should be wrapped with a MakeAndCacheAdditive Pose modifier on compile.
	bool RequiresAdditiveCachedPoseModifier() const;

#if WITH_EDITOR
	// Provider types the details panel hides for this layer, so it only offers the same providers as the layer stack context menu.
	UFUNCTION()
	TArray<TSoftObjectPtr<UScriptStruct>> GetDisallowedContentProviderTypes() const;

	UFUNCTION()
	TArray<TSoftObjectPtr<UScriptStruct>> GetDisallowedBlendProviderTypes() const;

	// Returns all child types of ProviderBaseStruct whose GetSupportedLayers() excludes this layer.
	// The picker matches the returned types exactly (ExcludeChildStructs), so each type is checked on its own.
	TArray<TSoftObjectPtr<UScriptStruct>> GetUnsupportedProviderTypes(const UScriptStruct* ProviderBaseStruct) const;
#endif

protected:
	// The current state of the layer. 
	UPROPERTY(EditAnywhere, Category = "Layer")
	EUAFLayerState LayerState = EUAFLayerState::Enabled;

	// The name of this layer. It has to be unique within one layer stack asset.
	UPROPERTY(EditAnywhere, Category = "Layer")
	FName LayerName = NAME_None;
	
	// Snapshot of LayerName captured in PreEditChange so PostEditChangeChainProperty can roll back if the new name is invalid.
	FName PreRenameLayerName = NAME_None;

	// Used to communicate back to the layer widget when a rename has been requested
	FSimpleDelegate OnRenameRequestedDelegate;
	
	UPROPERTY(EditAnywhere, Category = "Layer", meta = (ExcludeBaseStruct, ExcludeChildStructs, GetDisallowedClasses = "GetDisallowedContentProviderTypes"))
	TInstancedStruct<FUAFLayerContentProviderBase> LayerContentProvider;

	UPROPERTY(EditAnywhere, Category = "Layer", meta = (ExcludeBaseStruct, ExcludeChildStructs, GetDisallowedClasses = "GetDisallowedBlendProviderTypes"))
	TInstancedStruct<FUAFLayerBlendProviderBase> LayerBlendProvider;
	
	// The name to store the cached output pose of this layer under 
	UPROPERTY(EditAnywhere, Category = "Layer|PoseCaching", meta = (AdvancedDisplay))
	FBindableName LayerCachedPoseName;

	// The name to store the dynamic additive cached output pose of this layer under
	UPROPERTY(EditAnywhere, Category = "Layer|PoseCaching", meta = (AdvancedDisplay))
	FBindableName AdditiveLayerCachedPoseName;

	// Whether this layer is the Source or the Base of its dynamic additive cached pose.
	UPROPERTY(EditAnywhere, Category = "Layer|PoseCaching", meta = (AdvancedDisplay))
	UE::UAF::EUAFMakeDynamicAdditivePoseRole LayerMakeDynamicAdditiveRole = UE::UAF::EUAFMakeDynamicAdditivePoseRole::Source;

	// The name of the cached pose to create a dynamic additive with this layers output.
	// When LayerMakeDynamicAdditiveRole is set to Source this will be used as the Base and vice versa.
	UPROPERTY(EditAnywhere, Category = "Layer|PoseCaching", meta = (AdvancedDisplay))
	FBindableName AdditiveCounterCachedPoseName;

	// The space the cached dynamic additive is created in.
	// Mesh and root space only affect rotations.
	// Root space follows any root rotation, including tilt (e.g. on slopes), which is not desired for every character.
	UPROPERTY(EditAnywhere, Category = "Layer|PoseCaching", meta = (AdvancedDisplay))
	UE::UAF::EUAFAdditiveSpace DynamicAdditiveSpace = UE::UAF::EUAFAdditiveSpace::Local;

	// Replaced by DynamicAdditiveSpace, PostLoad converts it.
	UPROPERTY()
	bool bCreateMeshSpaceAdditive_DEPRECATED = false;

	friend class  UE::UAF::Layering::SLayer;
	friend class  UE::UAF::Layering::SLayerName;
};

