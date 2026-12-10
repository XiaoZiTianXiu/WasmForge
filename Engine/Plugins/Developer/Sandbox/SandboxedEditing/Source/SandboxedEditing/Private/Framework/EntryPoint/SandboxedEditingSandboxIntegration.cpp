// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SandboxedEditingSandboxIntegration.h"

#include "EntryPoint/EntryPointWidgetFactory.h"
#include "EntryPoint/ISandboxEntryPointRegistry.h"
#include "IFileSandboxUIModule.h"
#include "SandboxedEditingEntryPoint.h"

namespace UE::SandboxedEditing
{
FSandboxedEditingSandboxIntegration::FSandboxedEditingSandboxIntegration()
	: EntryPoint(MakeShared<FSandboxedEditingEntryPoint>())
	, ExternalSandboxViewModel(FileSandboxUI::MakeExternalSandboxActiveViewModel(EntryPoint))
{
	using namespace UE::FileSandboxUI;
	ISandboxEntryPointRegistry& Registry = IFileSandboxUIModule::Get().GetEntryPointRegistry();
	Registry.RegisterEntryPoint(EntryPoint);
}

FSandboxedEditingSandboxIntegration::~FSandboxedEditingSandboxIntegration()
{
	using namespace UE::FileSandboxUI;
	if (IFileSandboxUIModule::IsAvailable())
	{
		ISandboxEntryPointRegistry& Registry = IFileSandboxUIModule::Get().GetEntryPointRegistry();
		Registry.UnregisterEntryPoint(EntryPoint);
	}
}
}
