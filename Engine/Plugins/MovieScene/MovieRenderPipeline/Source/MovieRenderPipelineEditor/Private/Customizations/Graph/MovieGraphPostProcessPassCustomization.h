// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/Graph/MovieGraphConnectedPinUtils.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyTypeCustomization.h"
#include "MovieGraphCustomizationUtils.h"
#include "MoviePipelineDeferredPasses.h"
#include "PropertyHandle.h"

#define LOCTEXT_NAMESPACE "MoviePipelineEditor"

/** Customize how post process passes appear in the details panel. */
class FMovieGraphPostProcessPassCustomization final : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShared<FMovieGraphPostProcessPassCustomization>();
	}

protected:
	//~ Begin IPropertyTypeCustomization interface
	virtual void CustomizeHeader(
		TSharedRef<IPropertyHandle> InStructPropertyHandle,
		FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override
	{
		// While the owning pin is connected, the value comes from the connection, so hide this element's rows.
		ConnectedPinRowVisibility = UE::MovieRenderPipelineEditor::MakeConnectedPinVisibilityAttribute(InStructPropertyHandle);

		HeaderRow
			.Visibility(ConnectedPinRowVisibility)
			.NameContent()
			[
				InStructPropertyHandle->CreatePropertyNameWidget()
			]
			.ValueContent()
			[
				InStructPropertyHandle->CreatePropertyValueWidget()
			];
	}

	virtual void CustomizeChildren(
		TSharedRef<IPropertyHandle> InStructPropertyHandle,
		IDetailChildrenBuilder& StructBuilder,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override
	{
		if (!InStructPropertyHandle->IsValidHandle())
		{
			return;
		}

		uint32 NumChildren;
		InStructPropertyHandle->GetNumChildren(NumChildren);

		for (uint32 Index = 0; Index < NumChildren; ++Index)
		{
			TSharedPtr<IPropertyHandle> ChildHandle = InStructPropertyHandle->GetChildHandle(Index);
			IDetailPropertyRow& PropertyRow = StructBuilder.AddProperty(ChildHandle.ToSharedRef());
			PropertyRow.Visibility(ConnectedPinRowVisibility);

			// Give the "Name" property the token autocomplete widget
			if (ChildHandle->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FMoviePipelinePostProcessPass, Name))
			{
				UE::MovieRenderPipelineEditor::Private::AddTokenAutocompleteToPropertyRow(&PropertyRow);
			}
		}
	}
	//~ End IPropertyTypeCustomization interface

private:
	/** Collapses this element's rows while the owning pin is connected (value comes from the connection). */
	TAttribute<EVisibility> ConnectedPinRowVisibility = EVisibility::Visible;
};

#undef LOCTEXT_NAMESPACE