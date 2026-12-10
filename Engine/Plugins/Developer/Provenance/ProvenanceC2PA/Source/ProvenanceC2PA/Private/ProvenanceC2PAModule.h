// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IProvenanceC2PAModule.h"
#include "Templates/SharedPointer.h"

namespace UE::ProvenanceC2PA
{
class FProvenanceStandardC2PA;

class FProvenanceC2PAModule : public IProvenanceC2PAModule
{
public:

	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	bool IsLibraryLoaded() const { return LibraryHandle != nullptr; }

	/**
	 * @return Whether the module is loaded and has loaded the C2PA library. On Linux the c2pa_* calls bind lazily, so calling
	 * one without the library aborts the process: an entry point reachable while the library failed to load must check this.
	 */
	static bool IsLibraryAvailable()
	{
		const FProvenanceC2PAModule* const Module = static_cast<FProvenanceC2PAModule*>(IProvenanceC2PAModule::GetPtr());
		return Module && Module->IsLibraryLoaded();
	}

private:

	void* LibraryHandle = nullptr;

	/** The C2PA API this module exposes to AssetProvenance. Only valid while the module is registered with IAssetProvenanceModule. */
	TSharedPtr<FProvenanceStandardC2PA> ProvenanceStandard;
};
}

