// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorShowObject.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/SoftObjectPath.h"

namespace UE::Editor
{
	bool ShowObject(const FSoftObjectPath& LinkedPath, FString* OutFailureReason)
	{
		auto Fail = [OutFailureReason](FString&& Reason)
		{
			if (OutFailureReason)
			{
				*OutFailureReason = MoveTemp(Reason);
			}
			return false;
		};
		if (!GEditor)
		{
			return Fail(TEXT("Editor not found."));
		}
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		// A path can name an asset that has since been renamed or moved.
		const FSoftObjectPath ObjectPath = AssetRegistry.GetRedirectedObjectPath(LinkedPath);
		const FAssetData Data = AssetRegistry.GetAssetByObjectPath(ObjectPath.GetWithoutSubPath());
		// The registry also describes loaded objects that aren't assets, such as those in the transient package.
		const UObject* LoadedAsset = Data.FastGetAsset(/*bLoad=*/false);
		if (!Data.IsValid() || (LoadedAsset && !LoadedAsset->IsAsset()))
		{
			return Fail(FString::Printf(TEXT("Asset not found at path: %s"), *ObjectPath.ToString()));
		}
		// Opening a map reloads the level without asking to save it, so a map is only revealed, as a plain asset is.
		if (ObjectPath.GetSubPathString().IsEmpty() || Data.IsInstanceOf<UWorld>())
		{
			// Syncing from FAssetData does not load the asset.
			GEditor->SyncBrowserToObject(Data);
			return true;
		}
		// Loading the asset to open its editor also lets the subobject be resolved.
		UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		UObject* Asset = Data.GetAsset();
		// Opening can be refused, for example for an asset that can't be edited, while its editor is already open.
		if (!Asset || (!AssetEditorSubsystem->OpenEditorForAsset(Asset) && !AssetEditorSubsystem->FindEditorForAsset(Asset, /*bFocusIfOpen=*/true)))
		{
			return Fail(FString::Printf(TEXT("Failed to open editor for asset: %s"), *ObjectPath.GetAssetPathString()));
		}
		const UObject* Subobject = ObjectPath.ResolveObject();
		if (!Subobject)
		{
			return Fail(FString::Printf(TEXT("Subobject not found, so only its asset is open: %s"), *ObjectPath.ToString()));
		}
		// Focuses a Blueprint graph or node, as a Find in Blueprints result does. Other assets ignore it.
		FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(Subobject);
		return true;
	}
}
