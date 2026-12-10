// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "BuildPatchManifest.h"

class FBuildMergeManifests
{
public:
	/** Optional delegate called when a merged manifest file is written, providing the file path, MD5, and SHA1 hashes. */
	using FOnMergedManifestFileWritten = TFunction<void(const FString& /*FullFilePath*/, const FMD5Hash& /*MD5Hash*/, const FSHAHash& /*SHA1Hash*/)>;

	static bool MergeManifests(const FString& ManifestFilePathA, const FString& ManifestFilePathB, const FString& ManifestFilePathC, const FString& NewVersionString, const FString& SelectionDetailFilePath, const TMap<FGuid, TArray<uint8>>& AvailableEncryptionSecrets, const FOnMergedManifestFileWritten& OnFileWritten = nullptr, bool bInheritUnsetMetadataFromA = false);

	static IBuildManifestPtr MergeManifests(const IBuildManifestRef& ManifestA, const IBuildManifestRef& ManifestB, const FString& NewVersionString, const TSet<FString>& FilesFromA, const TSet<FString>& FilesFromB, bool bInheritUnsetMetadataFromA = false);

	static FBuildPatchAppManifestPtr MergeDeltaManifest(const FBuildPatchAppManifest& Manifest, const FBuildPatchAppManifest& Delta);
};
