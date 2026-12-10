// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFramework/PlayerMuteList.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "EngineLogs.h"
#include "HAL/PlatformTime.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PlayerMuteList)

constexpr EVoiceBlockReasons ClientVisibleVoiceFilterReasons = EVoiceBlockReasons::Muted | EVoiceBlockReasons::Gameplay | EVoiceBlockReasons::Blocked;

namespace
{
	// Throttled log for an id with no usable V1 net id (e.g. V2/FAccountId); rate limited so a bad caller cannot flood the log
	void LogRejectedMuteListId(const TCHAR* CallerName)
	{
		static double LastLogSeconds = 0.0;
		const double NowSeconds = FPlatformTime::Seconds();
		if (NowSeconds - LastLogSeconds > 5.0)
		{
			LastLogSeconds = NowSeconds;
			UE_LOGF(LogNet, Warning, "FPlayerMuteList::%ls ignored a unique id with no usable V1 net id", CallerName);
		}
	}

	// Resolve the V1 net id the mute map is keyed by, without calling GetUniqueNetId() on a non-V1
	// wrapper. A V2/FAccountId id has no V1 net id (GetV1() would fire a non-fatal ensure(IsV1())),
	// so gate on IsV1() first and let a V2 id resolve to null for the guards below to reject.
	FUniqueNetIdPtr GetMuteKeyId(const FUniqueNetIdRepl& Id)
	{
		return Id.IsV1() ? Id.GetUniqueNetId() : nullptr;
	}
}

FString LexToString(const EVoiceBlockReasons& Reason)
{
	FString Result;
	for (EVoiceBlockReasons BlockFlag : TEnumRange<EVoiceBlockReasons>())
	{
		if (EnumHasAnyFlags(Reason, BlockFlag))
		{
			if (!Result.IsEmpty())
			{
				Result += TEXT("|");
			}

			switch (Reason)
			{
			case EVoiceBlockReasons::None:
				Result += TEXT("NONE");
				break;
			case EVoiceBlockReasons::Muted:
				Result += TEXT("MUTED");
				break;
			case EVoiceBlockReasons::Gameplay:
				Result += TEXT("GAMEPLAY");
				break;
			case EVoiceBlockReasons::Blocked:
				Result += TEXT("BLOCKED");
				break;
			case EVoiceBlockReasons::BlockedBy:
				Result += TEXT("BLOCKED BY");
				break;
			default:
				ensureMsgf(false, TEXT("Invalid reason: %u"), static_cast<uint8>(Reason));
				Result += TEXT("invalid");
			}
		}
	}

	return Result;
}

bool FPlayerMuteList::AddVoiceBlockReason(const FUniqueNetIdPtr& PlayerId, EVoiceBlockReasons VoiceBlockReason)
{
	check(VoiceBlockReason != EVoiceBlockReasons::None);

	// A V2/FAccountId id resolves to a null V1 id here; reject before ToSharedRef() to avoid crashing the server
	if (!PlayerId.IsValid())
	{
		LogRejectedMuteListId(TEXT("AddVoiceBlockReason"));
		return false;
	}

	EVoiceBlockReasons& BlockReasons = VoicePacketFilterMap.FindOrAdd(PlayerId.ToSharedRef());
	const EVoiceBlockReasons OldBlockReasons = BlockReasons;
	EnumAddFlags(BlockReasons, VoiceBlockReason);
	
	return (OldBlockReasons & ClientVisibleVoiceFilterReasons) == EVoiceBlockReasons::None && 
		VoiceBlockReason != EVoiceBlockReasons::BlockedBy;
}

bool FPlayerMuteList::RemoveVoiceBlockReason(const FUniqueNetIdPtr& PlayerId, EVoiceBlockReasons VoiceBlockReason)
{
	check(VoiceBlockReason != EVoiceBlockReasons::None);

	// A V2/FAccountId id resolves to a null V1 id here; reject before ToSharedRef() to avoid crashing the server
	if (!PlayerId.IsValid())
	{
		LogRejectedMuteListId(TEXT("RemoveVoiceBlockReason"));
		return false;
	}

	if (EVoiceBlockReasons* BlockReasons = VoicePacketFilterMap.Find(PlayerId.ToSharedRef()))
	{
		const EVoiceBlockReasons OldBlockReasons = *BlockReasons;
		EnumRemoveFlags(*BlockReasons, VoiceBlockReason);

		return (OldBlockReasons & ClientVisibleVoiceFilterReasons) != EVoiceBlockReasons::None && 
			(*BlockReasons & ClientVisibleVoiceFilterReasons) == EVoiceBlockReasons::None;
	}

	return false;
}

void FPlayerMuteList::ServerMutePlayer(APlayerController* OwningPC, const FUniqueNetIdRepl& MuteId)
{
	// Reject a client id with no usable V1 net id (e.g. a V2/FAccountId) up front, before it reaches
	// GetUniqueNetId(), so a crafted RPC cannot fire ensure(IsV1()) or crash the server at the sink.
	const FUniqueNetIdPtr MuteNetId = GetMuteKeyId(MuteId);
	if (!MuteNetId.IsValid())
	{
		LogRejectedMuteListId(TEXT("ServerMutePlayer"));
		return;
	}

	// Add explicit mute to reasons to block comms.
	if (AddVoiceBlockReason(MuteNetId, EVoiceBlockReasons::Muted))
	{
		// This is the first reason added, so we transitioned unmuted -> muted. Replicate mute state to client
		OwningPC->ClientMutePlayer(MuteId);
	}
}

void FPlayerMuteList::ServerUnmutePlayer(APlayerController* OwningPC, const FUniqueNetIdRepl& UnmuteId)
{
	const FUniqueNetIdPtr UnmuteNetId = GetMuteKeyId(UnmuteId);
	if (!UnmuteNetId.IsValid())
	{
		LogRejectedMuteListId(TEXT("ServerUnmutePlayer"));
		return;
	}

	// Remove explicit mute from reasons to block comms.
	if (RemoveVoiceBlockReason(UnmuteNetId, EVoiceBlockReasons::Muted))
	{
		// We removed the last flag, transitioning from muted -> unmuted. Replicate mute state to client.
		OwningPC->ClientUnmutePlayer(UnmuteId);
	}
}

void FPlayerMuteList::GameplayMutePlayer(APlayerController* OwningPC, const FUniqueNetIdRepl& MuteId)
{
	// Add gameplay to the list of reasons to block comms.
	if (AddVoiceBlockReason(GetMuteKeyId(MuteId), EVoiceBlockReasons::Gameplay))
	{
		// This is the first reason added, so we transitioned unmuted -> muted. Replicate mute state to client
		OwningPC->ClientMutePlayer(MuteId);
	}
}

void FPlayerMuteList::GameplayUnmutePlayer(APlayerController* OwningPC, const FUniqueNetIdRepl& UnmuteId)
{
	// Remove gameplay from the list of reasons to block comms.
	if (RemoveVoiceBlockReason(GetMuteKeyId(UnmuteId), EVoiceBlockReasons::Gameplay))
	{
		// This is the first reason added, so we transitioned unmuted -> muted. Tell the other PC to mute this one.
		OwningPC->ClientUnmutePlayer(UnmuteId);
	}
}

void FPlayerMuteList::GameplayUnmuteAllPlayers(APlayerController* OwningPC)
{
	TArray<FUniqueNetIdRepl> PlayersToUnmute;

	for (TTuple<FUniqueNetIdRef, EVoiceBlockReasons>& PacketFilterEntry : VoicePacketFilterMap)
	{
		if (RemoveVoiceBlockReason(PacketFilterEntry.Key, EVoiceBlockReasons::Gameplay))
		{
			// If there's no reason left to block comms, add it to the array of ids to unmute.
			PlayersToUnmute.Add(PacketFilterEntry.Key);
		}
	}

	if (PlayersToUnmute.Num() > 0)
	{
		// Now process all unmutes on the client
		OwningPC->ClientUnmutePlayers(PlayersToUnmute);
	}
}

void FPlayerMuteList::ServerBlockPlayer(APlayerController* OwningPC, const FUniqueNetIdRepl& BlockId)
{
	const FUniqueNetIdPtr BlockNetId = GetMuteKeyId(BlockId);
	if (!BlockNetId.IsValid())
	{
		LogRejectedMuteListId(TEXT("ServerBlockPlayer"));
		return;
	}

	// Add block to the list of reasons to block comms.
	if (AddVoiceBlockReason(BlockNetId, EVoiceBlockReasons::Blocked))
	{
		// This is the first reason added, so we transitioned unmuted -> muted. Replicate mute state to client
		OwningPC->ClientMutePlayer(BlockId);
	}

	// Find the muted player's player controller so it can be notified
	APlayerController* OtherPC = OwningPC->GetPlayerControllerForMuting(BlockId);
	if (OtherPC != NULL)
	{
		// Update their packet filter list too
		// But don't inform the other client that they have been blocked
		OtherPC->MuteList.AddVoiceBlockReason(GetMuteKeyId(OwningPC->PlayerState->GetUniqueId()), EVoiceBlockReasons::BlockedBy);
	}
}

void FPlayerMuteList::ServerUnblockPlayer(APlayerController* OwningPC, const FUniqueNetIdRepl& UnblockId)
{
	const FUniqueNetIdPtr UnblockNetId = GetMuteKeyId(UnblockId);
	if (!UnblockNetId.IsValid())
	{
		LogRejectedMuteListId(TEXT("ServerUnblockPlayer"));
		return;
	}

	// Remove gameplay from the list of reasons to block comms.
	if (RemoveVoiceBlockReason(UnblockNetId, EVoiceBlockReasons::Blocked))
	{
		// We removed the last flag, transitioning from muted -> unmuted. Replicate mute state to client.
		OwningPC->ClientUnmutePlayer(UnblockId);
	}

	// Find the muted player's player controller so it can be notified
	APlayerController* OtherPC = OwningPC->GetPlayerControllerForMuting(UnblockId);
	if (OtherPC != NULL)
	{
		// Update their packet filter list too
		OtherPC->MuteList.RemoveVoiceBlockReason(GetMuteKeyId(OwningPC->PlayerState->GetUniqueId()), EVoiceBlockReasons::BlockedBy);
	}
}

bool FPlayerMuteList::IsPlayerMuted(const FUniqueNetId& PlayerId)
{
	const EVoiceBlockReasons* VoiceBlockReasonsForPlayer = VoicePacketFilterMap.Find(PlayerId.AsShared());

	return VoiceBlockReasonsForPlayer && *VoiceBlockReasonsForPlayer != EVoiceBlockReasons::None;
}

FString DumpMutelistState(UWorld* World)
{
	FString Output = "Muting state\n";

	if (World)
	{
		for(FConstPlayerControllerIterator Iterator = World->GetPlayerControllerIterator(); Iterator; ++Iterator)
		{
			if (APlayerController* PlayerController = Iterator->Get())
			{
				Output += FString::Printf(TEXT("Player: %s\n"), PlayerController->PlayerState ? *PlayerController->PlayerState->GetPlayerName() : TEXT("NONAME"));
				Output += FString::Printf(TEXT("VoiceChannel: %d\n"), PlayerController->MuteList.VoiceChannelIdx);
				Output += FString::Printf(TEXT("Handshake: %s\n"), PlayerController->MuteList.bHasVoiceHandshakeCompleted ? TEXT("true") : TEXT("false"));

				Output += FString("System mutes:\n");
				for (const TPair<FUniqueNetIdRef, EVoiceBlockReasons>& PlayerFilterEntry : PlayerController->MuteList.VoicePacketFilterMap)
				{
					if (PlayerFilterEntry.Value != EVoiceBlockReasons::None)
					{
						Output += FString::Printf(TEXT("%s:%s\n"), *PlayerFilterEntry.Key->ToString(), *LexToString(PlayerFilterEntry.Value));
					}
				}

				Output += TEXT("\n");
			}
		}
	}

	return Output;
}

