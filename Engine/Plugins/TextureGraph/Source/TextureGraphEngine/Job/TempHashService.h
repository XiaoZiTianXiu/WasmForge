// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "IdleService.h"
#include <vector>

#define UE_API TEXTUREGRAPHENGINE_API

class TempHashService : public IdleService
{
protected:
	FCriticalSection				HashesMutex;			/// Mutex for the hashes
	std::vector<CHashPtr>			Hashes;					/// The hashes that we're waiting to resolve

public:
									UE_API TempHashService();
	UE_API virtual							~TempHashService() override;

	UE_API virtual AsyncJobResultPtr		Tick() override;
	UE_API virtual void					Stop() override;

	UE_API void							Add(CHashPtr HashValue);
};

typedef std::shared_ptr<TempHashService>	TempHashServicePtr;
typedef std::weak_ptr<TempHashService>		TempHashServicePtrW;

#undef UE_API
