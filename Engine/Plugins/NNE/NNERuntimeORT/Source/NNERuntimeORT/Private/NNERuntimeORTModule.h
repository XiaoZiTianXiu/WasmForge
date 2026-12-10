// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Array.h"
#include "Modules/ModuleManager.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UNNERuntimeORTDmlProxy;
class UNNERuntimeORTCpu;

namespace UE::NNERuntimeORT::Private
{
	class FEnvironment;
}

class FNNERuntimeORTModule : public IModuleInterface
{
private:
	TWeakObjectPtr<UNNERuntimeORTDmlProxy> NNERuntimeORTDml{ nullptr };
	TWeakObjectPtr<UNNERuntimeORTCpu> NNERuntimeORTCpu{ nullptr };

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

#if WITH_EDITOR
void OnSettingsChanged(UObject* InObject, struct FPropertyChangedEvent& InPropertyChangedEvent);
#endif

	TArray<void*> DllHandles;
	TSharedPtr<UE::NNERuntimeORT::Private::FEnvironment> Environment;
};