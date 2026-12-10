// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "DataStorage/Scope/EditorDataScopeTypes.h"
#include "DataStorage/Handles.h"

class UScriptStruct;

namespace UE::Editor::DataStorage
{

class ICoreProvider;

class FScopeSystem
{
public:
	explicit FScopeSystem(ICoreProvider& InDataStorage);

	RowHandle AddScopeRow();
	RowHandle AddScopeRow(FStringView Label);
	RowHandle AddScopeRow(FStringView Label, RowHandle Parent);
	void RemoveScopeRow(RowHandle Row);
	void SetParentScope(RowHandle Child, RowHandle Parent);
	RowHandle GetParentScope(RowHandle Row);
	const void* GetScopeDataRaw(RowHandle Row, const UScriptStruct* ColumnType);
	Scope::FScopeDataVersion GetScopeDataVersion(RowHandle Row, const UScriptStruct* ColumnType);
	Scope::FScopeDataVersion SetScopeData(RowHandle Row, const UScriptStruct* ColumnType,
		ColumnCreationCallbackRef Initializer, ColumnCopyOrMoveCallback Relocator);
	bool RemoveScopeData(RowHandle Row, const UScriptStruct* ColumnType);
	TArray<const UScriptStruct*> GetAllVisibleScopeColumns(RowHandle Row);
	FHierarchyHandle GetScopeHierarchy();
	RowHandle GetRootScope() const;
	void InitRootScope();

private:
	TableHandle GetOrCreateScopeTable();

	ICoreProvider& DataStorage;
	RowHandle RootScopeRow = InvalidRowHandle;
};

} // namespace UE::Editor::DataStorage
