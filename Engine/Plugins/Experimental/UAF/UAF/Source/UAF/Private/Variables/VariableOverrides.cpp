// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariableOverrides.h"

#include "AnimNextRigVMAsset.h"
#include "RigVMRuntimeAsset.h"

namespace UE::UAF
{

FVariableOverrides::FVariableOverrides(const UUAFRigVMAsset* InAsset, TArray<FOverride>&& InOverrides)
	: Overrides(MoveTemp(InOverrides))
{
	check(InAsset);

	AssetOrStructData.Set<FAssetType>(InAsset);
}

FVariableOverrides::FVariableOverrides(const UScriptStruct* InStruct, TArray<FOverride>&& InOverrides)
	: Overrides(MoveTemp(InOverrides))
{
	AssetOrStructData.Set<FStructType>(InStruct);

}

FVariableOverrides::FVariableOverrides(const IRigVMRuntimeAssetInterface* InRigVMAsset, TArray<FOverride>&& InOverrides)
	:Overrides(MoveTemp(InOverrides))
{
	check(InRigVMAsset);
	TScriptInterface<const IRigVMRuntimeAssetInterface> Interface = Cast<const UObject>(InRigVMAsset);
	check(Interface != nullptr);
	AssetOrStructData.Set<FRigVMAssetType>(Interface);
}

bool FVariableOverrides::IsOverrideFor(const UObject* InAsset) const
{
	if (const UUAFRigVMAsset* InUAFAsset = Cast<UUAFRigVMAsset>(InAsset))
	{
		const TObjectPtr<const UUAFRigVMAsset>* UAFAssetPtr = AssetOrStructData.TryGet<FAssetType>();
		return UAFAssetPtr && *UAFAssetPtr == InUAFAsset;
	}
	else if (const UScriptStruct* InStruct = Cast<UScriptStruct>(InAsset))
	{
		const TObjectPtr<const UScriptStruct>* StructDataPtr = AssetOrStructData.TryGet<FStructType>();
		return StructDataPtr && *StructDataPtr == InStruct;
	}
	else if (const IRigVMRuntimeAssetInterface* InRigVMAsset = Cast<IRigVMRuntimeAssetInterface>(InAsset))
	{
		const FRigVMAssetType* RigVMAssetPtr = AssetOrStructData.TryGet<FRigVMAssetType>();
		return RigVMAssetPtr && *RigVMAssetPtr == InRigVMAsset;
	}

	return false;
}

} // namespace UE::UAF
