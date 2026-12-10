// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NamingTokensModule.h"

#include "GlobalNamingTokens.h"
#include "NamingTokensEngineSubsystem.h"

#include "Engine/Engine.h"
#include "Misc/CoreDelegates.h"

#define LOCTEXT_NAMESPACE "FNamingTokensModule"

void FNamingTokensModule::StartupModule()
{
	FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FNamingTokensModule::OnPostEngineInit);
}

void FNamingTokensModule::ShutdownModule()
{
	if (GEngine)
	{
		if (UNamingTokensEngineSubsystem* NamingTokensSubsystem = GEngine->GetEngineSubsystem<UNamingTokensEngineSubsystem>())
		{
			NamingTokensSubsystem->UnregisterGlobalNamespace(UGlobalNamingTokens::GetGlobalNamespace());
		}
	}
	
	FCoreDelegates::GetOnPostEngineInit().RemoveAll(this);
}

void FNamingTokensModule::OnPostEngineInit()
{
	if (GEngine)
	{
		if (UNamingTokensEngineSubsystem* NamingTokensSubsystem = GEngine->GetEngineSubsystem<UNamingTokensEngineSubsystem>())
		{
			if (!NamingTokensSubsystem->IsGlobalNamespaceRegistered(UGlobalNamingTokens::GetGlobalNamespace()))
			{
				NamingTokensSubsystem->RegisterGlobalNamespace(UGlobalNamingTokens::GetGlobalNamespace());
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FNamingTokensModule, NamingTokens)