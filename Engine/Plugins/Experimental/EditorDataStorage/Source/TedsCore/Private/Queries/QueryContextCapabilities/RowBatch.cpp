// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Queries/QueryContextCapabilities/RowBatch.h"

#include "Queries/QueryContextCapabilities/TableCapabilities.h"
#include "Queries/DirectContextEnvironment.h"
#include "Queries/ProcessorContextEnvironment.h"
#include "TypedElementDatabase.h"
#include "TypedElementDatabaseEnvironment.h"
#include "TypedElementUtils.h"

namespace UE::Editor::DataStorage::Queries
{
	//
	// IContextEnvironment
	//

	uint32 FCurrentBatchInfoContextCapability::GetBatchRowCount(const IContextEnvironment& Environment)
	{
		return Environment.GetBatchRows().Num();
	}

	FRowHandleArrayView FCurrentBatchInfoContextCapability::GetBatchRowHandles(const IContextEnvironment& Environment)
	{
		return Environment.GetBatchRows();
	}

	bool FCurrentBatchInfoContextCapability::CurrentBatchTableHasColumns(
		const IContextEnvironment& Environment, TConstArrayView<const UScriptStruct*> Columns)
	{
		return FCurrentTableInfoContextCapability::CurrentTableHasColumns(Environment, Columns);
	}




	//
	// FProcessorContextEnvironment
	// 

	bool FCurrentBatchInfoContextCapability::CurrentBatchTableHasColumns(
		const FProcessorContextEnvironment& Environment, TConstArrayView<const UScriptStruct*> Columns)
	{
		return FCurrentTableInfoContextCapability::CurrentTableHasColumns(Environment, Columns);
	}

	const void* FCurrentBatchInfoContextCapability::GetColumnBatchAddress(
		const FProcessorContextEnvironment& Environment, const UScriptStruct* ColumnType)
	{
		checkf(UE::Mass::IsA<FMassFragment>(ColumnType), TEXT("Trying to retrieve a data pointer for column '%s' which doesn't have data."),
			ColumnType ? *ColumnType->GetName() : TEXT("<null>"));
		const uint8* Base = reinterpret_cast<const uint8*>(Environment.MassContext.GetFragmentView(ColumnType).GetData());
		return Environment.HasSubRange() ? Base + Environment.SubRangeStart * ColumnType->GetStructureSize() : Base;
	}

	void* FCurrentBatchInfoContextCapability::GetMutableColumnBatchAddress(
		FProcessorContextEnvironment& Environment, const UScriptStruct* ColumnType)
	{
		checkf(UE::Mass::IsA<FMassFragment>(ColumnType), TEXT("Trying to retrieve a data pointer for column '%s' which doesn't have data."),
			ColumnType ? *ColumnType->GetName() : TEXT("<null>"));
		uint8* Base = reinterpret_cast<uint8*>(Environment.MassContext.GetMutableFragmentView(ColumnType).GetData());
		return Environment.HasSubRange() ? Base + Environment.SubRangeStart * ColumnType->GetStructureSize() : Base;
	}



	//
	// FConstProcessorContextEnvironment
	// 

	bool FCurrentBatchInfoContextCapability::CurrentBatchTableHasColumns(
		const FConstProcessorContextEnvironment& Environment, TConstArrayView<const UScriptStruct*> Columns)
	{
		return FCurrentTableInfoContextCapability::CurrentTableHasColumns(Environment, Columns);
	}

	const void* FCurrentBatchInfoContextCapability::GetColumnBatchAddress(
		const FConstProcessorContextEnvironment& Environment, const UScriptStruct* ColumnType)
	{
		checkf(UE::Mass::IsA<FMassFragment>(ColumnType), TEXT("Trying to retrieve a data pointer for column '%s' which doesn't have data."),
			ColumnType ? *ColumnType->GetName() : TEXT("<null>"));
		const uint8* Base = reinterpret_cast<const uint8*>(Environment.MassContext.GetFragmentView(ColumnType).GetData());
		return Environment.HasSubRange() ? Base + Environment.SubRangeStart * ColumnType->GetStructureSize() : Base;
	}

	
	
	//
	// FDirectContextEnvironment
	//

	const void* FCurrentBatchInfoContextCapability::GetColumnBatchAddress(const FDirectContextEnvironment& Environment, const UScriptStruct* ColumnType)
	{
		checkf(UE::Mass::IsA<FMassFragment>(ColumnType), TEXT("Trying to retrieve a data pointer for column '%s' which doesn't have data."),
			ColumnType ? *ColumnType->GetName() : TEXT("<null>"));
		
		return !Environment.Rows.IsEmpty()
			? Environment.DirectContext->GetColumnData(*Environment.Rows.GetData(), ColumnType)
			: nullptr;
	}

	void* FCurrentBatchInfoContextCapability::GetMutableColumnBatchAddress(FDirectContextEnvironment& Environment, const UScriptStruct* ColumnType)
	{
		checkf(UE::Mass::IsA<FMassFragment>(ColumnType), TEXT("Trying to retrieve a data pointer for column '%s' which doesn't have data."),
			ColumnType ? *ColumnType->GetName() : TEXT("<null>"));
		return !Environment.Rows.IsEmpty()
			? Environment.DirectContext->GetColumnData(*Environment.Rows.GetData(), ColumnType)
			: nullptr;
	}


	//
	// FConstDirectContextEnvironment
	//

	const void* FCurrentBatchInfoContextCapability::GetColumnBatchAddress(const FConstDirectContextEnvironment& Environment, const UScriptStruct* ColumnType)
	{
		checkf(UE::Mass::IsA<FMassFragment>(ColumnType), TEXT("Trying to retrieve a data pointer for column '%s' which doesn't have data."),
			ColumnType ? *ColumnType->GetName() : TEXT("<null>"));
		return !Environment.Rows.IsEmpty()
			? Environment.DirectContext->GetColumnData(*Environment.Rows.GetData(), ColumnType)
			: nullptr;
	}
} // namespace UE::Editor::DataStorage::Queries
