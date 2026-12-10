// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/PropertyAnimatorEditorCounterDetailCustomization.h"

#include "Animators/PropertyAnimatorCounter.h"
#include "DetailLayoutBuilder.h"

void FPropertyAnimatorEditorCounterDetailCustomization::CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder)
{
	UseCustomFormatHandle = InDetailBuilder.GetProperty(
		UPropertyAnimatorCounter::GetUseCustomFormatPropertyName(),
		UPropertyAnimatorCounter::StaticClass()
	);

	if (!UseCustomFormatHandle->IsValidHandle())
	{
		return;
	}

	// Due to instanced struct EditCondition not working and needing a refresh
	UseCustomFormatHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FPropertyAnimatorEditorCounterDetailCustomization::OnConditionPropertyChanged));
}

void FPropertyAnimatorEditorCounterDetailCustomization::OnConditionPropertyChanged() const
{
	if (UseCustomFormatHandle.IsValid() && UseCustomFormatHandle->IsValidHandle())
	{
		if (const TSharedPtr<IPropertyHandle> ParentPropertyHandle = UseCustomFormatHandle->GetParentHandle())
		{
			ParentPropertyHandle->RequestRebuildChildren();
		}
	}
}
