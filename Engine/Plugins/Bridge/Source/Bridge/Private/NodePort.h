// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "Misc/Paths.h"

#include "NodePort.generated.h"

UCLASS()
class UNodePort :
	public UObject
{
	GENERATED_UCLASS_BODY()
public:
	FString PortFilePath = FPaths::Combine(FPaths::EnginePluginsDir(), TEXT("Bridge"), TEXT("ThirdParty"), TEXT("node_port.txt"));
	bool bIsNodeRunning;
	UFUNCTION()
		FString GetNodePort();

	UFUNCTION()
		bool IsNodeRunning();
};
