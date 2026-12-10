// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Serialization/PackageStore.h"

class FPackageStoreInternal
{
public:
	static void IterateBackends(FPackageStore& PackageStore, FVisitPackageStoreBackend&& Visit)
	{
		PackageStore.IterateBackends(MoveTemp(Visit));
	}

	static void IterateBackends(FVisitPackageStoreBackend&& Visit)
	{
		IterateBackends(FPackageStore::Get(), MoveTemp(Visit));
	}
};
