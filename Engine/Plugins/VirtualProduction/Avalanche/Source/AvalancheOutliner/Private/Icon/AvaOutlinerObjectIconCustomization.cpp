// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Icon/AvaOutlinerObjectIconCustomization.h"
#include "Item/AvaOutlinerObject.h"
#include "Textures/SlateIcon.h"
#include "UObject/Class.h"

FAvaOutlinerObjectIconCustomization::FAvaOutlinerObjectIconCustomization(const UClass* InSupportedClass)
{
	SupportedClassName = FName(TEXT(""));

	if (IsValid(InSupportedClass))
	{
		SupportedClassName = InSupportedClass->GetFName();
	}
}

void FAvaOutlinerObjectIconCustomization::SetOverriddenIcon(const FOnGetOverriddenObjectIcon& InOverriddenIcon)
{
	OnGetOverriddenIcon = InOverriddenIcon;
}

FName FAvaOutlinerObjectIconCustomization::GetOutlinerItemIdentifier() const
{
	return SupportedClassName;
}

bool FAvaOutlinerObjectIconCustomization::HasOverrideIcon(TSharedPtr<const FAvaOutlinerItem> InOutlinerItem) const
{
	if (const FAvaOutlinerObject* ObjectItem = InOutlinerItem->CastTo<FAvaOutlinerObject>())
	{
		if (const UObject* Object = ObjectItem->GetObject())
		{
			if (const UObject* ObjectClass = Object->GetClass())
			{
				return ObjectClass->GetFName() == SupportedClassName;
			}
		}
	}

	return false;
}

FSlateIcon FAvaOutlinerObjectIconCustomization::GetOverrideIcon(TSharedPtr<const FAvaOutlinerItem> InOutlinerItem) const
{
	if (HasOverrideIcon(InOutlinerItem) && OnGetOverriddenIcon.IsBound())
	{
		return OnGetOverriddenIcon.Execute(InOutlinerItem);
	}

	return FSlateIcon();
}
