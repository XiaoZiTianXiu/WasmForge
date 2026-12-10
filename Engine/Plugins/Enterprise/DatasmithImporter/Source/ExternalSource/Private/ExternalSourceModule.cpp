// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExternalSourceModule.h"

#include "UriManager.h"

class FExternalSourceModule : public IExternalSourceModule
{
public:
	virtual void StartupModule() override
	{
		UriManager = MakeUnique<UE::DatasmithImporter::FUriManager>();
	}

	virtual void ShutdownModule() override
	{
		UriManager.Reset();
	}

	virtual UE::DatasmithImporter::IUriManager& GetManager() const override
	{
		check(UriManager.IsValid());
		return *UriManager;
	}

	TUniquePtr<UE::DatasmithImporter::FUriManager> UriManager;
};

IMPLEMENT_MODULE(FExternalSourceModule, ExternalSource);