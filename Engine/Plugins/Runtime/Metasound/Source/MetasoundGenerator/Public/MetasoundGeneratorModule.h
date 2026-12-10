// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogMacros.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

DECLARE_LOG_CATEGORY_EXTERN(LogMetasoundGenerator, Log, All);

namespace Metasound
{
	// forward
	class FOperatorPool;
	class FConcurrentInstanceCounterManager;

	class IMetasoundGeneratorModule : public IModuleInterface
	{
	public:
		virtual TSharedPtr<FOperatorPool> GetOperatorPool() = 0;
		virtual TSharedPtr<FConcurrentInstanceCounterManager> GetOperatorInstanceCounterManager() = 0;
	};
} // namespace Metasound
