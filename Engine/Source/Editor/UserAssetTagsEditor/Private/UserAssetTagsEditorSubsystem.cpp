// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UserAssetTagsEditorSubsystem.h"

#include "UserAssetTagEditorUtilities.h"
#include "UObject/Package.h"

TArray<FName> UUserAssetTagsEditorSubsystem::GetUserAssetTags(const UObject* Asset) const
{
	if (Asset == nullptr)
	{
		return {};
	}
	return UE::UserAssetTags::GetUserAssetTagsForObject(Asset, /*bWithPrefix*/ false);
}

bool UUserAssetTagsEditorSubsystem::HasUserAssetTag(const UObject* Asset, FName Tag) const
{
	if (Asset == nullptr || Tag.IsNone())
	{
		return false;
	}
	return UE::UserAssetTags::HasUserAssetTag(const_cast<UObject*>(Asset), Tag);
}

void UUserAssetTagsEditorSubsystem::AddUserAssetTag(UObject* Asset, FName Tag)
{
	if (Asset == nullptr || Tag.IsNone())
	{
		return;
	}
	
	if (!HasUserAssetTag(Asset, Tag))
	{
		Asset->GetPackage()->Modify();
		
		UE::UserAssetTags::AddUserAssetTag(Asset, Tag);
	}
}

bool UUserAssetTagsEditorSubsystem::RemoveUserAssetTag(UObject* Asset, FName Tag)
{
	if (Asset == nullptr || Tag.IsNone())
	{
		return false;
	}
	
	if (HasUserAssetTag(Asset, Tag))
	{
		Asset->GetPackage()->Modify();
		
		return UE::UserAssetTags::RemoveUserAssetTag(Asset, Tag);
	}

	return false;
}
