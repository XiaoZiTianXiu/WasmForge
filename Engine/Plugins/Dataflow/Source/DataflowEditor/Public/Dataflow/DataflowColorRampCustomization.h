// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"

namespace UE::Dataflow
{
	class FDataflowColorRampCustomization : public IPropertyTypeCustomization
	{
	public:

		/** Makes a new instance of this detail layout class for a specific detail view requesting it */
		DATAFLOWEDITOR_API static TSharedRef<IPropertyTypeCustomization> MakeInstance();

		//~ Begin - IPropertyTypeCustomization interface
		DATAFLOWEDITOR_API virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> /*StructPropertyHandle*/, IDetailChildrenBuilder& /*ChildBuilder*/, IPropertyTypeCustomizationUtils& /*CustomizationUtils*/) override {}
		//~ End - IPropertyTypeCustomization interface
	};

	class FDataflowLinearColorRampCustomization : public IPropertyTypeCustomization
	{
	public:

		/** Makes a new instance of this detail layout class for a specific detail view requesting it */
		DATAFLOWEDITOR_API static TSharedRef<IPropertyTypeCustomization> MakeInstance();

		//~ Begin - IPropertyTypeCustomization interface
		DATAFLOWEDITOR_API virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> /*StructPropertyHandle*/, IDetailChildrenBuilder& /*ChildBuilder*/, IPropertyTypeCustomizationUtils& /*CustomizationUtils*/) override {}
		//~ End - IPropertyTypeCustomization interface
	};
}
