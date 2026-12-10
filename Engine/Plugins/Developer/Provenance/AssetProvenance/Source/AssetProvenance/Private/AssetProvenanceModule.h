// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "IAssetProvenanceModule.h"
#include "Modules/ModuleManager.h"
#include "Provenance/Interface/Asset/UnrealAssetProvenanceManager.h"
#include "Provenance/Signing/SigningSetupWorkflow.h"
#include "Sensitivity/SensitiveDataServiceRegistry.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

namespace UE::AssetProvenance
{
class FAssetProvenanceModule : public IAssetProvenanceModule
{
public:

	//~ Begin IModuleInterface Interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface Interface

	//~ Begin IAssetProvenanceModule Interface
	virtual void RegisterProvenanceStandard(FName InIdentifier, const FProvenanceStandardRegistration& InRegistration) override;
	virtual void UnregisterProvenanceStandard(FName InIdentifier) override;
	virtual ISigningSetupWorkflow& GetSigningSetupWorkflow() override { return *SigningSetupWorkflow; }
	virtual TArray<FProvenanceStandardRef> GetStandards() const override { return RegisteredStandards; }
	virtual TOptional<FProvenanceStandardRef> GetDefaultStandard() const override;
	virtual IUnrealAssetProvenanceManager& GetProvenanceAccess() override { return *ProvenanceAccess; }
	virtual Sensitivity::ISensitiveDataServiceRegistry& GetSensitiveDataServiceRegistry() override { return SensitiveDataServiceRegistry; }
	//~ End IAssetProvenanceModule Interface

private:

	/** The standards registered to this module, each wrapped in an FProxyProvenanceStandard. */
	TArray<FProvenanceStandardRef> RegisteredStandards;

	Sensitivity::FSensitiveDataServiceRegistry SensitiveDataServiceRegistry;

	/** Shared with every proxy, which may outlive the module during shutdown. */
	const TSharedRef<FSigningSetupWorkflow> SigningSetupWorkflow = MakeShared<FSigningSetupWorkflow>();

	/** Lives exactly as long as the module does, because it watches engine-wide delegates while it exists. */
	TUniquePtr<FUnrealAssetProvenanceManager> ProvenanceAccess;

	/** Adds the asset registry tag that says an asset's provenance records generative AI. */
	FDelegateHandle GenerativeAIAssetTagHandle;
};
}

