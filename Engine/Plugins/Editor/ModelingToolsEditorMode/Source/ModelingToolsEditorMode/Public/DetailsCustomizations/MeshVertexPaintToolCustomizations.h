// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"

class IDetailLayoutBuilder;
class IPropertyHandle;

// customization for UVertexPaintBasicProperties
// creates custom widgets for paint and erase brushes with pressure sensitivity
class FVertexPaintBasicPropertiesDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
private:
	// helper to build strength widget, with pressure sensitivity toggle
	static void BuildPaintPressureWidget(
		IDetailLayoutBuilder& DetailBuilder,
		const TSharedPtr<IPropertyHandle>& ColorPropHandle,
		TSharedPtr<IPropertyHandle> EnablePressureSensitivityHandle
	);
};