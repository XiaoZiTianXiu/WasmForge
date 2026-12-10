// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Future.h"
#include "Factories/WebAPIDefinitionFactory.h"

#include "WebAPIOpenAPIFactoryBase.generated.h"

/** Common base factory between Swagger and OpenAPI factories. */
UCLASS(Abstract)
class UWebAPIOpenAPIFactoryBase
	: public UWebAPIDefinitionFactory
{
	GENERATED_BODY()

public:
	UWebAPIOpenAPIFactoryBase();

	virtual TFuture<bool> ImportWebAPI(UWebAPIDefinition* InDefinition, const FString& InFileName, const FString& InFileContents) override
	PURE_VIRTUAL(UWebAPIOpenAPIFactoryBase::ImportWebAPI, return MakeFulfilledPromise<bool>(false).GetFuture();)
	
	virtual bool IsValidFileExtension(const FString& InFileExtension) const override;

protected:
	static const FName JsonFileType;
	static const FName YamlFileType;
};
