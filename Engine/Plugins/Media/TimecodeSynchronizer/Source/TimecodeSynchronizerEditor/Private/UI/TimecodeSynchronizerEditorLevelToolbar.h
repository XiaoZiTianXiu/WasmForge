// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/WeakObjectPtr.h"

class UTimecodeSynchronizer;

struct FAssetData;
class FExtender;
class FMenuBuilder;
class FToolBarBuilder;
class SWidget;

//////////////////////////////////////////////////////////////////////////
// FTimecodeSynchronizerEditorLevelToolbar
PRAGMA_DISABLE_DEPRECATION_WARNINGS
class FTimecodeSynchronizerEditorLevelToolbar
{
public:
	FTimecodeSynchronizerEditorLevelToolbar();
	~FTimecodeSynchronizerEditorLevelToolbar();

private:
	void ExtendLevelEditorToolbar();
	void FillToolbar(FToolBarBuilder& ToolbarBuilder);

	void AddObjectSubMenu(FMenuBuilder& MenuBuilder);
	TSharedRef<SWidget> GenerateMenuContent();
	void OpenCurrentTimecodeSynchronizer();
	void CreateNewTimecodeSynchronizer();
	void NewTimecodeSynchronizerSelected(const FAssetData& AssetData);


private:
	TSharedPtr<FExtender> LevelToolbarExtender;
	TWeakObjectPtr<UTimecodeSynchronizer> CurrentTimecodeSynchronizer;
};
PRAGMA_ENABLE_DEPRECATION_WARNINGS
