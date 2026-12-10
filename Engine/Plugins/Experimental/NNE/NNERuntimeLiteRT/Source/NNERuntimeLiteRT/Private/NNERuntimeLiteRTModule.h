// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#if WITH_NNE_RUNTIME_LITERT
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtrTemplates.h"

class UNNERuntimeLiteRT;

namespace UE::NNERuntimeLiteRT::Private
{
	struct FLiteRTEnv;
}

#endif // WITH_NNE_RUNTIME_LITERT

class FNNERuntimeLiteRTModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
#if WITH_NNE_RUNTIME_LITERT
	TSharedPtr<UE::NNERuntimeLiteRT::Private::FLiteRTEnv> Environment;
	TStrongObjectPtr<UNNERuntimeLiteRT> Runtime;
#endif // WITH_NNE_RUNTIME_LITERT
};
