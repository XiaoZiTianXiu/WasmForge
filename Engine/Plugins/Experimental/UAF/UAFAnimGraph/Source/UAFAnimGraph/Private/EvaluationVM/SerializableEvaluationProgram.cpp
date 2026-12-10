// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EvaluationVM/SerializableEvaluationProgram.h"
#include "EvaluationVM/EvaluationProgram.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SerializableEvaluationProgram)

FSerializableEvaluationProgram::FSerializableEvaluationProgram(const UE::UAF::FEvaluationProgram& Other)
{
	for (const TSharedPtr<FAnimNextEvaluationTask>& Task : Other.Tasks)
	{
		Tasks.Add(FInstancedStruct(Task->GetStruct()));
		Task->GetStruct()->CopyScriptStruct(Tasks.Last().GetMutableMemory(), &*Task);
	}
}
