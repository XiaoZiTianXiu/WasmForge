// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraOverviewGraphNodeFactory.h"
#include "NiagaraOverviewNode.h"
#include "SNiagaraOverviewStackNode.h"

TSharedPtr<SGraphNode> FNiagaraOverviewGraphNodeFactory::CreateNodeWidget(UEdGraphNode* InNode)
{
	UNiagaraOverviewNode* OverviewNode = Cast<UNiagaraOverviewNode>(InNode);
	if (OverviewNode != nullptr)
	{
		return SNew(SNiagaraOverviewStackNode, OverviewNode);
	}
	else
	{
		return FGraphNodeFactory::CreateNodeWidget(InNode);
	}
}