// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "UObject/NameTypes.h"

namespace UE::ProvenanceC2PA
{
/** The identifier this module's standard is registered with in IAssetProvenanceModule. */
inline constexpr FLazyName StandardIdentifier = TEXT("C2PA");

class IProvenanceC2PAModule : public IModuleInterface
{
public:

	/**
	 * Singleton-like access to this module's interface.
	 * @note Beware of calling this during the shutdown phase. Your module might have been unloaded already (@see GetPtr).
	 *
	 * @return Returns the singleton instance, loading the module on demand if needed.
	 */
	static IProvenanceC2PAModule& Get()
	{
		static const FName ModuleName = "ProvenanceC2PA";
		return FModuleManager::LoadModuleChecked<IProvenanceC2PAModule>(ModuleName);
	}

	/**
	 * Singleton-like access to this module's interface.
	 *
	 * @return Returns singleton instance, or null if the module isn't loaded or has been unloaded.
	 */
	static IProvenanceC2PAModule* GetPtr()
	{
		static const FName ModuleName = "ProvenanceC2PA";
		return FModuleManager::GetModulePtr<IProvenanceC2PAModule>(ModuleName);
	}
};
}
