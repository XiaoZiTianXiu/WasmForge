// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/Graph/MovieGraphConnectedPinUtils.h"
#include "DetailWidgetRow.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyTypeCustomization.h"
#include "PropertyHandle.h"

#define LOCTEXT_NAMESPACE "MoviePipelineEditor"

/**
 * Customize the Sequence Playback Range bound struct (used by Custom Playback Range Start/End). This is a plain struct
 * whose child rows are not reachable from the node-level customization, so it needs its own customization to hide those
 * value rows when the owning pin is connected (the value then comes from the connection).
 */
class FMovieGraphSequencePlaybackRangeBoundCustomization final : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShared<FMovieGraphSequencePlaybackRangeBoundCustomization>();
	}

protected:
	//~ Begin IPropertyTypeCustomization interface
	virtual void CustomizeHeader(
		TSharedRef<IPropertyHandle> InStructPropertyHandle,
		FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& CustomizationUtils) override
	{
		// While the owning pin is connected, the value comes from the connection, so hide this struct's child value rows.
		ConnectedPinRowVisibility = UE::MovieRenderPipelineEditor::MakeConnectedPinVisibilityAttribute(InStructPropertyHandle);

		HeaderRow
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

		uint32 NumChildren = 0;
		InStructPropertyHandle->GetNumChildren(NumChildren);

		for (uint32 Index = 0; Index < NumChildren; ++Index)
		{
			if (const TSharedPtr<IPropertyHandle> ChildHandle = InStructPropertyHandle->GetChildHandle(Index))
			{
				StructBuilder.AddProperty(ChildHandle.ToSharedRef()).Visibility(ConnectedPinRowVisibility);
			}
		}
	}
	//~ End IPropertyTypeCustomization interface

private:
	/** Collapses the struct's child rows while the owning pin is connected (value comes from the connection). */
	TAttribute<EVisibility> ConnectedPinRowVisibility = EVisibility::Visible;
};

#undef LOCTEXT_NAMESPACE
