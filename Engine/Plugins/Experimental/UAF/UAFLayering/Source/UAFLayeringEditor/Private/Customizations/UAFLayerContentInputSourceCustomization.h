// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"

enum class EUAFLayerContentInputSource : uint8;

namespace UE::UAF::LayeringEditor
{
	// Customization for EUAFLayerContentInputSource. Labels Nested Input after the pose it reads on the owning layer:
	// Nested Input on the base layer, Previous Layer Output on every other layer.
	class FUAFLayerContentInputSourceCustomization : public IPropertyTypeCustomization
	{
	public:
		static TSharedRef<IPropertyTypeCustomization> MakeInstance();

		// IPropertyTypeCustomization
		virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override {}

	private:
		static FText GetInputSourceDisplayName(EUAFLayerContentInputSource InputSource, bool bIsBaseLayer);
		static FText GetInputSourceToolTip(EUAFLayerContentInputSource InputSource, bool bIsBaseLayer);
	};
}
