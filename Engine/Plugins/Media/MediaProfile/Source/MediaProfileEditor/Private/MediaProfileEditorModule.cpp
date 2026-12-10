// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaProfileEditorModule.h"

#include "Framework/MultiBox/MultiBoxExtender.h"
#include "UI/MediaProfileEditorStyle.h"

#define LOCTEXT_NAMESPACE "FMediaProfileEditorModule"

void FMediaProfileEditorModule::StartupModule()
{
	MediaProfileMenuExtender = MakeShared<FExtender>();
	
	FMediaProfileEditorStyle::Get().Register();
}

void FMediaProfileEditorModule::ShutdownModule()
{
	FMediaProfileEditorStyle::Get().Unregister();
}

#undef LOCTEXT_NAMESPACE
    
IMPLEMENT_MODULE(FMediaProfileEditorModule, MediaProfileEditor)