// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EntryPoint/EntryPointWidgetFactory.h"

#include "ExternalSandboxActiveViewModel.h"
#include "Widgets/SExternalSandboxActiveOverlay.h"

namespace UE::FileSandboxUI
{
TSharedRef<SWidget> MakeExternalSandboxActiveOverlay(const TSharedRef<IExternalSandboxActiveViewModel>& InViewModel)
{
	return SNew(SExternalSandboxActiveOverlay, InViewModel);
}

TSharedRef<IExternalSandboxActiveViewModel> MakeExternalSandboxActiveViewModel(
	const TSharedRef<ISandboxEntryPoint>& InOwningEntryPoint
	)
{
	return MakeShared<FExternalSandboxActiveViewModel>(InOwningEntryPoint);
}
}
