// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Containers/ContainersFwd.h"

namespace BuildPatchServices
{
	class IDataSizeProvider
	{
	public:
		virtual ~IDataSizeProvider() = default;

		virtual uint64 GetDownloadSize(const FString& Uri) const = 0;
		virtual void GetDownloadSize(TConstArrayView<FString> InUris, TArray<uint64>& OutSizes) const = 0;
	};
}
