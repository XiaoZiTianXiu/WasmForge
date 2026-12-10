// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/GenericPlatformFile.h"

class IPlatformDLCPlatformFile : public IPlatformFile
{
public:
	static TUniquePtr<IPlatformDLCPlatformFile> Construct();

	virtual ~IPlatformDLCPlatformFile() = default;

	// IPlatformDLCPlatformFile interface
	virtual void AddMountPoint( FName DLCName, const FString& MountPoint ) = 0;
	virtual void RemoveMountPoint( FName DLCName ) = 0;
	virtual bool HasMountPoints() const = 0;
};
