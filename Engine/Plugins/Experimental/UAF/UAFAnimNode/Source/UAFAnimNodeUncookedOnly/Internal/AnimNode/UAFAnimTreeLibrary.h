// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "UAFAnimTreeLibrary.generated.h"

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

class UUAFAnimTreeController;
namespace UE::UAF { class UUAFAnimTree; }

/**
 * Python editor API hoisted onto anim tree assets, alongside UUAFRigVMAssetLibrary's variables and functions.
 */
UCLASS()
class UUAFAnimTreeLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** The controller that edits an anim tree's graph: nodes, links, properties, positions and layout. */
	UFUNCTION(meta = (PythonCallable, ScriptMethod), Category = "UAF|AnimTree")
	static UE_API UUAFAnimTreeController* GetAnimTreeController(UE::UAF::UUAFAnimTree* InAnimTree);

	/**
	 * Creates an anim tree, as the content browser's New Asset menu does. UAFRigVMAssetLibrary.create_asset creates any UAF
	 * asset the same way.
	 *
	 * @param InPackagePath	The folder to create a saved anim tree in, such as /Game/Anim. Empty for a transient anim tree
	 *						that is never saved, which gets a unique name made from InAssetName if InAssetName is taken.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "UAF|AnimTree")
	static UE_API UE::UAF::UUAFAnimTree* CreateAnimTreeAsset(const FString& InPackagePath, const FString& InAssetName);
};

#undef UE_API
