// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RenderGridDeveloperModule.h"

#define LOCTEXT_NAMESPACE "RenderGridDeveloperModule"


void UE::RenderGrid::Private::FRenderGridDeveloperModule::StartupModule() {}
void UE::RenderGrid::Private::FRenderGridDeveloperModule::ShutdownModule() {}


#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(UE::RenderGrid::Private::FRenderGridDeveloperModule, RenderGridDeveloper)
