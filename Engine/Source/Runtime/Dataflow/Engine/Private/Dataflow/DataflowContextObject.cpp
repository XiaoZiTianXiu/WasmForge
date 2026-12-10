// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowContextObject.h"
#include "Dataflow/DataflowObjectInterface.h"
#include "Dataflow/DataflowContextEvaluator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowContextObject)


void UDataflowContextObject::EvaluateGraph(UE::Dataflow::FOnPostEvaluationFunction OnPostEvaluation)
{
	if (DataflowEvaluator)
	{
		DataflowEvaluator->Cancel();
	}
	if (DataflowContext)
	{
		DataflowEvaluator = DataflowContext->EvaluateGraph<UE::Dataflow::FDataflowTaskGraphEvaluator>(OnPostEvaluation);
		
	}
}

void UDataflowContextObject::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	UDataflowContextObject* This = CastChecked<UDataflowContextObject>(InThis);
	Collector.AddReferencedObject(This->SelectedNode);
	Super::AddReferencedObjects(InThis, Collector);
}

