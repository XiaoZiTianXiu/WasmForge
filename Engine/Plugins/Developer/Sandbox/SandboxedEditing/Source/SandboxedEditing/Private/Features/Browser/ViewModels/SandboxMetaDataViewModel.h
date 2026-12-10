// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

namespace UE::SandboxedEditing
{
class FSandboxSystemModel;

/** Handles editing metadata about sandboxes, such as name and description. */
class FSandboxMetaDataViewModel : public FNoncopyable
{
public:
	
	explicit FSandboxMetaDataViewModel(const TSharedRef<FSandboxSystemModel>& InModel);
	
	/** @return The description of the given sandbox. Unset if the sandbox root does not exist. */
	TOptional<FString> GetDescription(const FString& InSandboxRoot) const;
	
	/** Sets the description of the sandbox */
	void SetDescription(const FString& InSandboxRoot, const FString& InNewDescription);
	
private:
	
	/** The model used to query the sandboxes. */
	const TSharedRef<FSandboxSystemModel> Model;
};
}

