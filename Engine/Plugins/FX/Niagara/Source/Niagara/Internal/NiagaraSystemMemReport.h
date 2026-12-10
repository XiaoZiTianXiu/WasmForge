// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UObject;
class UNiagaraSystem;

struct FNiagaraSystemMemReport
{
	enum class EReportType
	{
		Basic,
		Verbose,
		Max
	};

	struct FNode
	{
		explicit FNode(UObject* Object, uint32 InDepth);
		explicit FNode(FName CustomName, uint32 InDepth, uint32 ByteSize);

		FName	ObjectName;
		FName	ObjectClass;
		uint32	Depth = 0;
		uint64	ExclusiveSizeBytes = 0;
		uint64	InclusiveSizeBytes = 0;
	};

	NIAGARA_API void GenerateReport(EReportType ReportType, UNiagaraSystem* System);

	TConstArrayView<FNode> GetNodes() const { return Nodes; }
	uint64 GetDataInterfaceSizeBytes() const { return DataInterfaceSizeBytes; }

private:
	uint64 GatherResourceMemory(EReportType ReportType, UNiagaraSystem* OwningSystem, UObject* Object, uint32 Depth);

	TArray<FNode> Nodes;
	uint64 DataInterfaceSizeBytes = 0;
};
