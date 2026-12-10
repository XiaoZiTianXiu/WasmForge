// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterBubble.h"

#include "MassCharacterSubsystem.h"
#include "MassCharacterTypes.h"
#include "MassReplicationSubsystem.h"
#include "MassRepresentationFragments.h"
#include "MassSkinnedMeshRepresentationTypes.h"
#include "Net/UnrealNetwork.h"
#include "MassExecutionContext.h"

#if UE_REPLICATION_COMPILE_CLIENT_CODE
void FMassCharacterClientBubbleHandler::PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize)
{
	FDataHandlerPack HandlerPack;
	PostReplicatedAddHelper(AddedIndices, HandlerPack);
	SetupVisualizationForEntities(AddedIndices);
}
#endif //UE_REPLICATION_COMPILE_CLIENT_CODE

#if UE_REPLICATION_COMPILE_CLIENT_CODE
void FMassCharacterClientBubbleHandler::PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize)
{
	FDataHandlerPack HandlerPack;
	PostReplicatedChangeHelper(ChangedIndices, HandlerPack);
	SetupVisualizationForEntities(ChangedIndices);
}
#endif //UE_REPLICATION_COMPILE_CLIENT_CODE

#if UE_REPLICATION_COMPILE_CLIENT_CODE
void FMassCharacterClientBubbleHandler::PostReplicatedChangeEntity(const FMassEntityView& EntityView, const FReplicatedCharacterAgent& Item) const
{
	FDataHandlerPack HandlerPack;
	HandlerPack.SetModifiedEntityData(EntityView, Item);
}
#endif // UE_REPLICATION_COMPILE_CLIENT_CODE

#if UE_REPLICATION_COMPILE_CLIENT_CODE
void FMassCharacterClientBubbleHandler::SetupVisualizationForEntities(const TArrayView<int32> Indices) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UMassCharacterSubsystem* CharacterSubsystem = World->GetSubsystem<UMassCharacterSubsystem>();
	if (!CharacterSubsystem)
	{
		return;
	}

	FMassEntityManager& EntityManager = Serializer->GetEntityManagerChecked();
	UMassReplicationSubsystem* ReplicationSubsystem = Serializer->GetReplicationSubsystem();
	check(ReplicationSubsystem);

	for (int32 Idx : Indices)
	{
		const FMassCharacterFastArrayItem& Item = (*Agents)[Idx];
		const FMassReplicationEntityInfo* EntityInfo = ReplicationSubsystem->FindMassEntityInfo(Item.Agent.GetNetID());
		if (!EntityInfo || !EntityManager.IsEntityValid(EntityInfo->Entity))
		{
			continue;
		}

		FMassEntityView EntityView(EntityManager, EntityInfo->Entity);
		FMassCharacterVisualizationFragment& VisualizationFragment = EntityView.GetFragmentData<FMassCharacterVisualizationFragment>();

		if (VisualizationFragment.VisualizationHandle.IsValid() || !VisualizationFragment.VisualizationData.IsValid())
		{
			continue;
		}

		const UMassCharacterISKMDataAsset* ISKMData = Cast<UMassCharacterISKMDataAsset>(VisualizationFragment.VisualizationData.GetKeyData());
		FSkinnedMeshInstanceVisualizationDesc MeshDesc;
		if (CharacterSubsystem->MakeSkinnedMeshVisualizationDescFromDataAsset(ISKMData, MeshDesc))
		{
			FMassRepresentationFragment& RepresentationFragment = EntityView.GetFragmentData<FMassRepresentationFragment>();
			RepresentationFragment.SkinnedMeshDescHandle = CharacterSubsystem->FindOrAddSkinnedMeshVisualizationDesc(MeshDesc);
			VisualizationFragment.VisualizationHandle = RepresentationFragment.SkinnedMeshDescHandle;
		}
	}
}
#endif //UE_REPLICATION_COMPILE_CLIENT_CODE

AMassCharacterClientBubbleInfo::AMassCharacterClientBubbleInfo(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Serializers.Add(&CharacterSerializer);
}

void AMassCharacterClientBubbleInfo::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams SharedParams;
	SharedParams.bIsPushBased = true;

	// Technically, this doesn't need to be PushModel based because it's a FastArray and they ignore it.
	DOREPLIFETIME_WITH_PARAMS_FAST(AMassCharacterClientBubbleInfo, CharacterSerializer, SharedParams);
}
