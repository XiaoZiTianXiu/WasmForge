// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_StreamerVideoInput.h"

#include "PixelStreamingStreamerVideoInput.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_StreamerVideoInput"

FText UAssetDefinition_StreamerVideoInput::GetAssetDisplayName() const
{
	return LOCTEXT("StreamerVideoInput_AssetName", "Streamer Video Input Actions");
}

TSoftClassPtr<UObject> UAssetDefinition_StreamerVideoInput::GetAssetClass() const
{
	return UPixelStreamingStreamerVideoInput::StaticClass();
}

FLinearColor UAssetDefinition_StreamerVideoInput::GetAssetColor() const
{
	return FColor(192,64,64);
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_StreamerVideoInput::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] = { FAssetCategoryPath(EAssetCategoryPaths::Misc, LOCTEXT("StreamerVideoInput_CategorySection", "Pixel Streaming"), ECategoryMenuType::Section) };
	return Categories;
}

#undef LOCTEXT_NAMESPACE
