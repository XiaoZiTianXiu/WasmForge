// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "IDetailCustomization.h"

/**
 * Customization view for CVD Geometry component classes 
 */
class FChaosVDGeometryComponentCustomization : public IDetailCustomization
{
public:
	FChaosVDGeometryComponentCustomization();

	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	TSet<FName> AllowedCategories;
};
