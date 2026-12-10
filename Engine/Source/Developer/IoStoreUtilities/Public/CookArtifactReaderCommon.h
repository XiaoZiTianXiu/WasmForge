// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Cooker/CookArtifactReader.h"
#include "GenericPlatform/GenericPlatformFile.h"

class FArchive;

class FCookArtifactReaderCommon
	: public UE::Cook::ICookArtifactReader
{
public:
	virtual ~FCookArtifactReaderCommon() = default;

	// Utilities
	IOSTOREUTILITIES_API FArchive* CreateFileReader(const TCHAR* Filename) override;
	IOSTOREUTILITIES_API bool IterateDirectoryRecursively(const TCHAR* Directory, IPlatformFile::FDirectoryVisitor& Visitor) override;
	IOSTOREUTILITIES_API void FindFiles(TArray<FString>& Result, const TCHAR* Filename, bool Files, bool Directories) override;
	IOSTOREUTILITIES_API void FindFiles(TArray<FString>& FoundFiles, const TCHAR* Directory, const TCHAR* FileExtension = nullptr) override;
};
