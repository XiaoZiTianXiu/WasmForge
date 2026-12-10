// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IKRigAssetReferenceFilter.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "IKRigAssetVisibility.h"
#include "Internationalization/Text.h"
#include "Misc/PackageName.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"

namespace UE::IKRigEditor::Private
{
	// The editor makes filters on the game thread only. True, after setting OutRefusal, when called on another thread while a filter is bound
	// (the reference cannot be checked there, so it is refused rather than let through unchecked).
	static bool RefuseOffGameThread(const FString& InReferencedAssetName, FString& OutRefusal)
	{
		if (IsInGameThread() || !GEditor || !GEditor->OnMakeAssetReferenceFilter().IsBound())
		{
			return false;
		}

		OutRefusal = FString::Printf(TEXT("%s was not assigned: this function must be called on the game thread, because the editor's asset reference filter can only be asked there."),
			*InReferencedAssetName);
		return true;
	}

	// The filter's verdict on InReferencedAsset, which must be valid, named InReferencedAssetName in the refusal.
	static bool PassesFilter(
		const UObject* InReferencingAsset,
		const FAssetData& InReferencedAsset,
		const FString& InReferencedAssetName,
		const EAssetReferenceFilterProperties InProperties,
		FString& OutRefusal)
	{
		// the same context the editor's property pickers build: the asset being edited is the referencing asset, with the property's flags
		FAssetReferenceFilterContext Context;
		Context.AddReferencingAsset(InReferencingAsset, FAssetData::ECreationFlags::None, InProperties);
		const TSharedPtr<IAssetReferenceFilter> Filter = GEditor->MakeAssetReferenceFilter(Context);
		if (!Filter.IsValid())
		{
			return true;
		}

		FText FailureReason;
		if (Filter->PassesFilter(InReferencedAsset, &FailureReason))
		{
			return true;
		}

		OutRefusal = FString::Printf(TEXT("%s cannot be referenced by %s: %s"),
			*InReferencedAssetName,
			*InReferencingAsset->GetName(),
			FailureReason.IsEmpty() ? TEXT("the asset reference filter does not allow it.") : *FailureReason.ToString());
		return false;
	}

	bool PassesAssetReferenceFilter(const UObject* InReferencingAsset, const FAssetData& InReferencedAsset, const EAssetReferenceFilterProperties InProperties, FString& OutRefusal)
	{
		OutRefusal.Reset();
		if (!InReferencedAsset.IsValid() || !InReferencingAsset || !GEditor)
		{
			return true;
		}

		const FString ReferencedAssetName = InReferencedAsset.GetObjectPathString();
		if (RefuseOffGameThread(ReferencedAssetName, OutRefusal))
		{
			return false;
		}
		return PassesFilter(InReferencingAsset, InReferencedAsset, ReferencedAssetName, InProperties, OutRefusal);
	}

	bool PassesAssetReferenceFilter(const UObject* InReferencingAsset, const UObject* InReferencedAsset, const EAssetReferenceFilterProperties InProperties, FString& OutRefusal)
	{
		OutRefusal.Reset();
		if (!InReferencedAsset || !InReferencingAsset || !GEditor)
		{
			return true;
		}

		const FString ReferencedAssetName = InReferencedAsset->GetPathName();
		if (RefuseOffGameThread(ReferencedAssetName, OutRefusal))
		{
			return false;
		}
		return PassesFilter(InReferencingAsset, FAssetData(InReferencedAsset), ReferencedAssetName, InProperties, OutRefusal);
	}

	bool PassesAssetReferenceFilter(const UObject* InReferencingAsset, const FSoftObjectPath& InReferencedAsset, const EAssetReferenceFilterProperties InProperties, FString& OutRefusal)
	{
		OutRefusal.Reset();
		if (InReferencedAsset.IsNull() || !InReferencingAsset || !GEditor)
		{
			return true;
		}

		const FString ReferencedAssetName = InReferencedAsset.ToString();
		if (RefuseOffGameThread(ReferencedAssetName, OutRefusal))
		{
			return false;
		}

		// a loaded asset is judged as it is, as the pickers do
		if (const UObject* LoadedAsset = InReferencedAsset.ResolveObject())
		{
			return PassesFilter(InReferencingAsset, FAssetData(LoadedAsset), ReferencedAssetName, InProperties, OutRefusal);
		}

		// otherwise by what the asset registry knows of it, without loading it
		const FSoftObjectPath AssetPath = InReferencedAsset.GetWithoutSubPath();
		if (const IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			const FAssetData RegisteredAsset = AssetRegistry->GetAssetByObjectPath(AssetPath, /*bIncludeOnlyOnDiskAssets*/ true);
			if (RegisteredAsset.IsValid())
			{
				return PassesFilter(InReferencingAsset, RegisteredAsset, ReferencedAssetName, InProperties, OutRefusal);
			}
		}

		// and with no asset there, by its path
		const FName PackageName = AssetPath.GetLongPackageFName();
		const FName PackagePath(*FPackageName::GetLongPackagePath(PackageName.ToString()));
		const FName AssetName = AssetPath.GetAssetFName().IsNone() ? FName(*FPackageName::GetShortName(PackageName)) : AssetPath.GetAssetFName();
		return PassesFilter(InReferencingAsset, FAssetData(PackageName, PackagePath, AssetName, FTopLevelAssetPath()), ReferencedAssetName, InProperties, OutRefusal);
	}

	EAssetReferenceFilterProperties GetAssetReferenceFilterProperties(TConstArrayView<const FProperty*> InPropertyChain)
	{
		EAssetReferenceFilterProperties Properties = EAssetReferenceFilterProperties::None;
		if (!InPropertyChain.IsEmpty() && CastField<FSoftObjectProperty>(InPropertyChain.Last()))
		{
			Properties |= EAssetReferenceFilterProperties::Soft;
		}
		for (const FProperty* Property : InPropertyChain)
		{
			if (Property && Property->IsEditorOnlyProperty())
			{
				Properties |= EAssetReferenceFilterProperties::EditorOnly;
				break;
			}
		}
		return Properties;
	}

	bool PassesOpAssetReferenceCheck(const UObject* InReferencingAsset, const FSoftObjectPath& InReferencedAsset, TConstArrayView<const FProperty*> InPropertyChain, FString& OutRefusal)
	{
		// an asset in a folder a script may not see is refused before the filter is asked about it; the visibility check uses the editor's asset
		// tools, so off the game thread the reference is refused unchecked, as the filter refuses it
		if (!InReferencedAsset.IsNull() && InReferencingAsset && GEditor && RefuseOffGameThread(InReferencedAsset.ToString(), OutRefusal))
		{
			return false;
		}
		if (!IsAssetVisible(InReferencedAsset))
		{
			OutRefusal = GetHiddenAssetsReason({ InReferencedAsset.ToString() });
			return false;
		}
		return PassesAssetReferenceFilter(InReferencingAsset, InReferencedAsset, GetAssetReferenceFilterProperties(InPropertyChain), OutRefusal);
	}
}
