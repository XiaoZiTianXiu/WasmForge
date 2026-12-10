// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CQTestObjects.h"

#include "Net/UnrealNetwork.h"

///////////////////////////////////////////////////////////////////////
// AIrisTestReplicatedActor

AIrisTestReplicatedActor::AIrisTestReplicatedActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, ReplicatedInt(0)
{
	bReplicates = true;
	bAlwaysRelevant = true;
}

void AIrisTestReplicatedActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AIrisTestReplicatedActor, ReplicatedInt);
}