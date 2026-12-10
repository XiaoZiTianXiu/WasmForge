// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ContentBrowserDelegates.h"
#include "Widgets/SCompoundWidget.h"

struct FWorkspaceOutlinerItemExport;
class UWorkspace;
class UWorkSpaceAssetUserData;

namespace UE::Workspace
{
class SWorkspaceOutliner;
class IWorkspaceEditor;
class FWorkspaceOutlinerMode;

class SWorkspaceView : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SWorkspaceView) {}
		SLATE_ATTRIBUTE(bool, CanSaveAll)
		SLATE_EVENT(FOnClicked, OnSaveAll)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UWorkspace* InWorkspace, TSharedRef<UE::Workspace::IWorkspaceEditor> InWorkspaceEditor);

	void SelectObject(const UObject* InObject) const;
	void SelectExport(const FWorkspaceOutlinerItemExport& InExport) const;
	// Tries to lookup the FWorkspaceOutlinerItemExport path within the outliner, and copies over its TInstancedStruct<FWorkspaceOutlinerItemData> value
	void GetWorkspaceExportData(FWorkspaceOutlinerItemExport& InOutPartialExport) const;
	void GetHierarchyAssetData(TArray<FAssetData>& OutAssetData) const;
	
private:
	UWorkspace* Workspace = nullptr;
	FWorkspaceOutlinerMode* OutlinerMode = nullptr;
	TSharedPtr<SWorkspaceOutliner> SceneWorkspaceOutliner;
};

};