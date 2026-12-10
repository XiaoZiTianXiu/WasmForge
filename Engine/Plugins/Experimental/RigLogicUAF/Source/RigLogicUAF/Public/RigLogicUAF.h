// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "UObject/UObjectGlobals.h"
#include "RigLogicInstanceDataPool.h"

DECLARE_LOG_CATEGORY_EXTERN(LogRigLogicUAF, Log, All);

namespace UE::UAF
{
	class FRigLogicModule : public IModuleInterface
	{
	public:
		/** IModuleInterface implementation */
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;

		UE::UAF::FRigLogicInstanceDataPool_DEPRECATED DataPoolDeprecated;
		UE::UAF::FRigLogicInstanceDataPool DataPool;

	private:
		FDelegateHandle PostGarbageCollectHandle;
	};
} // namespace UE::UAF