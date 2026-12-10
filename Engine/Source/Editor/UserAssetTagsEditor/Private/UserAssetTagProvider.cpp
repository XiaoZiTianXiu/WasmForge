// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UserAssetTagProvider.h"

FText UUserAssetTagProvider::GetDisplayNameText(const UUserAssetTagEditorContext* Context) const
{
	return GetClass()->GetDisplayNameText();
}

FText UUserAssetTagProvider::GetToolTipText(const UUserAssetTagEditorContext* Context) const
{
	return GetClass()->GetToolTipText();
}
