// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"


class IDetailLayoutBuilder;

//////////////////////////////////////////////////////////////////////////
// FEditorUtilityWidgetSettingsCustomization

class FEditorUtilityWidgetSettingsCustomization : public IDetailCustomization
{
public:
	FEditorUtilityWidgetSettingsCustomization() = default;
	virtual ~FEditorUtilityWidgetSettingsCustomization() = default;

	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IDetailCustomization> MakeInstance();

	// IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;
	// End of IDetailCustomization interface

private:


};
