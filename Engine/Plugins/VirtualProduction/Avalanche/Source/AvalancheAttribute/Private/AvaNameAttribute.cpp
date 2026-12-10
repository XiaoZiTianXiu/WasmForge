// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaNameAttribute.h"

#define LOCTEXT_NAMESPACE "AvaNameAttribute"

FText UAvaNameAttribute::GetDisplayName() const
{
	return FText::Format(LOCTEXT("DisplayName", "Name: {0}"), FText::FromName(Name));
}

void UAvaNameAttribute::SetName(FName InName)
{
	Name = InName;
}

#undef LOCTEXT_NAMESPACE
