// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "PythonOnlineDocsCommandlet.generated.h"

/**
 * Minimal commandlet to format and write Python API online docs.
 * Can be passed the following flags to filter which types are included in the docs:
 *	-IncludeEngine
 *	-IncludeEnterprise
 *	-IncludeInternal
 *	-IncludeProject
 */
UCLASS()
class UPythonOnlineDocsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	/** Default constructor. */
	UPythonOnlineDocsCommandlet();

	//~ Begin UCommandlet Interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet Interface
};
