// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modes/DoodleEditorModeRegistry.h"
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Algo/IndexOf.h"
#include "Algo/StableSort.h"
#include "Misc/LazySingleton.h"
#include "Templates/Greater.h"

namespace UE::Doodle
{

FModeRegistry& FModeRegistry::Get()
{
	return TLazySingleton<FModeRegistry>::Get();
}

FModeRegistry* FModeRegistry::GetPtr()
{
	return TLazySingleton<FModeRegistry>::TryGet();
}

void FModeRegistry::TearDown()
{
	TLazySingleton<FModeRegistry>::TearDown();
}

TMulticastDelegate<void(FName)>::RegistrationType& FModeRegistry::OnModeUnregistered()
{
	return OnModeUnregisteredDelegate;
}

TArray<FName> FModeRegistry::GetSupportedModeNames(const IEditorContext& InContext) const
{
	struct FSupportedMode
	{
		FName ModeName;
		int32 DisplayPriority = 0;
	};

	TArray<FSupportedMode> SupportedModes;
	SupportedModes.Reserve(ModeEntries.Num());

	for (const FModeEntry& ModeEntry : ModeEntries)
	{
		if (ModeEntry.Supports(InContext))
		{
			SupportedModes.Add(
				{
					.ModeName = ModeEntry.ModeName,
					.DisplayPriority = ModeEntry.GetMetadata().DisplayPriority,
				});
		}
	}

	Algo::StableSortBy(SupportedModes, &FSupportedMode::DisplayPriority, TGreater<int32>());

	TArray<FName> ModeNames;
	ModeNames.Reserve(SupportedModes.Num());

	for (const FSupportedMode& SupportedMode : SupportedModes)
	{
		ModeNames.Add(SupportedMode.ModeName);
	}

	return ModeNames;
}

int32 FModeRegistry::NumSupportedModes(const IEditorContext& InContext) const
{
	return static_cast<int32>(Algo::CountIf(ModeEntries,
		[&InContext](const FModeEntry& InModeEntry)
		{
			return InModeEntry.Supports(InContext);
		}));
}

bool FModeRegistry::IsModeSupported(FName InModeName, const IEditorContext& InContext) const
{
	const FModeEntry* const ModeEntry = Algo::FindBy(ModeEntries, InModeName, &FModeEntry::ModeName);
	return ModeEntry && ModeEntry->Supports(InContext);
}

TOptional<FModeMetadata> FModeRegistry::GetModeMetadata(FName InModeName) const
{
	if (const FModeEntry* const ModeEntry = Algo::FindBy(ModeEntries, InModeName, &FModeEntry::ModeName))
	{
		return ModeEntry->GetMetadata();
	}
	return {};
}

TSharedPtr<FMode> FModeRegistry::CreateMode(FName InModeName, const IEditorContext& InContext) const
{
	const FModeEntry* const ModeEntry = Algo::FindBy(ModeEntries, InModeName, &FModeEntry::ModeName);
	if (ModeEntry && ModeEntry->Supports(InContext))
	{
		return ModeEntry->CreateMode();
	}
	return nullptr;
}

void FModeRegistry::RegisterModeImpl(FModeEntry InModeEntry)
{
	if (Algo::FindBy(ModeEntries, InModeEntry.ModeName, &FModeEntry::ModeName))
	{
		ensureMsgf(false, TEXT("Doodle editor mode '%s' is already registered"), *InModeEntry.ModeName.ToString());
		UnregisterModeImpl(InModeEntry.ModeName);
	}
	ModeEntries.Add(MoveTemp(InModeEntry));
}

void FModeRegistry::UnregisterModeImpl(FName InModeName)
{
	const int32 Index = Algo::IndexOfBy(ModeEntries, InModeName, &FModeEntry::ModeName);
	if (Index != INDEX_NONE)
	{
		ModeEntries.RemoveAt(Index);
		OnModeUnregisteredDelegate.Broadcast(InModeName);
	}
}

} // UE::Doodle
