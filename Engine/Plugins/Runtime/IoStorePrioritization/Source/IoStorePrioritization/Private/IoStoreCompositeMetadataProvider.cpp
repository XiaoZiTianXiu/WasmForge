// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreCompositeMetadataProvider.h"
#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogIoStoreCompositeProvider, Log, All);

namespace UE::IoStore
{

void FCompositeMetadataProvider::AddProvider(TSharedPtr<IIoStoreMetadataProvider> Provider)
{
	if (!Provider.IsValid())
	{
		UE_LOG(LogIoStoreCompositeProvider, Warning, TEXT("Attempted to add invalid provider"));
		return;
	}

	Providers.Add(Provider);
	UE_LOG(LogIoStoreCompositeProvider, Log, TEXT("Added provider (total: %d)"), Providers.Num());
}

bool FCompositeMetadataProvider::RemoveProvider(TSharedPtr<IIoStoreMetadataProvider> Provider)
{
	const int32 NumRemoved = Providers.Remove(Provider);

	if (NumRemoved > 0)
	{
		UE_LOG(LogIoStoreCompositeProvider, Log, TEXT("Removed provider (remaining: %d)"), Providers.Num());
		return true;
	}

	return false;
}

void FCompositeMetadataProvider::ClearProviders()
{
	const int32 NumCleared = Providers.Num();
	Providers.Empty();
	UE_LOG(LogIoStoreCompositeProvider, Log, TEXT("Cleared %d providers"), NumCleared);
}

TMap<FName, FIoStorePriorityValue> FCompositeMetadataProvider::GetPlayerContext() const
{
	TMap<FName, FIoStorePriorityValue> MergedContext;

	// Merge all providers in order (later providers override earlier ones)
	for (const TSharedPtr<IIoStoreMetadataProvider>& Provider : Providers)
	{
		if (Provider.IsValid())
		{
			TMap<FName, FIoStorePriorityValue> ProviderContext = Provider->GetPlayerContext();

			// Append merges maps, with later values overwriting earlier ones
			MergedContext.Append(ProviderContext);
		}
	}

	return MergedContext;
}

TMap<FName, FIoStorePriorityValue> FCompositeMetadataProvider::GetAssetContext(const FIoChunkId& ChunkId) const
{
	TMap<FName, FIoStorePriorityValue> MergedContext;

	// Merge all providers in order (later providers override earlier ones)
	for (const TSharedPtr<IIoStoreMetadataProvider>& Provider : Providers)
	{
		if (Provider.IsValid())
		{
			TMap<FName, FIoStorePriorityValue> ProviderContext = Provider->GetAssetContext(ChunkId);

			// Append merges maps, with later values overwriting earlier ones
			MergedContext.Append(ProviderContext);
		}
	}

	return MergedContext;
}

TMap<FName, FIoStorePriorityValue> FCompositeMetadataProvider::GetSystemContext() const
{
	TMap<FName, FIoStorePriorityValue> MergedContext;

	// Merge all providers in order (later providers override earlier ones)
	for (const TSharedPtr<IIoStoreMetadataProvider>& Provider : Providers)
	{
		if (Provider.IsValid())
		{
			TMap<FName, FIoStorePriorityValue> ProviderContext = Provider->GetSystemContext();

			// Append merges maps, with later values overwriting earlier ones
			MergedContext.Append(ProviderContext);
		}
	}

	return MergedContext;
}

} // namespace UE::IoStore
