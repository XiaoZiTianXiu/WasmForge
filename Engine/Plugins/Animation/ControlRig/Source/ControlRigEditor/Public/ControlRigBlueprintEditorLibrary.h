// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 *
 * This thumbnail renderer displays a given Control Rig
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "ControlRigBlueprintLegacy.h"
#include "RigVMEditorBlueprintLibrary.h"
#include "ControlRigBlueprintEditorLibrary.generated.h"

#define UE_API CONTROLRIGEDITOR_API

UENUM(BlueprintType)
enum class ECastToControlRigBlueprintCases : uint8
{
	CastSucceeded,
	CastFailed
};

UCLASS(MinimalAPI, BlueprintType, meta=(ScriptName="ControlRigBlueprintLibrary"))
class UControlRigBlueprintEditorLibrary : public URigVMEditorBlueprintLibrary
{
	GENERATED_BODY()

public:

	UE_DEPRECATED(5.9, "Use CastToControlRigAsset instead.")
	UFUNCTION(BlueprintCallable, Category = "Control Rig Blueprint", Meta = (ExpandEnumAsExecs = "Branches", DeprecatedFunction, DeprecationMessage = "Use CastToControlRigAsset, which also accepts Blueprint Independent Control Rigs."))
	static UE_API void CastToControlRigBlueprint(
		UObject* Object,
		ECastToControlRigBlueprintCases& Branches,
		UControlRigBlueprint*& AsControlRigBlueprint);

	/**
	 * Succeeds for any Control Rig asset: a Control Rig Blueprint or its generated class, or a Blueprint Independent Control Rig.
	 * AsControlRigAsset is the asset's editor object, which the other functions in this library accept.
	 */
	UFUNCTION(BlueprintCallable, Category = "Control Rig Blueprint", Meta = (ExpandEnumAsExecs = "Branches"))
	static UE_API void CastToControlRigAsset(
		UObject* Object,
		ECastToControlRigBlueprintCases& Branches,
		UObject*& AsControlRigAsset);

	/*
	 * The functions taking InRigBlueprint accept any Control Rig asset: a Control Rig Blueprint or its generated class,
	 * or a Blueprint Independent Control Rig (runtime or editor asset).
	 */

	UFUNCTION(BlueprintCallable, Category = "Control Rig Blueprint")
	static UE_API void SetPreviewMesh(UObject* InRigBlueprint, USkeletalMesh* PreviewMesh, bool bMarkAsDirty = true);

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint")
	static UE_API USkeletalMesh* GetPreviewMesh(UObject* InRigBlueprint);

	UFUNCTION(BlueprintCallable, Category = "Control Rig Blueprint")
	static UE_API void RequestControlRigInit(UObject* InRigBlueprint);

	UE_DEPRECATED(5.9, "Use GetCurrentlyOpenRigAssets instead.")
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint", meta = (DeprecatedFunction, DeprecationMessage = "Use GetCurrentlyOpenRigAssets, which also returns Blueprint Independent Control Rigs."))
	static UE_API TArray<UControlRigBlueprint*> GetCurrentlyOpenRigBlueprints();

	/** Returns the Control Rig assets open in an editor, Blueprint and Blueprint Independent alike. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint")
	static UE_API TArray<UObject*> GetCurrentlyOpenRigAssets();

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint")
	static UE_API TArray<UStruct*> GetAvailableRigUnits();

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint")
	static UE_API URigHierarchy* GetHierarchy(UObject* InRigBlueprint);

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint")
	static UE_API URigHierarchyController* GetHierarchyController(UObject* InRigBlueprint);

	UFUNCTION(BlueprintCallable, BlueprintCallable, Category = "Control Rig Blueprint")
	static UE_API void SetupAllEditorMenus();

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint")
	static UE_API TArray<FRigModuleDescription> GetAvailableRigModules();
	
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Control Rig Blueprint")
	static UE_API UControlRigRuntimeAsset* CreateControlRigAssetFromBlueprint(UControlRigBlueprint* InRigBlueprint);
};

#undef UE_API
