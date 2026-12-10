// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "BlobHelperService.h"
#include <vector>

#define UE_API TEXTUREGRAPHENGINE_API

class BlobHasherService : public BlobHelperService
{
public:
									UE_API BlobHasherService();
	UE_API virtual							~BlobHasherService() override;

	UE_API virtual AsyncJobResultPtr		Tick() override;
	UE_API virtual void					Add(BlobRef BlobObj) override;
};

typedef std::shared_ptr<BlobHasherService>	BlobHasherServicePtr;
typedef std::weak_ptr<BlobHasherService>	BlobHasherServicePtrW;

#undef UE_API
