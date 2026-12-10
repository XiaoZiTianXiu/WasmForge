// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodeGen/Dom/WebAPICodeGenBase.h"
#include "UObject/NameTypes.h"

FWebAPICodeGenBase::FWebAPICodeGenBase()
{
	Specifiers.Add(TEXT("BlueprintType"), TEXT(""));
	Metadata.Add(TEXT("DisplayName"), GetName(true));
}

void FWebAPICodeGenBase::SetModule(const FString& InModule)
{
	Module = InModule;
}

// Wraps the Array overload
void FWebAPICodeGenBase::GetIncludePaths(TSet<FString>& OutIncludePaths) const
{
	TArray<FString> IncludePathsArray;
	GetIncludePaths(IncludePathsArray);
	OutIncludePaths.Append(IncludePathsArray);
}

const FName& FWebAPICodeGenBase::GetTypeName()
{
	static const FName None = NAME_None;
	return None;
}
