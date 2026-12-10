// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#include "Logging/LogMacros.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

namespace UE::MVVM::Private
{
	class FMVVMWidgetPreviewExtension;
}

class FMVVMPreviewModule : public IModuleInterface
{
public:
	static const FLazyName BindingMessageLogName;

	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

private:
	TSharedPtr<UE::MVVM::Private::FMVVMWidgetPreviewExtension> WidgetPreviewExtension;
};

