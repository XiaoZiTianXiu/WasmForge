// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GMEViewModelShared.h"

#include "Engine/Engine.h"

FGMETickableViewModelBase::FGMETickableViewModelBase()
{
	UpdateCheckHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FGMETickableViewModelBase::Tick), UpdateCheckInterval);
}

FGMETickableViewModelBase::~FGMETickableViewModelBase()
{
	FTSTicker::RemoveTicker(UpdateCheckHandle);
}

FGMEListViewModelBase::FGMEListViewModelBase(FPrivateToken)
{
	OnPostWorldInitDelegateHandle = FWorldDelegates::OnPostWorldInitialization.AddRaw(this, &FGMEListViewModelBase::OnPostWorldInit);
	OnPreWorldDestroyedDelegateHandle = FWorldDelegates::OnPreWorldFinishDestroy.AddRaw(this, &FGMEListViewModelBase::OnPreWorldDestroyed);
}

FGMEListViewModelBase::~FGMEListViewModelBase()
{
	FWorldDelegates::OnPostWorldInitialization.Remove(OnPostWorldInitDelegateHandle);
	FWorldDelegates::OnPreWorldFinishDestroy.Remove(OnPreWorldDestroyedDelegateHandle);
}

void FGMEListViewModelBase::Initialize()
{
	for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
	{
		if (UWorld* World = WorldContext.World())
		{
			LoadedWorlds.Emplace(World);
		}
	}
	
	RefreshItems();
}

bool FGMEListViewModelBase::Tick(const float InDeltaSeconds)
{
	if (RefreshItems())
	{
		OnChanged().Broadcast();
	}

	return true;
}

void FGMEListViewModelBase::OnPostWorldInit(UWorld* InWorld, const UWorld::InitializationValues InWorldValues)
{
	if (LoadedWorlds.AddUnique(InWorld) == LoadedWorlds.Num() - 1)
	{
		RefreshItems();
	}
}

void FGMEListViewModelBase::OnPreWorldDestroyed(UWorld* InWorld)
{
	if (LoadedWorlds.Remove(InWorld) > 0)
	{
		RefreshItems();
	}
}
