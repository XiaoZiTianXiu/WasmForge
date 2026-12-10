// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "Layers/UAFLayerBlendProviderBase.h"
#include "Layers/UAFLayerContentProviderBase.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFLayerStack_EditorData.h"

#include "UAFLayerStackEditingSubsystem.generated.h"

class UUAFLayer;
class UUAFLayerStack;

/**
 * Editor scripting for layer stacks.
 * UUAFRigVMAssetLibrary edits a layer stack's variables and functions.
 * Each layer has a content provider, which sets what it plays, such as unreal.UAFLayerAssetProvider.
 * Each layer above the base layer also has a blend provider, which sets how it combines with the layers before it, such as unreal.UAFDefaultBlendProvider.
 * Python edits both providers as struct values.
 * The getters return an unreal.InstancedStruct.
 * The setters take a provider struct or an unreal.InstancedStruct.
 *
 *     layer_stacks = unreal.get_editor_subsystem(unreal.UAFLayerStackEditingSubsystem)
 *     layer = layer_stacks.add_layer(stack, 'UpperBody', asset=anim_sequence)
 *     blend = layer_stacks.get_blend_provider(layer).get_value()
 *     blend.set_editor_property('blend_mode', unreal.UAFLayerBlendMode.ADDITIVE)
 *     layer_stacks.set_blend_provider(layer, blend)
 *
 * Provider properties are usually EditAnywhere only, so Python sets them with set_editor_property.
 * Each edit is undoable.
 * A refused edit raises RuntimeError and changes nothing.
 * Compile the layer stack with recompile_vm.
 */
UCLASS(MinimalAPI)
class UUAFLayerStackEditingSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Creates a layer stack, as the content browser's New Asset menu does.
	 * Raises RuntimeError and creates nothing when the asset exists, or when the name or the path is invalid.
	 *
	 * @param InPackagePath	The folder to create a saved layer stack in, such as /Game/Anim.
	 *						Empty for a transient layer stack that is never saved.
	 *						A transient layer stack gets a unique name made from InAssetName when InAssetName is taken.
	 * @param InAssetName	The asset's name, which must be a valid object name.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	UUAFLayerStack* CreateLayerStackAsset(const FString& InPackagePath, const FString& InAssetName);

	/**
	 * The base layer, which every layer stack has, at the bottom of the stack.
	 * It cannot be moved or removed.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	UUAFLayer* GetBaseLayer(UUAFLayerStack* InLayerStack) const;

	/**
	 * The layers above the base layer, in evaluation order.
	 * Index 0 applies on top of the base layer.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	TArray<UUAFLayer*> GetLayers(UUAFLayerStack* InLayerStack) const;

	/** The layer of the given name, the base layer included, or None. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	UUAFLayer* FindLayer(UUAFLayerStack* InLayerStack, FName InLayerName) const;

	/**
	 * Adds a layer, as the Add Layer button does.
	 *
	 * @param InLayerName		A name unique in the stack, or None for one made from the layer's index.
	 * @param InAsset			The asset the layer plays, such as an animation sequence, for an asset content provider.
	 * @param InContentProvider	What the layer plays, such as unreal.UAFMontageProvider().
	 *							Empty for an asset provider.
	 * @param InBlendProvider	How the layer blends with the layers before it.
	 *							Empty for the default blend.
	 * @param InIndex			Where to insert it among GetLayers, from 0 to the number of layers.
	 *							INDEX_NONE (-1) adds it on top.
	 */
	//~ UHT cannot parse a default for an instanced struct, so the defaults are metadata.
	//~ Python drops a default unless every later parameter also has one.
	UFUNCTION(meta = (PythonCallable, CPP_Default_InLayerName = "None", CPP_Default_InAsset = "None", CPP_Default_InContentProvider = "()",
		CPP_Default_InBlendProvider = "()", CPP_Default_InIndex = "-1"), Category = "UAF|LayerStack")
	UUAFLayer* AddLayer(UUAFLayerStack* InLayerStack, FName InLayerName, UObject* InAsset, const TInstancedStruct<FUAFLayerContentProviderBase>& InContentProvider,
		const TInstancedStruct<FUAFLayerBlendProviderBase>& InBlendProvider, int32 InIndex);

	/**
	 * Removes a layer from its stack.
	 * The base layer cannot be removed.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	bool RemoveLayer(UUAFLayerStack* InLayerStack, UUAFLayer* InLayer);

	/**
	 * Moves a layer to another index among GetLayers.
	 * The base layer cannot be moved.
	 *
	 * @return false when the layer is already at InIndex.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	bool MoveLayer(UUAFLayerStack* InLayerStack, UUAFLayer* InLayer, int32 InIndex);

	/** Which data the layer stack compiles to: anim node data, trait data, or both. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	UE::UAF::Layering::ELayerDataGenerationMode GetGenerationMode(UUAFLayerStack* InLayerStack) const;

	/**
	 * Sets which data the layer stack compiles to.
	 * Set it before giving layers their assets.
	 * As in the details panel, an asset layer keeps the data made for the mode it was set under until its asset is set again.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	void SetGenerationMode(UUAFLayerStack* InLayerStack, UE::UAF::Layering::ELayerDataGenerationMode InGenerationMode);

	/**
	 * Renames a layer.
	 * The name must be unique in its stack.
	 *
	 * @return false when the layer already has the name.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	bool RenameLayer(UUAFLayer* InLayer, FName InNewName);

	/** True for the base layer of a stack. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	bool IsBaseLayer(UUAFLayer* InLayer) const;

	/**
	 * A copy of the layer's content provider.
	 * From Python, get_value() returns it as its own type, such as unreal.UAFLayerAssetProvider.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	TInstancedStruct<FUAFLayerContentProviderBase> GetContentProvider(UUAFLayer* InLayer) const;

	/**
	 * Replaces the layer's content provider with a copy of the given one.
	 * The provider can be of any type that GetAllowedContentProviderTypes lists for the layer.
	 * An asset provider's asset must be one that SetLayerAsset takes.
	 * Give an asset provider its asset with SetLayerAsset.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	bool SetContentProvider(UUAFLayer* InLayer, const TInstancedStruct<FUAFLayerContentProviderBase>& InContentProvider);

	/**
	 * A copy of the layer's blend provider, like GetContentProvider.
	 * Empty for the base layer, which blends with nothing.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	TInstancedStruct<FUAFLayerBlendProviderBase> GetBlendProvider(UUAFLayer* InLayer) const;

	/**
	 * Replaces the layer's blend provider with a copy of the given one.
	 * The provider can be of any type that GetAllowedBlendProviderTypes lists for the layer.
	 * Every layer above the base layer needs a blend provider, and the base layer takes none.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	bool SetBlendProvider(UUAFLayer* InLayer, const TInstancedStruct<FUAFLayerBlendProviderBase>& InBlendProvider);

	/**
	 * Sets the asset that a layer with an asset content provider plays, as the layer's asset picker does.
	 * None clears it.
	 * The layer stack itself is refused, and so is a transient asset in a saved layer stack.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	bool SetLayerAsset(UUAFLayer* InLayer, UObject* InAsset);

	/** The asset a layer with an asset content provider plays, or None. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	UObject* GetLayerAsset(UUAFLayer* InLayer) const;

	/** The content provider types the layer stack's provider picker offers for the layer. */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	TArray<UScriptStruct*> GetAllowedContentProviderTypes(UUAFLayer* InLayer) const;

	/**
	 * The blend provider types the layer stack's provider picker offers for the layer.
	 * Empty for the base layer.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|LayerStack")
	TArray<UScriptStruct*> GetAllowedBlendProviderTypes(UUAFLayer* InLayer) const;
};
