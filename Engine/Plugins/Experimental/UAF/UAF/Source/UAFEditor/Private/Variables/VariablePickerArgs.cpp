// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/VariablePickerArgs.h"

#include "AnimNextRigVMAsset.h"
#include "AssetRegistry/AssetData.h"
#include "EditorUtils.h"
#include "Param/ParamCompatibility.h"
#include "Param/ParamUtils.h"
#include "Variables/AnimNextSoftVariableReference.h"

namespace UE::UAF::Editor
{

void FVariablePickerArgs::SetExcludedScopesFromMetadata(const FString& InExcludeScopeString, bool bInputVariableReference)
{
	ExcludedScopes.Reset();

	if (bInputVariableReference)
	{
		return;
	}

	TArray<FString> Tokens;
	InExcludeScopeString.ParseIntoArray(Tokens, TEXT(","));
	for (FString& Token : Tokens)
	{
		Token.TrimStartAndEndInline();
		if (Token == TEXT("Input"))
		{
			ExcludedScopes.AddUnique(EUAFVariableScope::Input);
		}
		else if (Token == TEXT("Internal"))
		{
			ExcludedScopes.AddUnique(EUAFVariableScope::Internal);
		}
		else if (Token == TEXT("Local"))
		{
			ExcludedScopes.AddUnique(EUAFVariableScope::Local);
		}
		else if (Token == TEXT("Output"))
		{
			ExcludedScopes.AddUnique(EUAFVariableScope::Output);
		}
	}
}

bool FVariablePickerArgs::IsScopeAllowed(EAnimNextExportedVariableFlags InFlags) const
{
	EUAFVariableScope Scope = EUAFVariableScope::Local;
	if (EnumHasAnyFlags(InFlags, EAnimNextExportedVariableFlags::Input))
	{
		Scope = EUAFVariableScope::Input;
	}
	else if (EnumHasAnyFlags(InFlags, EAnimNextExportedVariableFlags::Output))
	{
		Scope = EUAFVariableScope::Output;
	}
	else if (EnumHasAnyFlags(InFlags, EAnimNextExportedVariableFlags::Public))
	{
		Scope = EUAFVariableScope::Internal;
	}
	return !ExcludedScopes.Contains(Scope);
}

bool FVariablePickerArgs::RequiresScopeFlags() const
{
	// The Input and Output flags are only needed when those scopes are filtered differently from Internal.
	return ExcludedScopes.Contains(EUAFVariableScope::Input) != ExcludedScopes.Contains(EUAFVariableScope::Internal)
		|| RequiresOutputFlags();
}

bool FVariablePickerArgs::RequiresOutputFlags() const
{
	return ExcludedScopes.Contains(EUAFVariableScope::Output) != ExcludedScopes.Contains(EUAFVariableScope::Internal);
}

bool FVariablePickerArgs::IsTypeCompatible(const FAnimNextParamType& InType) const
{
	if (CompatibleTypes.IsEmpty())
	{
		return true;
	}
	for (const FAnimNextParamType& Type : CompatibleTypes)
	{
		const FParamCompatibility Compatibility = bIsOutputBinding
			? FParamUtils::GetCompatibility(InType, Type) : FParamUtils::GetCompatibility(Type, InType);
		if (Compatibility.IsCompatibleWithDataLoss())
		{
			return true;
		}
	}
	return false;
}

bool FVariablePickerArgs::IsPickableType(const FAnimNextParamType& InType) const
{
	return IsTypeCompatible(InType)
		&& (!OnFilterVariableType.IsBound() || OnFilterVariableType.Execute(InType) == EFilterVariableResult::Include);
}

bool FVariablePickerArgs::HasPickableStructMember(const UScriptStruct* InStruct) const
{
	return FUtils::FindCompatibleStructProperty(InStruct, [this](const FAnimNextParamType& InLeafType)
	{
		return IsPickableType(InLeafType);
	});
}

bool IsVariableOwnedByAssets(const FAnimNextSoftVariableReference& InReference, TConstArrayView<TWeakObjectPtr<const UUAFRigVMAsset>> InAssets)
{
	const FSoftObjectPath& OwnerPath = InReference.GetSoftObjectPath();
	for (const TWeakObjectPtr<const UUAFRigVMAsset>& WeakAsset : InAssets)
	{
		const UUAFRigVMAsset* Asset = WeakAsset.Get();
		if (Asset == nullptr)
		{
			continue;
		}

		if (OwnerPath == FSoftObjectPath(Asset))
		{
			return true;
		}

		for (const UScriptStruct* Struct : Asset->GetReferencedVariableStructs())
		{
			if (OwnerPath == FSoftObjectPath(Struct))
			{
				return true;
			}
		}
	}
	return false;
}

bool IsVariableOwnedByAssets(const FAnimNextSoftVariableReference& InReference, TConstArrayView<FAssetData> InAssets)
{
	TArray<TWeakObjectPtr<const UUAFRigVMAsset>> LoadedAssets;
	for (const FAssetData& AssetData : InAssets)
	{
		if (AssetData.GetSoftObjectPath() == InReference.GetSoftObjectPath())
		{
			return true;
		}
		if (const UUAFRigVMAsset* Asset = Cast<UUAFRigVMAsset>(AssetData.FastGetAsset(false)))
		{
			LoadedAssets.Add(Asset);
		}
	}
	return IsVariableOwnedByAssets(InReference, LoadedAssets);
}

}
