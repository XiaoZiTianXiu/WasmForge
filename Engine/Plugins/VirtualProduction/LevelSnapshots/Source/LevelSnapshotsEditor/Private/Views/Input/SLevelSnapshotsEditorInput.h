// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FLevelSnapshotsEditorInput;
class ULevelSnapshotsEditorData;
class UWorld;
class SLevelSnapshotsEditorBrowser;
class SLevelSnapshotsEditorContextPicker;
class SVerticalBox;

struct FSnapshotEditorViewData;

class SLevelSnapshotsEditorInput : public SCompoundWidget
{
public:

	~SLevelSnapshotsEditorInput();
	
	SLATE_BEGIN_ARGS(SLevelSnapshotsEditorInput)
	{}

	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, ULevelSnapshotsEditorData* InEditorData);

	void OpenLevelSnapshotsDialogWithAssetSelected(const FAssetData& InAssetData) const;

private:
	
	void OverrideWorld(FSoftObjectPath InNewContextPath);

	FDelegateHandle OnMapOpenedDelegateHandle;
	TWeakObjectPtr<ULevelSnapshotsEditorData> EditorData;

	TSharedPtr<SVerticalBox> EditorInputOuterVerticalBox;
	TSharedPtr<SLevelSnapshotsEditorContextPicker> EditorContextPickerPtr;
	TSharedPtr<SLevelSnapshotsEditorBrowser> EditorBrowserWidgetPtr;

};