// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetProvenanceModule.h"

#include "LogAssetProvenance.h"
#include "Provenance/Data/ProvenanceStandardRef.h"
#include "Provenance/Proxy/ProxyProvenanceStandard.h"
#include "Provenance/Utils/GenerativeAIAssetTagUtils.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Object.h"

namespace UE::AssetProvenance
{
void FAssetProvenanceModule::StartupModule()
{
	ProvenanceAccess = MakeUnique<FUnrealAssetProvenanceManager>(SigningSetupWorkflow);
	GenerativeAIAssetTagHandle = UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.AddStatic(&GenerativeAIAssetTagUtils::AddAssetRegistryTag);
}

void FAssetProvenanceModule::ShutdownModule()
{
	UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.Remove(GenerativeAIAssetTagHandle);
	GenerativeAIAssetTagHandle.Reset();
	ProvenanceAccess.Reset();
}

void FAssetProvenanceModule::RegisterProvenanceStandard(FName InIdentifier, const FProvenanceStandardRegistration& InRegistration)
{
	const bool bAlreadyContained = RegisteredStandards.ContainsByPredicate([InIdentifier](const FProvenanceStandardRef& Info)
	{
		return Info.Identifier == InIdentifier;
	});
	if (!ensureMsgf(!bAlreadyContained, TEXT("A provenance standard is already registered as '%s'."), *InIdentifier.ToString()))
	{
		return;
	}

	const TSharedRef<IProvenanceStandard> Proxy = MakeShared<FProxyProvenanceStandard>(InRegistration.Standard, InIdentifier, SigningSetupWorkflow);
	RegisteredStandards.Emplace(InIdentifier, Proxy);

	if (InRegistration.SigningSetup)
	{
		SigningSetupWorkflow->RegisterStandardSetup(InIdentifier, InRegistration.SigningSetup.ToSharedRef());
	}
}

void FAssetProvenanceModule::UnregisterProvenanceStandard(FName InIdentifier)
{
	SigningSetupWorkflow->UnregisterStandardSetup(InIdentifier);

	const int32 Index = RegisteredStandards.IndexOfByPredicate([InIdentifier](const FProvenanceStandardRef& Info)
	{
		return Info.Identifier == InIdentifier;
	});
	if (ensure(RegisteredStandards.IsValidIndex(Index)))
	{
		RegisteredStandards.RemoveAt(Index);
	}
}

TOptional<FProvenanceStandardRef> FAssetProvenanceModule::GetDefaultStandard() const
{
	if (RegisteredStandards.IsEmpty())
	{
		UE_LOGF(LogAssetProvenance, Warning, "No provenance standard is registered, so there is nothing to record an asset's history with.");
		return {};
	}

	// TODO DP: The first registered one is only defensible while there is one. Make this a setting once a second
	// standard exists and the choice starts to mean something.
	return RegisteredStandards[0];
}

IMPLEMENT_MODULE(FAssetProvenanceModule, AssetProvenance)
}

