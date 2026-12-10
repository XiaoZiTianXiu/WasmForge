// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Commandlets/ResavePackagesCommandlet.h"
#include "FixupNeedsLoadForEditorGameCommandlet.generated.h"

UCLASS()
class UFixupNeedsLoadForEditorGameCommandlet : public UResavePackagesCommandlet
{
	GENERATED_BODY()

	/** Map of class names and their default NeedsLoadForEditorGame() return values. */
	TMap<FString, bool> ResaveClassNeedsLoadForEditorGameValues;

protected:

	//~ Begin UResavePackagesCommandlet Interface
	virtual int32 InitializeResaveParameters(const TArray<FString>& Tokens, TArray<FString>& MapPathNames) override;
	virtual void PerformPreloadOperations(FLinkerLoad* PackageLinker, bool& bSavePackage) override;
	//~ End UCommandlet Interface
};
