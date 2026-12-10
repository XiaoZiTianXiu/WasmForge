// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "USDPregenWrapper.h"

#define UE_API USDPREGENWRAPPER_API

namespace UE::UsdPregen
{
	class FExtAssetDefinition;
	class FManifest;
	class FTargetUid;

	struct FManifestPayload;
	struct FManifestLoadResult;
	struct FManifestSaveResult;

	class IStoragePlugin
	{
	public:
		UE_API virtual ~IStoragePlugin();

		UE_API virtual FManifestLoadResult LoadManifestPayload(const FTargetUid& TargetUid) = 0;

		UE_API virtual FManifestSaveResult StoreManifestPayload(
			const FTargetUid& TargetUid,
			const FManifestPayload& Payload
		) = 0;

		UE_API virtual FManifestSaveResult PersistManifestPayload(const FTargetUid& TargetUid);

		UE_API virtual FManifestPayload SerializeManifest(const FManifest& Manifest) = 0;

		UE_API virtual FManifest DeserializeManifestPayload(const FManifestPayload& Payload) = 0;

		UE_API virtual FString GetNameForUAsset(
			const FTargetUid& TargetUid,
			const TArray<FExtAssetDefinition>& Definitions,
			const FString& AssetType
		) = 0;

		UE_API virtual FString GetPackageSubPathForUAsset(
			const FTargetUid& TargetUid,
			const TArray<FExtAssetDefinition>& Definitions,
			const FString& AssetType
		) = 0;

		UE_API virtual FString GetPathForManifest(const FTargetUid& TargetUid) = 0;

		UE_API static const FString& DefaultPackageSubPathTemplate();

		UE_API static FString ResolvePackageSubPathTemplate(
			const FString& Template,
			const FTargetUid& TargetUid,
			const TArray<FExtAssetDefinition>& Definitions,
			const FString& AssetType,
			const TMap<FString, FString>& ExtraSubstitutions = {}
		);
	};
}	 // namespace UE::UsdPregen

#undef UE_API
