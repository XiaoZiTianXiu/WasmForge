// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebAPIOpenAPIFactoryBase.h"

#define LOCTEXT_NAMESPACE "WebAPIOpenAPIFactoryBase"

const FName UWebAPIOpenAPIFactoryBase::JsonFileType = FName(TEXT("json"));
const FName UWebAPIOpenAPIFactoryBase::YamlFileType = FName(TEXT("yaml"));

UWebAPIOpenAPIFactoryBase::UWebAPIOpenAPIFactoryBase()
{
	Formats.Add(TEXT("json;JavaScript Object Notation"));
}

bool UWebAPIOpenAPIFactoryBase::IsValidFileExtension(const FString& InFileExtension) const
{
	return InFileExtension.Equals(JsonFileType.ToString(), ESearchCase::IgnoreCase);
}

#undef LOCTEXT_NAMESPACE
