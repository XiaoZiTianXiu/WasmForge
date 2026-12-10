// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Common/DataSizeProvider.h"
#include "BuildPatchManifest.h"
#include "Containers/ContainersFwd.h"

namespace BuildPatchServices
{
	class IChunkDataSizeProvider
		: public IDataSizeProvider
	{
	public:
		virtual void AddManifestData(FBuildPatchAppManifestPtr Manifest) = 0;
		virtual void AddManifestData(TConstArrayView<FBuildPatchAppManifestPtr> Manifests) = 0;
	};

	class FChunkDataSizeProviderFactory
	{
	public:
		static IChunkDataSizeProvider* Create(const TArray<FBuildPatchAppManifestPtr>& InitialManifests);
	};
}