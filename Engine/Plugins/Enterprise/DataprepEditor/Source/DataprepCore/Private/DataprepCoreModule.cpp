// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Shared/DataprepCorePrivateUtils.h"

#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"

class FDataprepCoreModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		IFileManager::Get().MakeDirectory( *DataprepCorePrivateUtils::GetRootTemporaryDir(), true );

		// Register mount point for Dataprep core library root package folder
		FPackageName::RegisterMountPoint( DataprepCorePrivateUtils::GetRootPackagePath() + TEXT("/"), DataprepCorePrivateUtils::GetRootTemporaryDir() );
	}

	virtual void ShutdownModule() override
	{
		// Unregister mount point for Dataprep core library root package folder
		FPackageName::UnRegisterMountPoint( DataprepCorePrivateUtils::GetRootPackagePath() + TEXT("/"), DataprepCorePrivateUtils::GetRootTemporaryDir() );
	}
};

IMPLEMENT_MODULE( FDataprepCoreModule, DataprepCore )
