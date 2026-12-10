// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KnowledgeBaseDiscovery.h"

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "KnowledgeBaseLog.h"
#include "KnowledgeBaseMarker.h"
#include "KnowledgeBaseRegistry.h"
#include "KnowledgeBaseSettings.h"
#include "MarkdownKnowledgeBaseProvider.h"
#include "Misc/Paths.h"
#include "Templates/SharedPointer.h"
#include "Types/KnowledgeBaseInfo.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

namespace UE::KnowledgeBase::Discovery::Private
{
	/** A base found by the scan, held back until every marker and config root has been read. */
	struct FDiscoveredBase
	{
		FString Alias;
		FString Description;
		FString Directory;
		TArray<FKnowledgeBaseConsumerInfo> Consumers;
	};

	/**
	 * Returns DesiredAlias, or a suffixed alias when it is already registered; a collision would otherwise shadow
	 * one base silently. The suffix skips any alias another discovered base declares as its own, so a duplicate
	 * never takes a name that belongs to a base scanned later. None when the alias is too long to become an
	 * FName, suffix included: markers and config are authored by hand, and a name at or past NAME_SIZE is a
	 * check rather than a failure.
	 */
	FName ResolveAlias(const FString& DesiredAlias, const FString& Directory, const TSet<FName>& DeclaredAliases)
	{
		if (DesiredAlias.Len() > FKnowledgeBaseRegistry::MaxAliasLength)
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"Alias for the base at '%ls' is too long to register (%d characters); skipping it.",
				*Directory, DesiredAlias.Len());
			return NAME_None;
		}

		FKnowledgeBaseRegistry& Registry = FKnowledgeBaseRegistry::Get();

		const FName Alias(*DesiredAlias);
		if (!Registry.IsProviderRegistered(Alias))
		{
			return Alias;
		}

		// Probed with FNAME_Find, so only the suffix that is used ends up in the name table.
		FString Candidate;
		for (int32 Suffix = 2; ; ++Suffix)
		{
			Candidate = FString::Printf(TEXT("%s-%d"), *DesiredAlias, Suffix);
			if (Candidate.Len() >= NAME_SIZE)
			{
				UE_LOGF(LogKnowledgeBase, Warning,
					"Alias '%ls' is already registered and too long to suffix; the base at '%ls' is skipped.",
					*DesiredAlias, *Directory);
				return NAME_None;
			}

			const FName Probe(*Candidate, FNAME_Find);
			if (Probe.IsNone() || (!Registry.IsProviderRegistered(Probe) && !DeclaredAliases.Contains(Probe)))
			{
				break;
			}
		}

		UE_LOGF(LogKnowledgeBase, Warning,
			"Alias '%ls' is already registered; the base at '%ls' is registered as '%ls'.",
			*DesiredAlias, *Directory, *Candidate);

		return FName(*Candidate);
	}

	void RegisterBase(FDiscoveredBase&& Base, const TSet<FName>& DeclaredAliases)
	{
		// The marker scan cannot nest bases, but a config root can point anywhere, including at the folder
		// that holds every discovered base.
		const FName Overlapping = FMarkdownKnowledgeBaseProvider::FindOverlappingBase(Base.Directory);
		if (!Overlapping.IsNone())
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"The base '%ls' at '%ls' overlaps the directory of base '%ls'; skipping it.",
				*Base.Alias, *Base.Directory, *Overlapping.ToString());
			return;
		}

		const FName Alias = ResolveAlias(Base.Alias, Base.Directory, DeclaredAliases);
		if (Alias.IsNone())
		{
			return;
		}

		TSharedRef<FMarkdownKnowledgeBaseProvider> Provider = MakeShared<FMarkdownKnowledgeBaseProvider>(Alias, MoveTemp(Base.Description), Base.Directory);
		Provider->SetConsumers(MoveTemp(Base.Consumers));
		if (!FKnowledgeBaseRegistry::Get().RegisterProvider(Provider))
		{
			return;
		}

		UE_LOGF(LogKnowledgeBase, Verbose, "Registered markdown base '%ls' at '%ls'.", *Alias.ToString(), *Base.Directory);
	}

	/** Collects the base at Directory if it carries a marker. Returns true whenever a marker was present, valid or not. */
	bool TryCollectMarkedDirectory(const FString& Directory, TArray<FDiscoveredBase>& OutBases)
	{
		const FString MarkerPath = Directory / Marker::FileName;
		if (!IFileManager::Get().FileExists(*MarkerPath))
		{
			return false;
		}

		Marker::FMarker Declared;
		if (Marker::ReadMarker(MarkerPath, Declared))
		{
			FDiscoveredBase& Base = OutBases.AddDefaulted_GetRef();
			Base.Alias = MoveTemp(Declared.Alias);
			Base.Description = MoveTemp(Declared.Description);
			Base.Directory = Directory;
			Base.Consumers = MoveTemp(Declared.Consumers);
		}

		// True even for a malformed marker: descending into a broken base would treat it as a family of bases.
		return true;
	}

	/**
	 * Scans <Root>/<Base>/knowledgebase.json and <Root>/<Family>/<Base>/knowledgebase.json. The second level
	 * groups related bases on disk without encoding the grouping in their aliases.
	 */
	void ScanRoot(const FString& Root, TArray<FDiscoveredBase>& OutBases)
	{
		if (!IFileManager::Get().DirectoryExists(*Root))
		{
			return;
		}

		// Sorted, as every list this walks is: a duplicate alias is resolved by scan order, and a filesystem
		// order would let the same alias point at a different directory from one session to the next.
		TArray<FString> BaseNames;
		IFileManager::Get().FindFiles(BaseNames, *(Root / TEXT("*")), false, true);
		BaseNames.Sort();

		for (const FString& BaseName : BaseNames)
		{
			const FString Directory = Root / BaseName;
			if (TryCollectMarkedDirectory(Directory, OutBases))
			{
				continue;
			}

			TArray<FString> NestedNames;
			IFileManager::Get().FindFiles(NestedNames, *(Directory / TEXT("*")), false, true);
			NestedNames.Sort();

			for (const FString& NestedName : NestedNames)
			{
				TryCollectMarkedDirectory(Directory / NestedName, OutBases);
			}
		}
	}
}

namespace UE::KnowledgeBase::Discovery
{

void RegisterDiscoveredBases()
{
	using namespace Private;

	// Everything is collected before anything is registered, so a duplicate alias's suffix can be chosen
	// knowing every alias a later marker or config root declares.
	TArray<FDiscoveredBase> Discovered;

	ScanRoot(FPaths::ProjectContentDir() / Marker::RootDirectoryName, Discovered);

	TArray<TSharedRef<IPlugin>> Plugins = IPluginManager::Get().GetEnabledPlugins();
	Plugins.Sort([](const TSharedRef<IPlugin>& A, const TSharedRef<IPlugin>& B)
	{
		return A->GetName() < B->GetName();
	});
	for (const TSharedRef<IPlugin>& Plugin : Plugins)
	{
		ScanRoot(Plugin->GetContentDir() / Marker::RootDirectoryName, Discovered);
	}

	const UKnowledgeBaseSettings* Settings = GetDefault<UKnowledgeBaseSettings>();
	for (const FKnowledgeBaseRootSetting& Root : Settings->AdditionalRoots)
	{
		if (Root.Alias.IsEmpty() || Root.Directory.IsEmpty())
		{
			continue;
		}

		FDiscoveredBase& Base = Discovered.AddDefaulted_GetRef();
		Base.Alias = Root.Alias;
		Base.Description = Root.Description;
		Base.Directory = FPaths::IsRelative(Root.Directory)
			? FPaths::Combine(FPaths::ProjectDir(), Root.Directory)
			: Root.Directory;
	}

	// Only aliases short enough to register are declared; a longer one is skipped by ResolveAlias anyway.
	TSet<FName> DeclaredAliases;
	for (const FDiscoveredBase& Base : Discovered)
	{
		if (Base.Alias.Len() <= FKnowledgeBaseRegistry::MaxAliasLength)
		{
			DeclaredAliases.Add(FName(*Base.Alias));
		}
	}

	for (FDiscoveredBase& Base : Discovered)
	{
		RegisterBase(MoveTemp(Base), DeclaredAliases);
	}
}

}
