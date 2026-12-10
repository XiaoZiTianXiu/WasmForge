// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IEditorAIPromptProvider.h"

IEditorAIPromptProvider* IEditorAIPromptProvider::RegisteredProvider = nullptr;

void IEditorAIPromptProvider::Register(IEditorAIPromptProvider* InProvider)
{
	if (ensure(RegisteredProvider == nullptr))
	{
		RegisteredProvider = InProvider;
	}
}

void IEditorAIPromptProvider::Unregister(IEditorAIPromptProvider* InProvider)
{
	if (ensure(RegisteredProvider == InProvider))
	{
		RegisteredProvider = nullptr;
	}
}

IEditorAIPromptProvider* IEditorAIPromptProvider::Get()
{
	return RegisteredProvider;
}
