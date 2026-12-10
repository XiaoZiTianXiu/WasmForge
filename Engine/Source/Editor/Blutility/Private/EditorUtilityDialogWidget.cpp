// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorUtilityDialogWidget.h"
#include "SEditorUtilityDialog.h"

void UEditorUtilityDialogWidget::CloseDialog(EAppReturnType::Type Result)
{
	if (TSharedPtr<SEditorUtilityDialog> Dialog = OwningDialog.Pin())
	{
		Dialog->CloseWithResult(Result);
	}
}

void UEditorUtilityDialogWidget::SetOwningDialog(TSharedPtr<SEditorUtilityDialog> InDialog)
{
	OwningDialog = InDialog;
}
