// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KnowledgeBaseDiscovery.h"
#include "KnowledgeBaseLog.h"
#include "KnowledgeBaseRegistry.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogKnowledgeBase);

class FKnowledgeBaseModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		UE::KnowledgeBase::Discovery::RegisterDiscoveredBases();
	}

	virtual void ShutdownModule() override
	{
		UE::KnowledgeBase::FKnowledgeBaseRegistry::Get().Shutdown();
	}
};

IMPLEMENT_MODULE(FKnowledgeBaseModule, KnowledgeBase)
