// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetasoundGeneratorModule.h"

#include "MetasoundOperatorCache.h"
#include "MetasoundInstanceCounter.h"

namespace Metasound
{
	class FMetasoundGeneratorModule : public IMetasoundGeneratorModule
	{
	public:

		virtual void StartupModule() override;
		virtual void ShutdownModule() override;

		virtual TSharedPtr<FOperatorPool> GetOperatorPool() override;
		virtual TSharedPtr<FConcurrentInstanceCounterManager> GetOperatorInstanceCounterManager() override;

	private:

		TSharedPtr<FOperatorPool> OperatorPool;
		TSharedPtr<FConcurrentInstanceCounterManager> OperatorInstanceCounterManager;

		FDelegateHandle CsvEndFrameDelegateHandle;
		FDelegateHandle PreAudioDeviceDestroyedHandle;
	};
}
