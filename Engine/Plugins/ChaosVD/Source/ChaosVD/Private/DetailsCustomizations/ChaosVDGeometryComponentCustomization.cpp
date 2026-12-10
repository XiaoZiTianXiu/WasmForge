// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailsCustomizations/ChaosVDGeometryComponentCustomization.h"

#include "DetailLayoutBuilder.h"
#include "DetailsCustomizations/ChaosVDDetailsCustomizationUtils.h"

FChaosVDGeometryComponentCustomization::FChaosVDGeometryComponentCustomization()
{
	AllowedCategories.Add(FName("StaticMesh"));
	AllowedCategories.Add(FName("Materials"));
	AllowedCategories.Add(FName("Geometry Data"));
}

TSharedRef<IDetailCustomization> FChaosVDGeometryComponentCustomization::MakeInstance()
{
	return MakeShareable( new FChaosVDGeometryComponentCustomization );
}

void FChaosVDGeometryComponentCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	FChaosVDDetailsCustomizationUtils::HideAllCategories(DetailBuilder, AllowedCategories);
}
