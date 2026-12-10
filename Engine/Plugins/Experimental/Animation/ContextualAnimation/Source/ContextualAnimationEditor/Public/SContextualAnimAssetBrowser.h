// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Layout/SBox.h"

struct FAssetData;

class SContextualAnimAssetBrowser : public SBox
{
public:
	
	SLATE_BEGIN_ARGS(SContextualAnimAssetBrowser) {}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs);
	virtual ~SContextualAnimAssetBrowser()= default;

private:

	TSharedPtr<SBox> AssetBrowserBox;
	void OnAssetDoubleClicked(const FAssetData& AssetData);
	bool OnShouldFilterAsset(const FAssetData& AssetData);
};
