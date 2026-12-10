// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WorldPartition/ErrorHandling/WorldPartitionStreamingGenerationCheckMessageErrorHandler.h"

#if WITH_EDITOR
#include "Logging/TokenizedMessage.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "WorldPartition/DataLayer/DataLayerInstanceWithAsset.h"
#include "WorldPartition/HLOD/HLODLayer.h"
#include "WorldPartition/WorldPartitionActorDescInstanceViewInterface.h"

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidRuntimeGrid(const IWorldPartitionActorDescInstanceView& ActorDescView, FName GridName)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidRuntimeGrid, &ActorDescView);
	ITokenizedMessageErrorHandler::OnInvalidRuntimeGrid(ActorDescView, GridName);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidReference(const IWorldPartitionActorDescInstanceView& ActorDescView, const FGuid& ReferenceGuid, IWorldPartitionActorDescInstanceView* ReferenceActorDescView)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidReference, &ActorDescView, ReferenceActorDescView);
	PendingMessage.ReferencedActorGuid = ReferenceGuid;
	ITokenizedMessageErrorHandler::OnInvalidReference(ActorDescView, ReferenceGuid, ReferenceActorDescView);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidReferenceGridPlacement(const IWorldPartitionActorDescInstanceView& ActorDescView, const IWorldPartitionActorDescInstanceView& ReferenceActorDescView)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidReferenceGridPlacement, &ActorDescView, &ReferenceActorDescView);
	ITokenizedMessageErrorHandler::OnInvalidReferenceGridPlacement(ActorDescView, ReferenceActorDescView);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidReferenceDataLayers(const IWorldPartitionActorDescInstanceView& ActorDescView, const IWorldPartitionActorDescInstanceView& ReferenceActorDescView, EDataLayerInvalidReason Reason)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidReferenceDataLayers, &ActorDescView, &ReferenceActorDescView);
	ITokenizedMessageErrorHandler::OnInvalidReferenceDataLayers(ActorDescView, ReferenceActorDescView, Reason);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidWorldReference(const IWorldPartitionActorDescInstanceView& ActorDescView, EWorldReferenceInvalidReason Reason)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidWorldReference, &ActorDescView);
	ITokenizedMessageErrorHandler::OnInvalidWorldReference(ActorDescView, Reason);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidReferenceRuntimeGrid(const IWorldPartitionActorDescInstanceView& ActorDescView, const IWorldPartitionActorDescInstanceView& ReferenceActorDescView)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidReferenceRuntimeGrid, &ActorDescView, &ReferenceActorDescView);
	ITokenizedMessageErrorHandler::OnInvalidReferenceRuntimeGrid(ActorDescView, ReferenceActorDescView);
}

void FStreamingGenerationCheckMessageErrorHandler::OnDataLayersLoadFilterMismatch(const IWorldPartitionActorDescInstanceView& ActorDescView)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::DataLayersLoadFilterMismatch, &ActorDescView);
	ITokenizedMessageErrorHandler::OnDataLayersLoadFilterMismatch(ActorDescView);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidReferenceDataLayerAsset(const UDataLayerInstanceWithAsset* DataLayerInstance)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidReferenceDataLayerAsset);
	PendingMessage.ObjectPath = FSoftObjectPath(DataLayerInstance);
	ITokenizedMessageErrorHandler::OnInvalidReferenceDataLayerAsset(DataLayerInstance);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidDataLayerAssetType(const UDataLayerInstanceWithAsset* DataLayerInstance, const UDataLayerAsset* DataLayerAsset)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidDataLayerAssetType);
	PendingMessage.ObjectPath = FSoftObjectPath(DataLayerInstance);
	ITokenizedMessageErrorHandler::OnInvalidDataLayerAssetType(DataLayerInstance, DataLayerAsset);
}

void FStreamingGenerationCheckMessageErrorHandler::OnDataLayerHierarchyTypeMismatch(const UDataLayerInstance* DataLayerInstance, const UDataLayerInstance* Parent, EDataLayerHierarchyInvalidReason Reason)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::DataLayerHierarchyTypeMismatch);
	PendingMessage.ObjectPath = FSoftObjectPath(DataLayerInstance);
	ITokenizedMessageErrorHandler::OnDataLayerHierarchyTypeMismatch(DataLayerInstance, Parent, Reason);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidWorldDataLayersReference(const AWorldDataLayers* WorldDataLayers, const UDataLayerInstance* DataLayerInstance, const FText& Reason)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidWorldDataLayersReference);
	PendingMessage.ObjectPath = FSoftObjectPath(DataLayerInstance);
	ITokenizedMessageErrorHandler::OnInvalidWorldDataLayersReference(WorldDataLayers, DataLayerInstance, Reason);
}

void FStreamingGenerationCheckMessageErrorHandler::OnDataLayerAssetConflict(const UDataLayerInstanceWithAsset* DataLayerInstance, const UDataLayerInstanceWithAsset* ConflictingDataLayerInstance)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::DataLayerAssetConflict);
	PendingMessage.ObjectPath = FSoftObjectPath(DataLayerInstance);
	ITokenizedMessageErrorHandler::OnDataLayerAssetConflict(DataLayerInstance, ConflictingDataLayerInstance);
}

void FStreamingGenerationCheckMessageErrorHandler::OnActorNeedsResave(const IWorldPartitionActorDescInstanceView& ActorDescView)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::ActorNeedsResave, &ActorDescView);
	ITokenizedMessageErrorHandler::OnActorNeedsResave(ActorDescView);
}

void FStreamingGenerationCheckMessageErrorHandler::OnLevelInstanceInvalidWorldAsset(const IWorldPartitionActorDescInstanceView& ActorDescView, FName WorldAsset, ELevelInstanceInvalidReason Reason)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::LevelInstanceInvalidWorldAsset, &ActorDescView);
	ITokenizedMessageErrorHandler::OnLevelInstanceInvalidWorldAsset(ActorDescView, WorldAsset, Reason);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidActorFilterReference(const IWorldPartitionActorDescInstanceView& ActorDescView, const IWorldPartitionActorDescInstanceView& ReferenceActorDescView)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidActorFilterReference, &ActorDescView, &ReferenceActorDescView);
	ITokenizedMessageErrorHandler::OnInvalidActorFilterReference(ActorDescView, ReferenceActorDescView);
}

void FStreamingGenerationCheckMessageErrorHandler::OnInvalidHLODLayer(const IWorldPartitionActorDescInstanceView& ActorDescView)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::InvalidHLODLayer, &ActorDescView);
	ITokenizedMessageErrorHandler::OnInvalidHLODLayer(ActorDescView);
}

void FStreamingGenerationCheckMessageErrorHandler::OnUnsupportedHLODLayer(const IWorldPartitionActorDescInstanceView& ActorDescView, const UHLODLayer* HLODLayer, EHLODLayerUnsupportedReason Reason)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::UnsupportedHLODLayer, &ActorDescView);
	PendingMessage.ObjectPath = FSoftObjectPath(HLODLayer);
	ITokenizedMessageErrorHandler::OnUnsupportedHLODLayer(ActorDescView, HLODLayer, Reason);
}

void FStreamingGenerationCheckMessageErrorHandler::OnRejectedActorDescViewMutator(const IWorldPartitionActorDescInstanceView& ActorDescView, const FActorDescViewMutator& RejectedOverrides, EActorDescViewMutatorRejectedReason Reason)
{
	SetPendingMessage(EWorldPartitionCheckErrorType::RejectedActorDescViewMutator, &ActorDescView);
	ITokenizedMessageErrorHandler::OnRejectedActorDescViewMutator(ActorDescView, RejectedOverrides, Reason);
}

void FStreamingGenerationCheckMessageErrorHandler::HandleTokenizedMessage(TSharedRef<FTokenizedMessage>&& ErrorMessage)
{
	FWorldPartitionCheckMessage& Message = Messages.Add_GetRef(PendingMessage);

	// Same text as the Map Check entry, minus its severity and documentation tokens
	TArray<FString> MessageParts;
	for (const TSharedRef<IMessageToken>& MessageToken : ErrorMessage->GetMessageTokens())
	{
		const EMessageToken::Type TokenType = MessageToken->GetType();
		FString TokenText = MessageToken->ToText().ToString().TrimStartAndEnd();
		if ((TokenType != EMessageToken::Severity) && (TokenType != EMessageToken::Documentation) && !TokenText.IsEmpty())
		{
			MessageParts.Add(MoveTemp(TokenText));
		}
	}
	Message.Message = FString::Join(MessageParts, TEXT(" "));

	switch (ErrorMessage->GetSeverity())
	{
	case EMessageSeverity::Error:
		Message.Severity = EWorldPartitionCheckSeverity::Error;
		break;
	case EMessageSeverity::Warning:
	case EMessageSeverity::PerformanceWarning:
		Message.Severity = EWorldPartitionCheckSeverity::Warning;
		break;
	default:
		Message.Severity = EWorldPartitionCheckSeverity::Info;
		break;
	}
}

void FStreamingGenerationCheckMessageErrorHandler::SetPendingMessage(EWorldPartitionCheckErrorType ErrorType, const IWorldPartitionActorDescInstanceView* ActorDescView, const IWorldPartitionActorDescInstanceView* ReferenceActorDescView)
{
	PendingMessage = FWorldPartitionCheckMessage();
	PendingMessage.ErrorType = ErrorType;
	if (ActorDescView)
	{
		PendingMessage.ActorGuid = ActorDescView->GetGuid();
		PendingMessage.ActorPath = ActorDescView->GetActorSoftPath();
		PendingMessage.ActorPackage = ActorDescView->GetActorPackage();
	}
	if (ReferenceActorDescView)
	{
		PendingMessage.ReferencedActorGuid = ReferenceActorDescView->GetGuid();
		PendingMessage.ReferencedActorPath = ReferenceActorDescView->GetActorSoftPath();
	}
}
#endif
