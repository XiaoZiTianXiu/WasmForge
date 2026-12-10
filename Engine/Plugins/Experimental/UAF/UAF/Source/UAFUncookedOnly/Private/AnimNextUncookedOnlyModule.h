// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IAnimNextUncookedOnlyModule.h"

struct FAssetData;
struct FAssetRenameData;
class UPackage;
class UUserDefinedEnum;

namespace UE::UAF::UncookedOnly
{
	struct FUtils;
}

namespace UE::UAF::UncookedOnly
{

class FModule : public IAnimNextUncookedOnlyModule
{
private:
	// IModuleInterface interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	// IAnimNextUncookedOnlyModule interface
	virtual void RegisterVariableBindingType(FName InStructName, TSharedPtr<IVariableBindingType> InType) override;
	virtual void UnregisterVariableBindingType(FName InStructName) override;
	virtual TSharedPtr<IVariableBindingType> FindVariableBindingType(const UScriptStruct* InInstanceIdStruct) const override;
#if WITH_EDITOR
	virtual FGuid GetVariableGuidByName(const FName InName, const UObject* InObject) const override;
	virtual FName GetVariableNameByGuid(const FGuid InGuid, const UObject* InObject) const override;

	virtual void GetExternalVariablesForAsset(const UUAFRigVMAsset* InAsset, TArray<FRigVMExternalVariable>& OutVariables) const override;
	virtual bool DoesAssetVariablesRequireCompilation(const UUAFRigVMAsset* InAsset) const override;

	bool HandleAssetPreRename(TConstArrayView<FAssetRenameData> InAssets, TArrayView<bool> OutNeedsRedirector);
	void HandleAssetRenamed(const FAssetData& InAssetData, const FString& InOldObjectPath);
	void RemapObjectPathInBindingPins(const FString& InOldObjectPath, const FString& InNewObjectPath);
	void FinishMoveInUAFAssets(const TArray<FAssetRenameData>& InRenamedAssets);
#endif // WITH_EDITOR

	TMap<FName, TSharedPtr<IVariableBindingType>> VariableBindingTypes;

#if WITH_EDITOR
	FDelegateHandle AssetRenamedHandle;
	FDelegateHandle AssetPostRenameHandle;
	FDelegateHandle AdvancedCopyBeginHandle;
	FDelegateHandle AdvancedCopyCompleteHandle;
	FDelegateHandle AdvancedCopyPreSaveHandle;

	// Old -> new object paths of every asset moved by the current rename batch.
	TArray<TPair<FString, FString>> MovedObjectPaths;

	// Old path-derived type tokens (EUserDefinedEnum_<Name>_<path hash>) of the user-defined enums moved by the
	// current rename batch, collected per rename and consumed once the whole batch is done.
	TArray<TPair<TWeakObjectPtr<const UUserDefinedEnum>, FString>> MovedEnumOldTokens;

	// Packages whose path text was rewritten per rename during the current rename batch. Saved when the batch finishes.
	TSet<TWeakObjectPtr<UPackage>> PackagesChangedByRename;
#endif // WITH_EDITOR

	friend struct FUtils;
};

}
