// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "UserAssetTagEditorMenuContexts.generated.h"

UCLASS(MinimalAPI)
class UUserAssetTagEditorContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<class SUserAssetTagsEditor> UserAssetTagsEditor;
};

UCLASS(MinimalAPI)
class UTaggedAssetBrowserMenuContext : public UObject
{
	GENERATED_BODY()

public:
	TWeakPtr<class STaggedAssetBrowser> TaggedAssetBrowser;
};