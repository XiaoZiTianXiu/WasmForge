// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Hash/PCGGraphHashContext.h"

#if WITH_EDITOR

#include "PCGEdge.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"

FPCGGraphHashContext::FPCGGraphHashContext(UPCGGraphInterface* InGraph)
	: FPCGObjectHashContext(InGraph)
{
	check(InGraph);
	InGraph->OnGraphChangedDelegate.AddRaw(this, &FPCGGraphHashContext::OnGraphChanged);
	AddHashPolicy(new FPCGObjectHashPolicyPCGNoHash());
}

FPCGGraphHashContext::~FPCGGraphHashContext()
{
	if (UPCGGraphInterface* Graph = GetObject<UPCGGraphInterface>())
	{
		Graph->OnGraphChangedDelegate.RemoveAll(this);
	}
}

void FPCGGraphHashContext::OnGraphChanged(UPCGGraphInterface* InGraph, EPCGChangeType ChangeType)
{
	ensure(InGraph == GetObject<UPCGGraphInterface>());
	// could probably filter out some changes
	OnChanged().Execute();
}

FPCGObjectHashContext* FPCGGraphHashContext::MakeInstance(UObject* InObject)
{
	return new FPCGGraphHashContext(CastChecked<UPCGGraphInterface>(InObject));
}

#endif // WITH_EDITOR