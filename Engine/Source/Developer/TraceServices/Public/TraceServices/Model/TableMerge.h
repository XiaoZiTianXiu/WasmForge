// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "TraceServices/Containers/Tables.h"

class FTokenizedMessage;

namespace TraceServices
{
enum class ETableDiffResult : uint32
{
	ESuccess = 0,
	EFail = 1,
};

struct FTableDiffCallbackParams
{
	ETableDiffResult Result;
	TSharedPtr<IUntypedTable> Table;
	TArray<TSharedRef<FTokenizedMessage>> Messages;
};

class FTableMergeService
{
public:
	typedef TFunction<void(TSharedPtr<FTableDiffCallbackParams>)> TableDiffCallback;

	TRACESERVICES_API static void MergeTables(const TSharedPtr<IUntypedTable>& TableA, const TSharedPtr<IUntypedTable>& TableB, TableDiffCallback InCallback);
};
} // namespace TraceServices
