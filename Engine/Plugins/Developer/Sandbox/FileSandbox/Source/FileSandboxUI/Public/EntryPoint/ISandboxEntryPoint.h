// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FString;
class FText;
namespace UE::FileSandboxCore { class ISandboxInstance; }

namespace UE::FileSandboxUI
{
/** Implemented by editor systems that makes use of the sandbox feature. */
class ISandboxEntryPoint
{
public:
	
	/** Summons the UI in which the sandboxes  */
	virtual void SummonProviderUI() = 0;
	
	/**
	 * @return The name of the UI that will be summoned. This is displayed e.g. in a summon button. 
	 * This should be an app name, like "Multi-User" or "Sandboxed Editing".
	 */
	virtual FText GetEntryPointLabel() const = 0;
	
	/** @return Whether this provider owns the active sandbox instance. */
	virtual bool OwnsSandbox(const FileSandboxCore::ISandboxInstance& InSandbox) const = 0;
	
	virtual ~ISandboxEntryPoint() = default;
};
}
