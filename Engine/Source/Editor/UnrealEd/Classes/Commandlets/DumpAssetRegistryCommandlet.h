// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Commandlets/Commandlet.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"

#include "DumpAssetRegistryCommandlet.generated.h"

UCLASS()
class UDumpAssetRegistryCommandlet: public UCommandlet
{
	GENERATED_UCLASS_BODY()

public:
	// Begin UCommandlet Interface
	virtual int32 Main(const FString& Params) override;
	// End UCommandlet Interface

private:
	bool TryParseArgs();
	bool TryDumpAssetRegistry();

	TArray<FString> FormattingArgs;
	int32 LinesPerPage = 0;
	bool bLowerCase = false;
	FString Path;
	FString OutDir;
};
