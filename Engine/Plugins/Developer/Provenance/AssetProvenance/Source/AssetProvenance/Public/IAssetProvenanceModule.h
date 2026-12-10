// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Provenance/Data/ProvenanceStandardRef.h"
#include "Provenance/Data/ProvenanceStandardRegistration.h"
#include "Sensitivity/Data/SensitiveDataServiceRef.h"
#include "Sensitivity/Errors/ESensitiveDataServiceLookupError.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance::Sensitivity { class ISensitiveDataServiceRegistry; }

namespace UE::AssetProvenance
{
class ISigningSetupWorkflow;
class IUnrealAssetProvenanceManager;

class IAssetProvenanceModule : public IModuleInterface
{
public:

	/**
	 * Singleton-like access to this module's interface.
	 * @note Beware of calling this during the shutdown phase. Your module might have been unloaded already (@see GetPtr).
	 *
	 * @return Returns the singleton instance, loading the module on demand if needed.
	 */
	static IAssetProvenanceModule& Get()
	{
		static const FName ModuleName = "AssetProvenance";
		return FModuleManager::LoadModuleChecked<IAssetProvenanceModule>(ModuleName);
	}

	/**
	 * Singleton-like access to this module's interface.
	 *
	 * @return Returns singleton instance, or null if the module isn't loaded or has been unloaded.
	 */
	static IAssetProvenanceModule* GetPtr()
	{
		static const FName ModuleName = "AssetProvenance";
		return FModuleManager::GetModulePtr<IAssetProvenanceModule>(ModuleName);
	}
	
	/**
	 * Registers a provenance standard with everything that comes with it. The module hands out a wrapper around the
	 * standard, which sets up signing before the data it creates signs. Ensures and does nothing if InIdentifier is taken.
	 *
	 * @see ISigningSetupWorkflow
	 */
	virtual void RegisterProvenanceStandard(FName InIdentifier, const FProvenanceStandardRegistration& InRegistration) = 0;

	/** Unregisters a provenance standard and everything registered with it. */
	virtual void UnregisterProvenanceStandard(FName InIdentifier) = 0;

	/** Sets up signing the first time a standard signs and nothing is configured for it. */
	virtual ISigningSetupWorkflow& GetSigningSetupWorkflow() = 0;

	/** @return Every standard currently registered, in registration order. */
	virtual TArray<FProvenanceStandardRef> GetStandards() const = 0;

	/**
	 * @return The standard to use when the caller has no reason to prefer one, or unset if none is registered.
	 *
	 * Everything that starts provenance data needs a standard, and outside of tests nobody has a reason to choose.
	 * @see IProvenanceStandard for what to do with it.
	 */
	virtual TOptional<FProvenanceStandardRef> GetDefaultStandard() const = 0;

	/**
	 * @return The standard registered under InIdentifier, or unset if none is.
	 *
	 * Use this instead of GetDefaultStandard when the caller does have a reason to prefer one, such as matching
	 * whichever standard produced data already on hand.
	 */
	ASSETPROVENANCE_API TOptional<FProvenanceStandardRef> GetStandardByName(FName InIdentifier) const;

	/** Where storage services for sensitive provenance data are registered. */
	virtual Sensitivity::ISensitiveDataServiceRegistry& GetSensitiveDataServiceRegistry() = 0;

	/** @return The storage service the project settings name, or why there is none to use. */
	ASSETPROVENANCE_API TValueOrError<Sensitivity::FSensitiveDataServiceRef, Sensitivity::ESensitiveDataServiceLookupError>
	GetConfiguredSensitiveDataService();

	/**
	 * @return The one place to read or edit an asset's provenance data.
	 *
	 * @see IUnrealAssetProvenanceManager. Everything to do with an asset's provenance goes through here, so that several
	 * systems editing the same asset add to one history rather than overwriting each other's.
	 */
	virtual IUnrealAssetProvenanceManager& GetProvenanceAccess() = 0;
};
}
