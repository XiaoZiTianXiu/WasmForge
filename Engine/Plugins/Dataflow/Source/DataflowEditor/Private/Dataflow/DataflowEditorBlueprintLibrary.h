// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Engine/EngineTypes.h"
#include "Dataflow/DataflowObject.h"

#include "DataflowEditorBlueprintLibrary.generated.h"

UCLASS(MinimalAPI)
class UDataflowEditorBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	* Add a specific node , return the node name
	*/
	UFUNCTION(BlueprintCallable, Category = "DataflowEditor", meta = (Keywords = "Dataflow Editor Graph Node"))
	static DATAFLOWEDITOR_API FName AddDataflowNode(UDataflow* Dataflow, FName NodeTypeName, FName BaseName, FVector2D Location);

	/**
	* Connect the output oif a node to the input of another 
	*/
	UFUNCTION(BlueprintCallable, Category = "DataflowEditor", meta = (Keywords = "Dataflow Editor Graph Node"))
	static DATAFLOWEDITOR_API bool ConnectDataflowNodes(UDataflow* Dataflow, FName FromNodeName, FName OutputName, FName ToNodeName, FName InputName);

	UFUNCTION(BlueprintCallable, Category = "DataflowEditor", meta = (Keywords = "Dataflow Editor Graph Node"))
	static DATAFLOWEDITOR_API bool AddDataflowFromClipboardContent(UDataflow* Dataflow, const FString& ClipboardContent, FVector2D Location);

	UFUNCTION(BlueprintCallable, Category = "DataflowEditor", meta = (Keywords = "Dataflow Editor Graph Node"))
	static DATAFLOWEDITOR_API bool SetDataflowNodeProperty(UDataflow* Dataflow, FName NodeName, FName PropertyName, FString Propertyvalue);

	/** 
	* Set a specific dataflow graph onto a specific asset from an existing template
	* The template is duplicated and embedded into the asset
	* Only compatible assets can be used
	* This will replace any existing asset set as well 
	* Returns true if the dataflow graph was properly set 
	*/
	UFUNCTION(BlueprintCallable, Category = "DataflowEditor", meta = (Keywords = "Dataflow Editor Asset"))
	static DATAFLOWEDITOR_API bool SetDataflowFromTemplate(UDataflow* DataflowTemplate, UObject* Asset);

	/**
	* Create a new asset derived from an existing Dataflow-driven asset.
	* The source asset must be the reference asset of its attached Dataflow (mirrors the
	* "Create a derived asset..." content-browser action). The derived asset shares the
	* same Dataflow graph but is not the reference asset, so its graph is read-only and
	* only variable overrides are editable.
	*
	* @param SourceAsset             Existing asset whose attached Dataflow.ReferenceAsset points at itself.
	* @param DestinationPackagePath  Long package name for the new asset (e.g. "/Game/Foo/MyDerivedAsset").
	* @return The newly created asset, or nullptr on failure.
	*/
	UFUNCTION(BlueprintCallable, Category = "DataflowEditor", meta = (Keywords = "Dataflow Editor Derived Asset"))
	static DATAFLOWEDITOR_API UObject* CreateDataflowDerivedAsset(UObject* SourceAsset, const FString& DestinationPackagePath);

	/**
	* Promote an existing asset to be the reference asset of the Dataflow currently assigned to it.
	* The asset gains the ability to edit the shared Dataflow graph; other assets that share the
	* same Dataflow become derived (variables-only overrides).
	*
	* @param Asset  Asset that already has a Dataflow assigned via IDataflowInstanceInterface.
	* @return true if the reference was assigned (or was already this asset); false if no Dataflow is assigned.
	*/
	UFUNCTION(BlueprintCallable, Category = "DataflowEditor", meta = (Keywords = "Dataflow Editor Reference Asset"))
	static DATAFLOWEDITOR_API bool SetAsDataflowReferenceAsset(UObject* Asset);
};
