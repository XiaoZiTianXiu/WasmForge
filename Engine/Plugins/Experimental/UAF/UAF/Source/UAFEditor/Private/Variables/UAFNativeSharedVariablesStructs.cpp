// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFNativeSharedVariablesStructs.h"

#include "StructUtils/UserDefinedStruct.h"
#include "StructViewerFilter.h"

namespace UE::UAF::Editor
{

namespace Private
{

class FNativeSharedVariablesStructFilter : public IStructViewerFilter
{
public:
	explicit FNativeSharedVariablesStructFilter(TArray<FSoftObjectPath>&& InExcludedStructs)
		: ExcludedStructs(MoveTemp(InExcludedStructs))
	{
	}

	virtual bool IsStructAllowed(const FStructViewerInitializationOptions& InInitOptions, const UScriptStruct* InStruct, TSharedRef<FStructViewerFilterFuncs> InFilterFuncs) override
	{
		return IsPickableNativeSharedVariablesStruct(InStruct) && !ExcludedStructs.Contains(FSoftObjectPath(InStruct));
	}

	// Native structs are always loaded, so an unloaded struct is user-defined
	virtual bool IsUnloadedStructAllowed(const FStructViewerInitializationOptions& InInitOptions, const FSoftObjectPath& InStructPath, TSharedRef<FStructViewerFilterFuncs> InFilterFuncs) override
	{
		return false;
	}

private:
	TArray<FSoftObjectPath> ExcludedStructs;
};

}

bool IsPickableNativeSharedVariablesStruct(const UScriptStruct* InStruct)
{
	return InStruct != nullptr && !InStruct->IsA<UUserDefinedStruct>() && InStruct->HasMetaData(TEXT("BlueprintType")) && !InStruct->HasMetaData(TEXT("Hidden"));
}

TSharedRef<IStructViewerFilter> MakeNativeSharedVariablesStructFilter(TArray<FSoftObjectPath> InExcludedStructs)
{
	return MakeShared<Private::FNativeSharedVariablesStructFilter>(MoveTemp(InExcludedStructs));
}

}
