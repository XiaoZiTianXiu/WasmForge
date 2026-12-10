// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"

class FDetailWidgetRow;
class IDetailChildrenBuilder;
class IPropertyHandle;
class SWidget;

namespace UE::ControlRigEditor
{
	/** Property type customization for FAnimDetailsEnum */
	class FAnimDetailsValueEnumCustomization
		: public IPropertyTypeCustomization
	{
	public:
		/** Creates an instance of this property type customization */
		static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	protected:
		//~ Begin IPropertyTypeCustomization interface
		virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InStructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InStructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
		//~ End IPropertyTypeCustomization interface

	private:
		/** Makes a widget to display the property name */
		TSharedRef<SWidget> MakePropertyNameWidget(const TSharedRef<IPropertyHandle>& InStructPropertyHandle) const;

		/** Returns true if this struct is hidden by the filter */
		bool IsStructPropertyHiddenByFilter(const TSharedRef<IPropertyHandle>& InStructPropertyHandle) const;

		/** Called when the enum value changed */
		void OnEnumValueChanged(int32 InValue, ESelectInfo::Type InSelectInfo);

		/** Returns the enum type */
		const UEnum* GetEnumType() const;

		/** Returns the enum values the control's limits allow, or an empty array if the limits don't restrict the choice */
		TArray<int32> GetLimitedEnumValues() const;

		/** Returns the current enum index */
		int32 GetEnumIndex() const;

		/** Returns true if the enum's reset to default button is visible, that is the enum index differs from the control's default */
		bool IsResetToDefaultVisible() const;

		/** Resets the enum index to the control's default and propagates it, replacing the standard cached reset path */
		void OnResetToDefaultClicked();

		/** Property handle for the EnumIndex property */
		TSharedPtr<IPropertyHandle> EnumIndexPropertyHandle;
	};
}
