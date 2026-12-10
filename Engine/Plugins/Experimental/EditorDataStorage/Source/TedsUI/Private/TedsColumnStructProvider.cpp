// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsColumnStructProvider.h"

#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "UObject/Class.h"
#include "UObject/StructOnScope.h"

FTedsColumnStructProvider::FTedsColumnStructProvider(UE::Editor::DataStorage::ICoreProvider* InStorage, UE::Editor::DataStorage::RowHandle InRow, TWeakObjectPtr<const UScriptStruct> InColumnType)
	: Storage(InStorage), Row(InRow), ColumnType(InColumnType)
{
}

bool FTedsColumnStructProvider::IsValid() const
{
	return Storage && ColumnType.IsValid() && Storage->IsRowAssigned(Row);
}

const UStruct* FTedsColumnStructProvider::GetBaseStructure() const
{
	return ColumnType.Get();
}

void FTedsColumnStructProvider::GetInstances(TArray<TSharedPtr<FStructOnScope>>& OutInstances, const UStruct* ExpectedBaseStructure) const
{
	const UScriptStruct* StructType = ColumnType.Get();
	if (!Storage || !StructType)
	{
		return;
	}
	if (ExpectedBaseStructure && !StructType->IsChildOf(ExpectedBaseStructure))
	{
		return;
	}
	
	if (void* Data = Storage->GetColumnData(Row, StructType))
	{
		TSharedRef<FStructOnScope> NewInstance = MakeShared<FStructOnScope>(StructType, static_cast<uint8*>(Data));
		NewInstance->SetPackage(GetTransientPackage()); // Needed for FTexts to work as they use the package for localization.
		OutInstances.Add(MoveTemp(NewInstance));
	}
}
