// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2E/MTFRoles.h"

#include "MTFInProcessRoles.generated.h"

class UGameInstance;

UCLASS(MinimalAPI)
class UMTFServerRole_InProcess : public UMTFServerRole
{
	GENERATED_BODY()

public:
	// GI is stable across seamless travel; cached UWorld would go stale.
	UPROPERTY(Transient)
	TWeakObjectPtr<UGameInstance> GameInstance;

	MODULARTESTFRAMEWORK_API virtual UWorld* GetHandlerWorld() const override;

	MODULARTESTFRAMEWORK_API virtual bool IsReady() const override;
};

UCLASS(MinimalAPI)
class UMTFClientRole_InProcess : public UMTFClientRole
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	TWeakObjectPtr<UGameInstance> GameInstance;

	MODULARTESTFRAMEWORK_API virtual UWorld* GetHandlerWorld() const override;

	MODULARTESTFRAMEWORK_API virtual bool Connect(UMTFServerRole* Server) override;
	MODULARTESTFRAMEWORK_API virtual bool Disconnect() override;
	MODULARTESTFRAMEWORK_API virtual bool IsConnected() const override;
};
