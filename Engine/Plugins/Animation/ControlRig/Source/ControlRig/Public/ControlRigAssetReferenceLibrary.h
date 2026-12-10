// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ControlRigAssetReference.h"
#include "ControlRigAssetReferenceLibrary.generated.h"

#define UE_API CONTROLRIG_API

UCLASS(MinimalAPI)
class UControlRigAssetReferenceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	/** True if InRef carries a class or asset (either set). */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintThreadSafe, DisplayName="Is Valid Referfence"))
	static UE_API bool IsControlRigStrongReferenceValid(const FControlRigAssetStrongReference& InRef);

	/** True if InRef carries a class or asset (either set). Does not load; only checks path presence. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(DisplayName="Is Valid Reference"))
	static UE_API bool IsControlRigSoftReferenceValid(const FControlRigAssetSoftReference& InRef);

	/** Resolves a soft reference into a strong reference by blocking-loading the underlying asset. */
	UFUNCTION(BlueprintCallable, Category="Animation|ControlRig", meta=(DisplayName="Load Asset Blocking"))
	static UE_API FControlRigAssetStrongReference GetStrongReferenceFromSoftReference(const FControlRigAssetSoftReference& InRef, bool bForceLoad = true);

	/** Returns a strong reference to InAsset, which is a Control Rig Blueprint, a Control Rig class or a runtime asset. Returns an invalid reference for any other object. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig")
	static UE_API FControlRigAssetStrongReference GetStrongReferenceFromAsset(UObject* InAsset);

	/** Wraps a strong reference's loaded class or asset into a soft reference. No I/O. Registered as a BlueprintAutocast so wiring a strong-ref pin into a soft-ref input is silent. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintAutocast, CompactNodeTitle="->", Keywords="cast convert", DisplayName="To Soft Reference (Control Rig Strong Reference)"))
	static UE_API FControlRigAssetSoftReference GetSoftReferenceFromStrongReference(const FControlRigAssetStrongReference& InRef);

	/** Wraps a Control Rig class into a strong reference. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintThreadSafe, BlueprintAutocast, CompactNodeTitle="->", Keywords="cast convert", DisplayName="To Control Rig Reference (Class)"))
	static UE_API FControlRigAssetStrongReference Conv_ClassToControlRigStrongReference(TSubclassOf<UControlRig> InClass);

	/** Wraps a Blueprint Independent Control Rig asset into a strong reference. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintThreadSafe, BlueprintAutocast, CompactNodeTitle="->", Keywords="cast convert", DisplayName="To Control Rig Reference (Asset)"))
	static UE_API FControlRigAssetStrongReference Conv_RuntimeAssetToControlRigStrongReference(UControlRigRuntimeAsset* InAsset);

	/** Wraps a soft Blueprint Independent Control Rig asset into a soft reference. Does not load. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintThreadSafe, BlueprintAutocast, CompactNodeTitle="->", Keywords="cast convert", DisplayName="To Control Rig Soft Reference (Asset)"))
	static UE_API FControlRigAssetSoftReference Conv_SoftRuntimeAssetToControlRigSoftReference(TSoftObjectPtr<UControlRigRuntimeAsset> InAsset);

	/** Wraps a soft Control Rig class into a soft reference. Does not load. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintThreadSafe, BlueprintAutocast, CompactNodeTitle="->", Keywords="cast convert", DisplayName="To Control Rig Soft Reference (Class)"))
	static UE_API FControlRigAssetSoftReference Conv_SoftClassToControlRigSoftReference(TSoftClassPtr<UControlRig> InClass);

	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(DisplayName="Equal (Control Rig Soft Reference)", CompactNodeTitle="==", ScriptOperator="==", Keywords="== equal"))
	static UE_API bool EqualEqual_ControlRigAssetSoftReference(const FControlRigAssetSoftReference& A, const FControlRigAssetSoftReference& B);

	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(DisplayName="Not Equal (Control Rig Soft Reference)", CompactNodeTitle="!=", ScriptOperator="!=", Keywords="!= not equal"))
	static UE_API bool NotEqual_ControlRigAssetSoftReference(const FControlRigAssetSoftReference& A, const FControlRigAssetSoftReference& B);

	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintThreadSafe, DisplayName="Equal (Control Rig Strong Reference)", CompactNodeTitle="==", ScriptOperator="==", Keywords="== equal"))
	static UE_API bool EqualEqual_ControlRigAssetStrongReference(const FControlRigAssetStrongReference& A, const FControlRigAssetStrongReference& B);

	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintThreadSafe, DisplayName="Not Equal (Control Rig Strong Reference)", CompactNodeTitle="!=", ScriptOperator="!=", Keywords="!= not equal"))
	static UE_API bool NotEqual_ControlRigAssetStrongReference(const FControlRigAssetStrongReference& A, const FControlRigAssetStrongReference& B);

	/** Path name of whichever branch (class or asset) is populated. Empty string if neither is set. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(DisplayName="Get Path Name (Control Rig Strong Reference)"))
	static UE_API FString GetControlRigStrongReferencePathName(const FControlRigAssetStrongReference& InRef);

	/** Path name of whichever branch (class or asset) is populated. Empty string if neither is set. Does not load. */
	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(DisplayName="Get Path Name (Control Rig Soft Reference)"))
	static UE_API FString GetControlRigSoftReferencePathName(const FControlRigAssetSoftReference& InRef);

	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintAutocast, CompactNodeTitle="->", Keywords="cast convert", DisplayName="To String (Control Rig Strong Reference)"))
	static UE_API FString Conv_ControlRigStrongReferenceToString(const FControlRigAssetStrongReference& InRef);

	UFUNCTION(BlueprintPure, Category="Animation|ControlRig", meta=(BlueprintAutocast, CompactNodeTitle="->", Keywords="cast convert", DisplayName="To String (Control Rig Soft Reference)"))
	static UE_API FString Conv_ControlRigSoftReferenceToString(const FControlRigAssetSoftReference& InRef);
};

#undef UE_API
