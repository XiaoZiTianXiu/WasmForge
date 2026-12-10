// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NiagaraNodeFactory.h"
#include "NiagaraNodeReroute.h"
#include "SGraphNodeKnot.h"

class SNiagaraGraphNodeKnot : public SGraphNodeKnot
{
public:
	SLATE_BEGIN_ARGS(SNiagaraGraphNodeKnot) {}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, UNiagaraNodeReroute* InKnot)
	{
		SGraphNodeKnot::Construct(SGraphNodeKnot::FArguments(), InKnot);
		InKnot->OnVisualsChanged().AddSP(this, &SNiagaraGraphNodeKnot::HandleNiagaraNodeChanged);
	}

private:
	void HandleNiagaraNodeChanged(UNiagaraNode* InNode)
	{

		UpdateGraphNode();
	}
};

FNiagaraNodeFactory::~FNiagaraNodeFactory()
{
}

TSharedPtr<SGraphNode> FNiagaraNodeFactory::CreateNodeWidget(UEdGraphNode* InNode)
{
	if (UNiagaraNodeReroute* RerouteNode = Cast<UNiagaraNodeReroute>(InNode))
	{
		return SNew(SNiagaraGraphNodeKnot, RerouteNode);
	}

	return FGraphNodeFactory::CreateNodeWidget(InNode);
}
