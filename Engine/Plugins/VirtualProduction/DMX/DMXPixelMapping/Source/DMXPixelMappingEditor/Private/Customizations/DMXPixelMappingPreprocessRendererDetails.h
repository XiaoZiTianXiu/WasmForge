// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"

class IPropertyHandle;
class IPropertyUtilities;


namespace UE::DMXPixelMapping::Customizations
{
	class FDMXPixelMappingPreprocessRendererDetails
		: public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance();

		/** IDetailCustomization interface */
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;

	private:
		/** Called when the filter material instance dynamic property changed */
		void OnFilterMaterialChanged();

		/** Tests if the blur distance parameter name exists on the filter material */
		bool IsBlurDistanceMaterialParameterNameExisting() const;

		/** Property handle for the FilterMaterial property */
		TSharedPtr<IPropertyHandle> FilterMaterialHandle;

		/** Property utilities for this customization */
		TSharedPtr<IPropertyUtilities> PropertyUtilities;
	};
}
