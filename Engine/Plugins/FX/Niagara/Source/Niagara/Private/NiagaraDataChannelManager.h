// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectPtr.h"
#include "NiagaraDataChannelAsset.h"

class FNiagaraWorldManager;
class UNiagaraDataChannel;
class UNiagaraDataChannelHandler;
class FNiagaraGpuComputeDispatchInterface;
enum ETickingGroup : int;

/**
Manager class for all Niagara DataChannels at the System/World level.
*/
class FNiagaraDataChannelManager
{
public:

	explicit FNiagaraDataChannelManager(FNiagaraWorldManager* InWorldMan);

	void AddReferencedObjects(FReferenceCollector& Collector);

	void Init();
	void Cleanup();

	UNiagaraDataChannelHandler* InitDataChannel(const UNiagaraDataChannel* Channel, bool bForce);
	void RemoveDataChannel(const UNiagaraDataChannel* Channel);

	void BeginFrame(float DeltaSeconds);
	void EndFrame(float DeltaSeconds);

	void Tick(float DeltaSeconds, ETickingGroup TickGroup);

	void RefreshDataChannels();
	
	/**
	Return the DataChannel handler for the given channel.
	*/
	UNiagaraDataChannelHandler* FindDataChannelHandler(const UNiagaraDataChannel* Channel);
	UNiagaraDataChannelHandler* FindDataChannelHandler(const UNiagaraDataChannelAsset* Channel) { return Channel ? FindDataChannelHandler(Channel->Get()) : nullptr; }

	UWorld* GetWorld()const;
	FNiagaraWorldManager* GetWorldMan()const{ return WorldMan; }

	void OnComputeDispatchInterfaceDestroyed(FNiagaraGpuComputeDispatchInterface* InComputeDispatchInterface);

private:
	FNiagaraWorldManager* WorldMan = nullptr;

	bool NeedsInit()const { return !bIsCleanedUp && !bIsInitialized; }

	/** Runtime handlers for each DataChannel channel. */
	TMap<TWeakObjectPtr<const UNiagaraDataChannel>, TObjectPtr<UNiagaraDataChannelHandler>> Channels;
	bool bIsCleanedUp = false;
	bool bIsInitialized = false;
};
