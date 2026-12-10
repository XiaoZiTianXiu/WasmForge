// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Features/IModularFeatures.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/UniquePtr.h"

#include "AsyncFunctionResult/AsyncFunctionResultCaptureStep.h"
#include "AsyncFunctionResultEditor/TransactionBufferOverride.h"
#include "AsyncFunctionResultEditorLog.h"

DEFINE_LOG_CATEGORY(LogAsyncFunctionResultEditor);

class FAsyncFunctionResultEditorModule
	: public IModuleInterface
	, public UE::AsyncFunctionResult::ICaptureStepProvider
{
public:
	virtual void StartupModule() override
	{
		IModularFeatures::Get().RegisterModularFeature(GetModularFeatureName(), this);
	}

	virtual void ShutdownModule() override
	{
		IModularFeatures::Get().UnregisterModularFeature(GetModularFeatureName(), this);
	}

	virtual TUniquePtr<UE::AsyncFunctionResult::ICaptureStep> BeginCaptureStep(UTransactor* Buffer) override
	{
		TUniquePtr<UE::AsyncFunctionResult::FTransactionBufferOverride> Override =
			MakeUnique<UE::AsyncFunctionResult::FTransactionBufferOverride>(Buffer);
		if (!Override->IsActive())
		{
			return nullptr;
		}
		return Override;
	}
};

IMPLEMENT_MODULE(FAsyncFunctionResultEditorModule, AsyncFunctionResultEditor)
