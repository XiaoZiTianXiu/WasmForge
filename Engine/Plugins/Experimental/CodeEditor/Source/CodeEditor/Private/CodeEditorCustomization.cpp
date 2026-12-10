// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodeEditorCustomization.h"

UCodeEditorCustomization::UCodeEditorCustomization(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

const FCodeEditorControlCustomization& UCodeEditorCustomization::GetControl(const FName& ControlCustomizationName)
{
	static FCodeEditorControlCustomization Default;

	return Default;
}

const FCodeEditorTextCustomization& UCodeEditorCustomization::GetText(const FName& TextCustomizationName)
{
	static FCodeEditorTextCustomization Default;

	return Default;
}
