// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FAvaLevelEditor;
class FUICommandList;
class IAvaEditor;
class SBorder;
class SWidget;
class UToolMenu;

/** Responsible for manipulating the Level Editor toolbar for the Motion Design Editor */
class FAvaLevelEditorToolbar : public TSharedFromThis<FAvaLevelEditorToolbar>
{
public:
	FAvaLevelEditorToolbar();

	~FAvaLevelEditorToolbar();

	void Construct(const TSharedRef<FAvaLevelEditor>& InLevelEditor);

	void Destroy();

private:
	void BindLevelEditorToolbarCommands(const TSharedRef<FAvaLevelEditor>& InLevelEditor);

	void ExtendLevelEditorToolbar(const TSharedRef<IAvaEditor>& InLevelEditor);

	TWeakPtr<FAvaLevelEditor> LevelEditorWeak;

	TSharedRef<FUICommandList> CommandList;
};
