// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IStructureDataProvider.h"

#include "DataStorage/Handles.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class UScriptStruct;
class FStructOnScope;

namespace UE::Editor::DataStorage
{
	class ICoreProvider;
}

/**
 * IStructureDataProvider that re-resolves the TEDS column pointer on every access so
 * PropertyEditor handles stay bound to the row identity, not a cached memory address.
 *
 * Necessary because TEDS can relocate a row to a different archetype (e.g. when
 * FTypedElementSyncBackToWorldTag is added and later removed by the cleanup processor)
 */
class FTedsColumnStructProvider : public IStructureDataProvider
{
public:
	FTedsColumnStructProvider(UE::Editor::DataStorage::ICoreProvider* InStorage, UE::Editor::DataStorage::RowHandle InRow, TWeakObjectPtr<const UScriptStruct> InColumnType);

	//~ Begin IStructureDataProvider Interface
	virtual bool IsValid() const override;
	virtual const UStruct* GetBaseStructure() const override;
	virtual void GetInstances(TArray<TSharedPtr<FStructOnScope>>& OutInstances, const UStruct* ExpectedBaseStructure) const override;
	//~ End IStructureDataProvider Interface

private:
	UE::Editor::DataStorage::ICoreProvider* Storage = nullptr;
	UE::Editor::DataStorage::RowHandle Row = UE::Editor::DataStorage::InvalidRowHandle;
	TWeakObjectPtr<const UScriptStruct> ColumnType;
};
