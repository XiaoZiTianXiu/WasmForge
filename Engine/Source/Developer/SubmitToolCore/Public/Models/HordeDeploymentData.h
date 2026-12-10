// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ObservableArray.h"
#include "HordeDeploymentData.generated.h"

USTRUCT()
struct FToolDeployment
{
	GENERATED_BODY()

	UPROPERTY()
	FString Id;

	UPROPERTY()
	FString Version;

	UPROPERTY()
	FString State;

	UPROPERTY()
	int Progress;

	UPROPERTY()
	FString StartedAt;

	UPROPERTY()
	FString Duration;

	UPROPERTY()
	FString RefName;

	UPROPERTY()
	FString Locator;
};

USTRUCT()
struct FDeploymentList
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FToolDeployment> Deployments;

};