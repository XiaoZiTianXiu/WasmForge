// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/CommonTypes.h"
#include "DataStorage/Queries/Types.h"
#include "Elements/Framework/TypedElementQueryCapabilities.h"
#include "Queries/QueryContextCapabilities/ContextEnvironment.h"

namespace UE::Editor::DataStorage::Queries
{
	struct FConstDirectContextEnvironment;
	struct FConstProcessorContextEnvironment;
	struct FDirectContextEnvironment;
	struct FProcessorContextEnvironment;

	class FCurrentBatchInfoContextCapability : public ImplementsContextCapability<CurrentBatchInfo>
	{
	public:
		static uint32 GetBatchRowCount(const IContextEnvironment& Environment);
		static FRowHandleArrayView GetBatchRowHandles(const IContextEnvironment& Environment);
		static bool CurrentBatchTableHasColumns(const IContextEnvironment& Environment, TConstArrayView<const UScriptStruct*> Columns);

		static bool CurrentBatchTableHasColumns(const FProcessorContextEnvironment& Environment, TConstArrayView<const UScriptStruct*> Columns);
		static const void* GetColumnBatchAddress(const FProcessorContextEnvironment& Environment, const UScriptStruct* ColumnType);
		static void* GetMutableColumnBatchAddress(FProcessorContextEnvironment& Environment, const UScriptStruct* ColumnType);

		static bool CurrentBatchTableHasColumns(const FConstProcessorContextEnvironment& Environment, TConstArrayView<const UScriptStruct*> Columns);
		static const void* GetColumnBatchAddress(const FConstProcessorContextEnvironment& Environment, const UScriptStruct* ColumnType);

		static const void* GetColumnBatchAddress(const FDirectContextEnvironment& Environment, const UScriptStruct* ColumnType);
		static void* GetMutableColumnBatchAddress(FDirectContextEnvironment& Environment, const UScriptStruct* ColumnType);

		static const void* GetColumnBatchAddress(const FConstDirectContextEnvironment& Environment, const UScriptStruct* ColumnType);
	};
} // namespace UE::Editor::DataStorage::Queries