// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "EntryPoint/ISandboxEntryPoint.h"

namespace UE::SandboxedEditing
{
class FBrowserFeature;

/** Represents entry point for sandboxed in Sandboxed Editing. */
class FSandboxedEditingEntryPoint : public FileSandboxUI::ISandboxEntryPoint
{
public:
	
	//~ Begin ISandboxEntryPoint Interface
	virtual void SummonProviderUI() override;
	virtual FText GetEntryPointLabel() const override;
	virtual bool OwnsSandbox(const FileSandboxCore::ISandboxInstance& InSandbox) const override;
	//~ End ISandboxEntryPoint Interface
	
	/** Event invoked when the UI is supposed to be summoned. */
	FSimpleMulticastDelegate& OnRequestSummonUI() { return OnRequestSummonUIDelegate; }
	
private:
	
	/** Event invoked when the UI is supposed to be summoned. */
	FSimpleMulticastDelegate OnRequestSummonUIDelegate;
};
}

