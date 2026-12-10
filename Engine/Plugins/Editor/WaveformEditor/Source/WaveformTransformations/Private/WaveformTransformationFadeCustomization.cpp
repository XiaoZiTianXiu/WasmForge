// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WaveformTransformationFadeCustomization.h"

#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailGroup.h"
#include "IPropertyUtilities.h"
#include "PropertyHandle.h"
#include "WaveformTransformationFade.h"

TSharedRef<IPropertyTypeCustomization> FWaveformTransformationFadeCustomization::MakeInstance()
{
	return MakeShareable(new FWaveformTransformationFadeCustomization);
}

void FWaveformTransformationFadeCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle,
	FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	constexpr bool bDisplayDefaultPropertyButtons = false;

	HeaderRow.NameContent()[PropertyHandle->CreatePropertyNameWidget()]
	.ValueContent()[PropertyHandle->CreatePropertyValueWidget(bDisplayDefaultPropertyButtons)];
}

void FWaveformTransformationFadeCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle,
	IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	TSharedPtr<IPropertyHandle> FadeRegionHandle = PropertyHandle->GetChildHandle(UWaveformTransformationFade::GetFadeRegionsPropertyName());

	if (FadeRegionHandle && FadeRegionHandle->IsValidHandle())
	{
		ChildBuilder.AddProperty(FadeRegionHandle.ToSharedRef());
	}
}