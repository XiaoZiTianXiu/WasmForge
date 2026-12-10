// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class FVisualStudioCodeSourceCodeAccessor;

class FVisualStudioCodeSourceCodeAccessModule : public IModuleInterface
{
public:
	FVisualStudioCodeSourceCodeAccessModule();

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	FVisualStudioCodeSourceCodeAccessor& GetAccessor();

private:

	TSharedRef<FVisualStudioCodeSourceCodeAccessor> VisualStudioCodeSourceCodeAccessor;
};
