// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "PackedLevelActor/PackedLevelActorTypes.h"
#include "PackedLevelActor/IPackedLevelActorBuilder.h"
#include "ISMPartition/ISMComponentDescriptor.h"

class UStaticMeshComponent;

class FPackedLevelActorISMBuilder : public IPackedLevelActorBuilder
{
public:
	FPackedLevelActorISMBuilder(FPackedLevelActorBuilder& InOwner)
		: IPackedLevelActorBuilder(InOwner){}

	static FPackedLevelActorBuilderID BuilderID;

	virtual FPackedLevelActorBuilderID GetID() const override;
	virtual void GetPackClusters(FPackedLevelActorBuilderContext& InContext, AActor* InActor) const override;
	virtual uint32 PackActors(FPackedLevelActorBuilderContext& InContext, const FPackedLevelActorBuilderClusterID& InClusterID, const TArray<UActorComponent*>& InComponents) const override;
};

class FPackedLevelActorISMBuilderCluster : public FPackedLevelActorBuilderCluster
{
public:
	FPackedLevelActorISMBuilderCluster(FPackedLevelActorBuilderID InBuilderID, UStaticMeshComponent* InComponent);

	virtual bool Equals(const FPackedLevelActorBuilderCluster& InOther) const override;
	virtual uint32 ComputeHash() const override;

	FISMComponentDescriptor ISMDescriptor;
};

#endif