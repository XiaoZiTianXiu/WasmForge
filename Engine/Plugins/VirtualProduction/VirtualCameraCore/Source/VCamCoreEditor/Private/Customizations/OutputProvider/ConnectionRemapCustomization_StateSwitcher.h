// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/OutputProvider/ConnectionRemapCustomization_VCamWidget.h"

namespace UE::VCamCoreEditor
{
	class FConnectionRemapCustomization_StateSwitcher : public FConnectionRemapCustomization_VCamWidget
	{
		using Super = FConnectionRemapCustomization_VCamWidget;
	public:

		static TSharedRef<IConnectionRemapCustomization> Make();
		
		//~ Begin IConnectionRemappingCustomization Interface
		virtual bool CanGenerateGroup(const FShouldGenerateArgs& Args) const override;
		virtual void Customize(const FConnectionRemapCustomizationArgs& Args) override;
		//~ End IConnectionRemappingCustomization Interface

	private:
		
		void AddCurrentStateProperty(const FConnectionRemapCustomizationArgs& Args);
	};
}