// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"

namespace UE::Subsonic::Editor
{
	// Details customization for FSubsonicParameterStore.
	// Presents a flat list of every parameter in the store, where each row exposes an
	// eye-icon toggle that flips the parameter's ESubsonicParameterAccess between Public
	// (bindable and mutable from runtime callers) and Private (bindable only as default
	// values on actions, not accessible for runtime mutation).
	class FSubsonicParameterStoreCustomization : public IPropertyTypeCustomization
	{
	public:
		static TSharedRef<IPropertyTypeCustomization> MakeInstance();

		virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& Utils) override;
		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& Utils) override;
	};
} // namespace UE::Subsonic::Editor
