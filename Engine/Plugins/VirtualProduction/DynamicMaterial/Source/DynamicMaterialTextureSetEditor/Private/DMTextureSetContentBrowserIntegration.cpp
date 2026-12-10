// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMTextureSetContentBrowserIntegration.h"

FDMTextureSetContentBrowserIntegration::FOnPopulateMenu FDMTextureSetContentBrowserIntegration::PopulateMenuDelegate;

TMulticastDelegate<void(FMenuBuilder&, const TArray<FAssetData>&)>::RegistrationType& FDMTextureSetContentBrowserIntegration::GetPopulateExtenderDelegate()
{
	return PopulateMenuDelegate;
}
