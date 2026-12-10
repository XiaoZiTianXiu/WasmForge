// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SandboxedEditingApp.h"

#include "EntryPoint/SandboxedEditingEntryPoint.h"
#include "EntryPoint/SandboxedEditingSandboxIntegration.h"
#include "Models/SandboxSystemModel.h"
#include "StartupBehavior/StartupBehaviorHandler.h"

namespace UE::SandboxedEditing
{
FSandboxedEditingApp::FSandboxedEditingApp()
	: SandboxModel(MakeShared<FSandboxSystemModel>())
	, SandboxIntegration(MakeShared<FSandboxedEditingSandboxIntegration>())
	, StatusBarFeature(SandboxModel)
	, BrowserFeature(SandboxModel, SandboxIntegration->GetExternalSandboxViewModel())
	, ContentBrowserBadgeFeature(SandboxModel)
	, StartupBehaviorHandler(SandboxModel)
	, ShutdownCleanupHandler(SandboxModel)
{
	SandboxIntegration->GetEntryPoint()->OnRequestSummonUI().AddLambda([this] { BrowserFeature.SummonUI(); });
}
}
