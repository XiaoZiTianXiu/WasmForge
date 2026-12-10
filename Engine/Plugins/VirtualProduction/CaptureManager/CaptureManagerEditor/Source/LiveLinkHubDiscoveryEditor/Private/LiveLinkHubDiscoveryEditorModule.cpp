// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkHubDiscoveryEditorModule.h"

#include "DiscoveryResponder.h"

void FLiveLinkHubDiscoveryEditor::StartupModule()
{
	DiscoveryResponder = MakeUnique<UE::CaptureManager::FDiscoveryResponder>();
}
void FLiveLinkHubDiscoveryEditor::ShutdownModule()
{
	DiscoveryResponder.Reset();
}

IMPLEMENT_MODULE(FLiveLinkHubDiscoveryEditor, LiveLinkHubDiscoveryEditor);