// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FAvaRundownEditor;
class FUICommandList;
class SWidget;
class UAvaRundownPageContext;
class UToolMenu;
struct FAvaRundownPageListReference;

class FAvaRundownPageContextMenu : public TSharedFromThis<FAvaRundownPageContextMenu>
{
public:
	TSharedRef<SWidget> GeneratePageContextMenuWidget(const TWeakPtr<FAvaRundownEditor>& InRundownEditorWeak, const FAvaRundownPageListReference& InPageListReference, const TSharedPtr<FUICommandList>& InCommandList);

private:
	void PopulatePageContextMenu(UToolMenu& InMenu, UAvaRundownPageContext& InContext);
};
