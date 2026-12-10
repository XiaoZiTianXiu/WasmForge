// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanIdentityModule.h"

#include "MetaHumanIdentityStyle.h"

void FMetaHumanIdentityModule::StartupModule()
{
	// Register the style used for the Identity editors
	FMetaHumanIdentityStyle::Register();
}

void FMetaHumanIdentityModule::ShutdownModule()
{
	// Unregister the styles used by the Identity module
	FMetaHumanIdentityStyle::Unregister();
}

IMPLEMENT_MODULE(FMetaHumanIdentityModule, MetaHumanIdentity)
