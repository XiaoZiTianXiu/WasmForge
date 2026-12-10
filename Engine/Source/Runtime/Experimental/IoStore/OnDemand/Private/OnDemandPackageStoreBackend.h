// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IO/IoStatus.h"
#include "Serialization/PackageStore.h"
#include "Templates/SharedPointer.h"

struct FIoContainerHeader;
class FOnDemandIoStore;
using FSharedContainerHeader = TSharedPtr<FIoContainerHeader>;

namespace UE::IoStore
{

class IOnDemandPackageStoreBackend
	: public IPackageStoreBackend
{
public:
	virtual ~IOnDemandPackageStoreBackend() = default;

	virtual EPackageStoreEntryStatus GetPackageStoreEntryInternal(FPackageId PackageId, FPackageStoreEntry& Out) = 0;
	virtual void NeedsUpdate() = 0;
};

TSharedPtr<IOnDemandPackageStoreBackend> MakeOnDemandPackageStoreBackend(TWeakPtr<FOnDemandIoStore> OnDemandIoStore);

} // namespace UE::IoStore
