// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExampleCharacterFXEditor.h"
#include "ExampleCharacterFXEditorToolkit.h"

TSharedPtr<FBaseAssetToolkit> UExampleCharacterFXEditor::CreateToolkit()
{
	TSharedPtr<FExampleCharacterFXEditorToolkit> Toolkit = MakeShared<FExampleCharacterFXEditorToolkit>(this);
	return Toolkit;
}
