// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "Factories/WebAPIOpenAPIFactoryBase.h"
#include "WebAPIOpenAPIFactory.generated.h"

class FWebAPIOpenAPIProvider;

UCLASS()
class WEBAPIOPENAPI_API UWebAPIOpenAPIAssetData : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FString FileContents;
};

/** Handles importing for OpenAPI V2 files. */
UCLASS()
class WEBAPIOPENAPI_API UWebAPIOpenAPIFactory
	: public UWebAPIOpenAPIFactoryBase
{
	GENERATED_BODY()

public:
	UWebAPIOpenAPIFactory();

	virtual bool CanImportWebAPI(const FString& InFileName, const FString& InFileContents) override;
	virtual TFuture<bool> ImportWebAPI(UWebAPIDefinition* InDefinition, const FString& InFileName, const FString& InFileContents) override;

protected:
	TSharedPtr<FWebAPIOpenAPIProvider> Provider;
};
