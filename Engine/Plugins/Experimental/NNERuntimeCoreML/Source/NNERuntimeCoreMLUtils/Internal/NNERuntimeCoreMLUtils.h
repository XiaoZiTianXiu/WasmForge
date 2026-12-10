// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"

namespace UE::NNERuntimeCoreML
{
	NNERUNTIMECOREMLUTILS_API bool LoadDirectoryToArray(TArray64<uint8>& Result, const FString& Path);

	NNERUNTIMECOREMLUTILS_API bool SaveArrayToDirectory(TConstArrayView64<uint8> Data, const TCHAR* Path);
};