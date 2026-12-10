// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositePassBaseCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Layers/CompositeLayerBase.h"
#include "Passes/CompositePassBase.h"

#define LOCTEXT_NAMESPACE "FCompositePassBaseCustomization"

TSharedRef<IDetailCustomization> FCompositePassBaseCustomization::MakeInstance()
{
	return MakeShared<FCompositePassBaseCustomization>();
}

void FCompositePassBaseCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	// Rename "Composite" category to the pass class display name (e.g. "Blur", "Color Grading")
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailLayout.GetObjectsBeingCustomized(Objects);

	// Layers derive from UCompositePassBase, and the property editor runs every customization registered
	// along the class hierarchy, so this customization also runs when a layer is shown in a details view
	// that registered it on UCompositePassBase. Layer customizations own their layout (and may have already
	// moved bIsEnabled out of the default layout), so do nothing for layers.
	for (const TWeakObjectPtr<UObject>& Object : Objects)
	{
		if (Object.IsValid() && Object->IsA<UCompositeLayerBase>())
		{
			return;
		}
	}

	if (Objects.Num() > 0)
	{
		if (TStrongObjectPtr<UObject> PinnedObject = Objects[0].Pin())
		{
			DetailLayout.EditCategory("Composite", PinnedObject->GetClass()->GetDisplayNameText());
		}
	}

	CustomizeIsEnabledProperty(DetailLayout);
}

void FCompositePassBaseCustomization::CustomizeIsEnabledProperty(IDetailLayoutBuilder& DetailLayout, bool bInPlace)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailLayout.GetObjectsBeingCustomized(Objects);

	// Rename the bIsEnabled property to specify the type of pass being enabled/disabled. If multiple passes are displayed at once, show "Enable All Passes"
	FText ObjectTypeName = FText::GetEmpty();
	if (Objects.Num() == 1)
	{
		if (TStrongObjectPtr<UObject> PinnedObject = Objects[0].Pin())
		{
			ObjectTypeName = PinnedObject->GetClass()->GetDisplayNameText();
		}
	}
	else if (Objects.Num() > 1)
	{
		ObjectTypeName = LOCTEXT("AllPassesLabel", "All Passes");
	}
	
	TSharedPtr<IPropertyHandle> EnabledHandle = DetailLayout.GetProperty(GET_MEMBER_NAME_CHECKED(UCompositePassBase, bIsEnabled), UCompositePassBase::StaticClass());

	IDetailPropertyRow* PropertyRow;
	if (bInPlace)
	{
		// Null when another customization already moved the property out of the default layout
		PropertyRow = DetailLayout.EditDefaultProperty(EnabledHandle);
	}
	else
	{
		// EditCategory resets the category's display name when given none, so pass the pass class name the category was renamed to
		FText CategoryDisplayName = FText::GetEmpty();
		if (Objects.Num() > 0)
		{
			if (TStrongObjectPtr<UObject> PinnedObject = Objects[0].Pin())
			{
				CategoryDisplayName = PinnedObject->GetClass()->GetDisplayNameText();
			}
		}
		IDetailCategoryBuilder& DefaultCategory = DetailLayout.EditCategory("Composite", CategoryDisplayName);
		PropertyRow = &DefaultCategory.AddProperty(EnabledHandle);
	}

	if (PropertyRow)
	{
		PropertyRow->DisplayName(FText::Format(LOCTEXT("PassEnabledLabelFormat", "Enable {0}"), ObjectTypeName));
	}
}

#undef LOCTEXT_NAMESPACE