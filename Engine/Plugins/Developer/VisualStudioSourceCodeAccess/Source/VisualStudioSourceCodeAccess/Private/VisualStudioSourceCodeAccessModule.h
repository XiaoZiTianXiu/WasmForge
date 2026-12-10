// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "VisualStudioSourceCodeAccessor.h"
#include "VisualStudioSourceCodeAccessorWrapper.h"

class FVisualStudioSourceCodeAccessModule : public IModuleInterface
{
public:
	FVisualStudioSourceCodeAccessModule();

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	FVisualStudioSourceCodeAccessor& GetAccessor();

private:
	void RegisterWrapper(FName Name, FText NameText, FText DescriptionText);

	TSharedRef<FVisualStudioSourceCodeAccessor> VisualStudioSourceCodeAccessor;
	TArray<TSharedRef<FVisualStudioSourceCodeAccessorWrapper>> Wrappers;
};