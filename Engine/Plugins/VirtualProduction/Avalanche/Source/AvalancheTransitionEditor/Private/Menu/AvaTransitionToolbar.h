// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FAvaTransitionEditorViewModel;
class FNamePermissionList;
class SWidget;
class UToolMenu;
struct FReadOnlyAssetEditorCustomization;

class FAvaTransitionToolbar : public TSharedFromThis<FAvaTransitionToolbar>
{
public:
	explicit FAvaTransitionToolbar(FAvaTransitionEditorViewModel& InOwner);

	static FName GetTreeToolbarName()
	{
		return TEXT("AvaTransitionTreeToolbar");
	}

	void SetReadOnlyProfileName(FName InToolMenuToolbarName, FName InReadOnlyProfileName);

	void ExtendEditorToolbar(UToolMenu* InToolbarMenu);

	void ExtendTreeToolbar(UToolMenu* InToolbarMenu);

	void SetupReadOnlyCustomization(FReadOnlyAssetEditorCustomization& InReadOnlyCustomization);

	TSharedRef<SWidget> GenerateTreeToolbarWidget();

private:
	void ApplyReadOnlyPermissionList(const FNamePermissionList& InPermissionList);

	FAvaTransitionEditorViewModel& Owner;

	FName ToolMenuToolbarName;
	FName ReadOnlyProfileName;
};
