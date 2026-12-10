// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataAssetToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/DataAsset.h"
#include "Factories/DataAssetFactory.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ToolsetRegistry/AssetHelpers.h"

UDataAsset* UDataAssetToolset::Create(const FString& FolderPath, const FString& AssetName, UClass* AssetType)
{
	if (!AssetType || !AssetType->IsChildOf(UDataAsset::StaticClass()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%s cannot be stored in a DataAsset."),
			AssetType ? *AssetType->GetName() : TEXT("null")));
		return nullptr;
	}
	UDataAssetFactory* Factory = NewObject<UDataAssetFactory>();
	return Cast<UDataAsset>(UE::ToolsetRegistry::CreateAsset(FolderPath, AssetName, AssetType, Factory));
}

FString UDataAssetToolset::Diff(const FString& OldAssetPath, const FString& NewAssetPath)
{
	return UE::ToolsetRegistry::DiffAssets<UDataAsset>(
		OldAssetPath, NewAssetPath, &UDataAssetToolset::Canonicalize);
}

bool UDataAssetToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

TSharedPtr<FJsonValue> UDataAssetToolset::Canonicalize(UDataAsset* Asset)
{
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("class"), Asset->GetClass()->GetPathName());
	Root->SetField(TEXT("properties"),
		MakeShared<FJsonValueObject>(UE::ToolsetRegistry::CanonicalProperties(Asset)));
	return MakeShared<FJsonValueObject>(Root);
}
