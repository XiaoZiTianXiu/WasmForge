// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ObjectToActorResolver.h"

#if WITH_EDITOR || defined(__INTELLISENSE__)

#include "AssetRegistry/AssetData.h"
#include "Containers/StridedView.h"
#include "Algo/Sort.h"
#include "Algo/Unique.h"
#include "Async/ParallelFor.h"
#include "Experimental/Graph/GraphConvert.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Logging/StructuredLog.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "String/Join.h"
#include "UObject/GCObjectInfo.h"

#include "AssetToolsModule.h"
#include "Editor.h"
#include "Engine/World.h"
#include "IAssetTools.h"
#include "IAssetTypeActions.h"
#include "WorldPartition/WorldPartitionActorDesc.h"
#include "WorldPartition/WorldPartitionActorDescUtils.h"

////////////////////////////////////////////////////////////////////////////////////////////////////

DEFINE_LOG_CATEGORY_STATIC(LogObjectToActorResolver, Warning, All);

#define LOCTEXT_NAMESPACE "UE::MemorySnapsnot::FObjectToActorResolver"

namespace UE::Insights::ObjectProfiler
{

static constexpr bool GPerformInternalActorSearchDuringDFS = false;

static bool GPerformInternalActorSearch = true;
static FAutoConsoleVariableRef CVarPerformInternalActorSearch(
	TEXT("Insights.MemorySnapshot.PerformInternalActorSearch"),
	GPerformInternalActorSearch,
	TEXT("Whether to perform batched internal actor search after DFS completes."));

static int32 GReferenceChainSearchMode = (int32)EReferenceChainSearchMode::Default;
static FAutoConsoleVariableRef CVarReferenceChainSearchMode(
	TEXT("Insights.MemorySnapshot.ReferenceChainSearchMode"),
	GReferenceChainSearchMode,
	TEXT("Reference chain search mode for internal actor search."));

static bool GUseGraphResolver = true;
static FAutoConsoleVariableRef CVarUseGraphResolver(
	TEXT("Insights.MemorySnapshot.UseGraphResolver"),
	GUseGraphResolver,
	TEXT("Use the UE::Graph-based resolver instead of the DFS resolver (for A/B comparison). "
	     "The graph resolver attributes every actor that transitively references a target (a superset of the "
	     "DFS resolver, which attributes the nearest-to-root actor per path)."));

FBuildPackageDependencyMapBuilder::FBuildPackageDependencyMapBuilder(TSoftObjectPtr<UWorld> InRootPackage, const TArray<FName>& InTargetPackageNames)
	: RootPackage(InRootPackage)
	, TargetPackageNames(InTargetPackageNames)
	, AssetRegistry(IAssetRegistry::GetChecked())
	, NumTargetPackages(InTargetPackageNames.Num())
{
	TargetPackageActorInfos.SetNum(NumTargetPackages);
	TargetPackageIndices.Reserve(NumTargetPackages);
	for (int32 Index = 0; Index < NumTargetPackages; ++Index)
	{
		TargetPackageIndices.Add(InTargetPackageNames[Index], Index);
	}
}

FActorScanResult FBuildPackageDependencyMapBuilder::ScanChainForExternalActors()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ScanChainForExternalActors);
	// External actors. Skip the first element in the stack as it is assumed to be the root package.
	for (int32 ChainIndex = 1; ChainIndex < Stack.Num(); ++ChainIndex)
	{
		const FAssetIdentifier& Ident = Stack[ChainIndex].AssetId;
		FDependencyChainActorInfo& ElemInfo = Stack[ChainIndex].ActorInfo;
		if (!EnumHasAnyFlags(ElemInfo.ScanState, EScanState::AssetRegistry))
		{
			// Important to do a case-insensitive comparison here - paths can differ in case.
			if (FNameBuilder(Ident.PackageName).ToView().Contains(ExternalActorsFolderName, ESearchCase::IgnoreCase))
			{
				Assets.Reset();
				AssetRegistry.GetAssetsByPackageName(Ident.PackageName, Assets, true);
				for (const FAssetData& AssetData : Assets)
				{
					FSoftObjectPath ActorPath = AssetData.GetSoftObjectPath();
					FGuid ActorGuid;
#if WITH_EDITOR
					if (const TUniquePtr<FWorldPartitionActorDesc> ActorDesc =
						FWorldPartitionActorDescUtils::GetActorDescriptorFromAssetData(AssetData))
					{
						ActorGuid = ActorDesc->GetGuid();
					}
#endif // WITH_EDITOR
					const int32 ActorIdx = InternActorInfo(FActorInfo(MoveTemp(ActorPath), MoveTemp(ActorGuid)));
					ElemInfo.Info.AddUnique(ActorIdx);
				}
			}
			ElemInfo.ScanState |= EScanState::AssetRegistry;
		}
		if (!ElemInfo.Info.IsEmpty())
		{
			UE_LOGFMT(LogObjectToActorResolver, VeryVerbose,
				"Found {NumActors} external actor(s) at chain index {ChainIndex}, package {PackageName}",
				ElemInfo.Info.Num(),
				ChainIndex,
				Ident);
			return { .SourceChainIndex = ChainIndex, .ActorRefs = ElemInfo.Info };
		}
	}
	return {};
}

FActorScanResult FBuildPackageDependencyMapBuilder::ScanChainForInternalActors()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ScanChainForInternalActors);
	// Internal actors. Skip the first element in the stack as it is assumed to be the root package.
	for (int32 ChainIndex = 1; ChainIndex < Stack.Num(); ++ChainIndex)
	{
		const FAssetIdentifier& Ident = Stack[ChainIndex].AssetId;
		FDependencyChainActorInfo& ElemInfo = Stack[ChainIndex].ActorInfo;
		if (!EnumHasAnyFlags(ElemInfo.ScanState, EScanState::ReferenceChainSearch))
		{
			Assets.Reset();
			AssetRegistry.GetAssetsByPackageName(Ident.PackageName, Assets, true);
			AssetObjects.Reset();
			for (const FAssetData& AssetData : Assets)
			{
				if (UObject* Obj = AssetData.FastGetAsset())
				{
					AssetObjects.Add(Obj);
				}
			}
			UE_LOGFMT(LogObjectToActorResolver, Verbose,
				"Performing FReferenceChainSearch for package {PackageName} (chain index {ChainIndex}, {NumAssets} assets)",
				Ident.PackageName,
				ChainIndex,
				AssetObjects.Num());
			FReferenceChainSearch Search(AssetObjects, EReferenceChainSearchMode::Default);
			const int32 NumChains = Search.GetReferenceChains().Num();
			UE_LOGFMT(LogObjectToActorResolver, VeryVerbose,
				"FReferenceChainSearch completed: {NumChains} reference chains found",
				NumChains);
			for (const FReferenceChainSearch::FReferenceChain* RefChain : Search.GetReferenceChains())
			{
				// Loop back through the reference chain, from the root to the target. We only want reference chains which
				// include our world, so filter by this before checking if links objects are actors.
				bool bFoundWorld = false;
				for (int32 Node = RefChain->Num() - 1; Node >= 0; --Node)
				{
					const FReferenceChainSearch::FGraphNode* Link = RefChain->GetNode(Node);
					if (UObject* Obj = Link->ObjectInfo->TryResolveObject())
					{
						if (!bFoundWorld)
						{
							bFoundWorld = (Obj == RootWorld);
							continue;
						}
						if (AActor* Actor = Cast<AActor>(Obj))
						{
							FSoftObjectPath ActorPath = Obj;
							FGuid ActorGuid;
#if WITH_EDITOR
							ActorGuid = Actor->GetActorGuid();
#endif // WITH_EDITOR
							const int32 ActorIdx = InternActorInfo(FActorInfo(MoveTemp(ActorPath), MoveTemp(ActorGuid)));
							ElemInfo.Info.AddUnique(ActorIdx);
							break;
						}
					}
				}
			}
			ElemInfo.ScanState |= EScanState::ReferenceChainSearch;
		}
		if (!ElemInfo.Info.IsEmpty())
		{
			UE_LOGFMT(LogObjectToActorResolver, VeryVerbose,
				"Found {NumActors} internal actor(s) at chain index {ChainIndex}, package {PackageName}",
				ElemInfo.Info.Num(),
				ChainIndex,
				Ident);
			return { .SourceChainIndex = ChainIndex, .ActorRefs = ElemInfo.Info };
		}
	}
	return {};
}

FActorScanResult FBuildPackageDependencyMapBuilder::ScanChainForActors()
{
	FActorScanResult Result = ScanChainForExternalActors();
	if (Result.ActorRefs.IsEmpty() && GPerformInternalActorSearchDuringDFS)
	{
		UE_LOGFMT(LogObjectToActorResolver, Verbose,
			"No external actors found, starting internal reference chain search (chain depth: {ChainDepth})",
			Stack.Num() - 1);
		Result = ScanChainForInternalActors();
	}
	return Result;
}

int32 FBuildPackageDependencyMapBuilder::InternActorInfo(const FActorInfo& Info)
{
	int32& Index = ActorInfoToIndex.FindOrAdd(Info, INDEX_NONE);
	if (Index == INDEX_NONE)
	{
		Index = ActorInfoPool.Add(Info);
	}
	return Index;
}

/**
	* Attempts to extract an actor from a reference chain.
	* Walks the chain from root to target, looking for RootWorld followed by an Actor.
	* @param RefChain The reference chain to process
	* @param RootWorld The world to search within
	* @return Actor info if found, empty optional otherwise
	*/
TOptional<FActorInfo> FBuildPackageDependencyMapBuilder::TryExtractActorFromChain(const FReferenceChainSearch::FReferenceChain& RefChain, const UWorld* RootWorld)
{
	if (RefChain.Num() == 0)
	{
		return NullOpt;
	}

	// Loop through the reference chain from root to target to find actors
	bool bFoundWorld = false;
	for (int32 Node = RefChain.Num() - 1; Node >= 0; --Node)
	{
		const FReferenceChainSearch::FGraphNode* Link = RefChain.GetNode(Node);
		UObject* Obj = Link->ObjectInfo ? Link->ObjectInfo->TryResolveObject() : nullptr;
		if (!Obj)
		{
			continue;
		}

		if (!bFoundWorld)
		{
			bFoundWorld = (Obj == RootWorld);
			continue;
		}

		if (const AActor* Actor = Cast<AActor>(Obj))
		{
			FSoftObjectPath ActorPath = Actor;
			FGuid ActorGuid;
#if WITH_EDITOR
			ActorGuid = Actor->GetActorGuid();
#endif
			return FActorInfo(MoveTemp(ActorPath), MoveTemp(ActorGuid));
		}
	}

	return NullOpt;
}

/**
	* Performs batched internal actor search using FReferenceChainSearch for all targets without actors.
	* This builds a complete reference graph and searches backwards from target packages to find actor references.
	*/
void FBuildPackageDependencyMapBuilder::PerformBatchedReferenceChainSearch(TSet<int32>& TargetIndicesNeedingSearch)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PerformBatchedReferenceChainSearch);

	const int32 InitialTargetsNeedingSearch = TargetIndicesNeedingSearch.Num();

	// Collect UPackage objects for all targets needing search
	TArray<UObject*> TargetPackageObjects;
	TargetPackageObjects.Reserve(TargetIndicesNeedingSearch.Num());

	int32 NumPackagesNotFound = 0;

	for (int32 TargetIndex : TargetIndicesNeedingSearch)
	{
		// Find the package name for this target index
		const FName PackageName = TargetPackageNames[TargetIndex];
		if (UPackage* Package = FindObjectFast<UPackage>(nullptr, PackageName))
		{
			TargetPackageObjects.Add(Package);
		}
		else
		{
			++NumPackagesNotFound;
			UE_LOGFMT(LogObjectToActorResolver, Verbose,
				"Package not found for internal actor search: {PackageName}",
				PackageName);
		}
	}

	UE_CLOGFMT(NumPackagesNotFound > 0, LogObjectToActorResolver, Log,
		"Could not find {NumNotFound}/{NumTotal} package(s) for internal actor search",
		NumPackagesNotFound,
		TargetIndicesNeedingSearch.Num());

	if (TargetPackageObjects.IsEmpty())
	{
		return;
	}

	const EReferenceChainSearchMode SearchMode = static_cast<EReferenceChainSearchMode>(GReferenceChainSearchMode);
	UE_LOGFMT(LogObjectToActorResolver, Verbose,
		"Starting FReferenceChainSearch with {NumPackages} package object(s), search mode: {SearchMode}",
		TargetPackageObjects.Num(),
		GReferenceChainSearchMode);

	FReferenceChainSearch Search(TargetPackageObjects, SearchMode);
	const int32 NumChains = Search.GetReferenceChains().Num();

	UE_LOGFMT(LogObjectToActorResolver, VeryVerbose,
		"FReferenceChainSearch completed: {NumChains} reference chain(s) found",
		NumChains);

	// Create a separate slow task scope for processing chains
	FScopedSlowTask ChainProcessingTask(static_cast<float>(NumChains),
		FText::FormatOrdered(NSLOCTEXT("ObjectToAssetResolver", "PerformBatchedReferenceChainSearch_SlowTask", "Processing {0} reference chains"), FText::AsNumber(NumChains)));
	ChainProcessingTask.MakeDialog(true);

	int32 LastProgressUpdate = 0;

	// Process reference chains to extract actors
	for (auto RefChainIter = Search.GetReferenceChains().CreateConstIterator(); RefChainIter; ++RefChainIter)
	{
		const int32 ChainIndex = RefChainIter.GetIndex();

		// Update progress periodically (every 1000 chains to reduce overhead)
		if ((ChainIndex - LastProgressUpdate) >= 1000)
		{
			const float WorkDone = static_cast<float>(ChainIndex - LastProgressUpdate);
			ChainProcessingTask.EnterProgressFrame(WorkDone);
			LastProgressUpdate = ChainIndex;
		}

		if (ChainProcessingTask.ShouldCancel())
		{
			UE_LOGFMT(LogObjectToActorResolver, Warning, "Internal actor search cancelled by user");
			break;
		}

		if (TargetIndicesNeedingSearch.IsEmpty())
		{
			UE_LOGFMT(LogObjectToActorResolver, VeryVerbose, "Early termination: Found actors for all targets");
			break;
		}

		const FReferenceChainSearch::FReferenceChain* RefChain = *RefChainIter;
		if (!RefChain || RefChain->Num() == 0)
		{
			continue;
		}

		const FReferenceChainSearch::FGraphNode* TargetNode = RefChain->GetNode(0);
		if (!TargetNode || !TargetNode->ObjectInfo)
		{
			continue;
		}

		const FName TargetPackageName = TargetNode->ObjectInfo->GetName();
		const int32* TargetPackageIndexPtr = TargetPackageIndices.Find(TargetPackageName);
		if (!TargetPackageIndexPtr)
		{
			continue;
		}

		// Skip if we've already found actors for this target
		const int32 TargetIndex = *TargetPackageIndexPtr;
		if (!TargetIndicesNeedingSearch.Contains(TargetIndex))
		{
			continue;
		}

		// Try to extract an actor from this chain
		if (TOptional<FActorInfo> ActorInfo = TryExtractActorFromChain(*RefChain, RootWorld))
		{
			TargetPackageActorInfos[TargetIndex].Add(InternActorInfo(MoveTemp(*ActorInfo)));

			// Remove this target from the set since we found at least one actor
			TargetIndicesNeedingSearch.Remove(TargetIndex);
		}
	}

	// Complete any remaining progress
	const float RemainingWork = ChainProcessingTask.TotalAmountOfWork - ChainProcessingTask.CompletedWork - ChainProcessingTask.CurrentFrameScope;
	if (RemainingWork > 0.0f)
	{
		ChainProcessingTask.EnterProgressFrame(RemainingWork);
	}

	UE_LOGFMT(LogObjectToActorResolver, Verbose,
		"Batched internal search found actors for {NumTargetsFound}/{NumTargetsSearched} target(s)",
		InitialTargetsNeedingSearch - TargetIndicesNeedingSearch.Num(),
		InitialTargetsNeedingSearch);
}

int32 FBuildPackageDependencyMapBuilder::FindOrCreateHitMaskIndex(const FTargetHitMask& HitMask)
{
	uint32 HitMaskHash = GetTypeHash(HitMask.Num());
	for (int32 Bit : HitMask)
	{
		HitMaskHash = HashCombine(HitMaskHash, GetTypeHash(Bit));
	}

	TArray<int32>& Bucket = TargetHitMaskHashBuckets.FindOrAdd(HitMaskHash);
	for (int32 HitMaskIndex : Bucket)
	{
		if (TargetHitMasksCache[HitMaskIndex] == HitMask)
		{
			return HitMaskIndex;
		}
	}
	return Bucket.Add_GetRef(TargetHitMasksCache.Add(HitMask));
}

TMap<FName, TSet<FActorInfo>> FBuildPackageDependencyMapBuilder::ExecuteViaDFS()
{
	const FAssetIdentifier RootAssetIdentifier(RootPackage.GetLongPackageFName());
	// We don't want to bother recording actor references to the root world package.
	TargetPackageIndices.Remove(RootAssetIdentifier.PackageName);

	UE_LOGFMT(LogObjectToActorResolver, Verbose,
		"Starting dependency map build: Root={RootPackage}, NumTargets={NumTargets}",
		RootPackage.ToSoftObjectPath(),
		NumTargetPackages);

	FScopedSlowTask ParentTask(2.0f);
	ParentTask.MakeDialog(/*bShowCancelButton=*/true);

	ParentTask.EnterProgressFrame(1.0f, NSLOCTEXT("ObjectToActorResolver", "BuildPackageDependencyMap_SlowTask", "Collecting package dependency information"));
	TOptional<FScopedSlowTask> SlowTask;
	SlowTask.Emplace(0.0f);

	// Initialize with root package
	{
		const int32 StartDepsIndex = Dependencies.Num();
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(GetDependencies);
			AssetRegistry.GetDependencies(RootAssetIdentifier, Dependencies);
		}
		const int32 EndDepsIndex = Dependencies.Num();
		Stack.Push({
			.AssetId = RootAssetIdentifier,
			.StartIndex = StartDepsIndex,
			.CurrIndex = StartDepsIndex,
			.EndIndex = EndDepsIndex,
			.TargetHitMask = {},
			});
		CurrentPath.Add(RootAssetIdentifier);
		SlowTask->TotalAmountOfWork += static_cast<float>(EndDepsIndex - StartDepsIndex);
	}

	RootWorld = RootPackage.Get();
	if (!RootWorld)
	{
		UE_LOGFMT(LogObjectToActorResolver, Warning,
			"Root world package {PackageName} not loaded, actor references may be incomplete",
			RootPackage.ToSoftObjectPath());
	}

	while (!Stack.IsEmpty())
	{
		FPackageDependencyStackFrame& Frame = Stack.Last();

		// When a target package is found, add the appropriate actor reference:
		if (const int32* TargetPackageIndex = TargetPackageIndices.Find(Frame.AssetId.PackageName))
		{
			// Always record a hit, regardless of whether we find an actor in the chain or not.
			Frame.bHit = true;
			Frame.TargetHitMask.Add(*TargetPackageIndex);

			const FActorScanResult Scan = ScanChainForActors();
			if (!Scan.ActorRefs.IsEmpty())
			{
				FDependencyChainActorInfo& Source = Stack[Scan.SourceChainIndex].ActorInfo;

				// Mark this target as contributed for this source frame; if it was already there, skip the work.
				bool bAlreadyContributed = false;
				Source.ContributedTargets.Add(*TargetPackageIndex, &bAlreadyContributed);
				if (!bAlreadyContributed)
				{
					TSet<int32>& TargetSet = TargetPackageActorInfos[*TargetPackageIndex];
					for (int32 ActorIdx : Scan.ActorRefs)
					{
						TargetSet.Add(ActorIdx);
					}
				}
			}
		}

		// If there are no more children/dependencies to process:
		if (Frame.CurrIndex >= Frame.EndIndex || SlowTask->ShouldCancel())
		{
			VisitedNodes.Add(Frame.AssetId, Frame.bHit ? FindOrCreateHitMaskIndex(Frame.TargetHitMask) : INDEX_NONE);
			if (Frame.bHit && Stack.Num() > 1)
			{
				// Propagate hit-mask and hit flag to parent
				FPackageDependencyStackFrame& ParentFrame = Stack.Last(1);
				ParentFrame.bHit = true;
				ParentFrame.TargetHitMask.Append(Frame.TargetHitMask);
			}
			Dependencies.SetNum(Frame.StartIndex, EAllowShrinking::No);
			CurrentPath.Remove(Frame.AssetId);
			Stack.RemoveAt(Stack.Num() - 1, EAllowShrinking::No);
			continue;
		}

		SlowTask->CompletedWork += 1.0f;
		SlowTask->TickProgress();
		const FAssetIdentifier& Node = Dependencies[Frame.CurrIndex++];
		const uint32 NodeHash = GetTypeHash(Node);

		// If node is on the current path, skip (this prevents cycles)
		if (CurrentPath.ContainsByHash(NodeHash, Node))
		{
			continue;
		}

		// Check if we've already visited this node:
		if (const int32* HitMaskIndex = VisitedNodes.FindByHash(NodeHash, Node))
		{
			// If there were hits recorded for this node, propagate them to our actor chain.
			if (TargetHitMasksCache.IsValidIndex(*HitMaskIndex))
			{
				const FTargetHitMask& CachedHitMask = TargetHitMasksCache[*HitMaskIndex];

				// Record these hits as our own too.
				Frame.bHit = true;
				Frame.TargetHitMask.Append(CachedHitMask);

				// For each target package hit by the cached result, add the source frame's actor(s)
				// to the per-target actor infos. Add+test on ContributedTargets in one step:
				// if the target was already contributed by this source frame, skip the per-actor
				// loop. This avoids both a separate Contains check and a bulk Append at the end.
				const FActorScanResult Scan = ScanChainForActors();
				if (!Scan.ActorRefs.IsEmpty())
				{
					FDependencyChainActorInfo& Source = Stack[Scan.SourceChainIndex].ActorInfo;
					for (int32 TargetIndex : CachedHitMask)
					{
						bool bAlreadyContributed = false;
						Source.ContributedTargets.Add(TargetIndex, &bAlreadyContributed);
						if (bAlreadyContributed)
						{
							continue;
						}
						TSet<int32>& TargetSet = TargetPackageActorInfos[TargetIndex];
						for (int32 ActorIdx : Scan.ActorRefs)
						{
							TargetSet.Add(ActorIdx);
						}
					}
				}
			}
			continue;
		}

		// Fetch dependencies. We assume that GetDependencies appends to Dependencies, and doesn't reset it.
		const int32 StartDepsIndex = Dependencies.Num();
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(GetDependencies);
			AssetRegistry.GetDependencies(Node, Dependencies);
		}
		const int32 EndDepsIndex = Dependencies.Num();
		Stack.Add({
			.AssetId = Node,
			.StartIndex = StartDepsIndex,
			.CurrIndex = StartDepsIndex,
			.EndIndex = EndDepsIndex,
			.TargetHitMask = {},
			});
		CurrentPath.Add(Node);
		SlowTask->TotalAmountOfWork += static_cast<float>(EndDepsIndex - StartDepsIndex);
	}

	SlowTask.Reset();

	ParentTask.EnterProgressFrame(1.0f, NSLOCTEXT("ObjectToActorResolver", "SearchingReferenceChains_SlowTask", "Searching for reference chains"));

	// Perform batched internal actor search for targets without actors found during DFS
	TSet<int32> TargetIndicesNeedingSearch;
	for (const TPair<FName, int32>& Pair : TargetPackageIndices)
	{
		if (TargetPackageActorInfos[Pair.Value].IsEmpty())
		{
			TargetIndicesNeedingSearch.Add(Pair.Value);
		}
	}

	if (ParentTask.ShouldCancel())
	{
		UE_LOGFMT(LogObjectToActorResolver, Log,
			"Skipping internal actor search for {NumTargets} target(s) (cancelled by user)",
			TargetIndicesNeedingSearch.Num());
	}
	else if (!TargetIndicesNeedingSearch.IsEmpty())
	{
		if (GPerformInternalActorSearch)
		{
			UE_LOGFMT(LogObjectToActorResolver, Verbose,
				"Performing internal actor search for {NumTargets} target(s) without external actors",
				TargetIndicesNeedingSearch.Num());

			PerformBatchedReferenceChainSearch(TargetIndicesNeedingSearch);
		}
		else
		{
			UE_LOGFMT(LogObjectToActorResolver, Log,
				"Skipping internal actor search for {NumTargets} target(s) (disabled by GPerformInternalActorSearch)",
				TargetIndicesNeedingSearch.Num());
		}
	}

	TMap<FName, TSet<FActorInfo>> PackageToActorInfos;
	PackageToActorInfos.Reserve(TargetPackageIndices.Num());
	int32 NumTargetsWithActors = 0;
	int32 NumTargetsWithoutActors = 0;
	for (const TPair<FName, int32>& Pair : TargetPackageIndices)
	{
		const TSet<int32>& ActorIndices = TargetPackageActorInfos[Pair.Value];
		if (!ActorIndices.IsEmpty())
		{
			++NumTargetsWithActors;
		}
		else
		{
			++NumTargetsWithoutActors;
		}

		// Materialize FActorInfos from interned indices for the public boundary.
		TSet<FActorInfo> OutActors;
		OutActors.Reserve(ActorIndices.Num());
		for (int32 ActorIdx : ActorIndices)
		{
			OutActors.Emplace(ActorInfoPool[ActorIdx]);
		}
		PackageToActorInfos.Add(Pair.Key, MoveTemp(OutActors));
	}

	UE_LOGFMT(LogObjectToActorResolver, Verbose,
		"Completed dependency map build: {NumTargetsWithActors}/{NumTotalTargets} targets found actors, {NumTargetsWithoutActors} without actors",
		NumTargetsWithActors,
		TargetPackageIndices.Num(),
		NumTargetsWithoutActors);

	return PackageToActorInfos;
}

// Slice [Offsets[Index], Offsets[Index + 1]) of a compressed-sparse-row buffer; empty when the element has no entries.
// Pure and read-only, so safe to call from the parallel write loop. Replaces the per-structure range lambdas.
static TConstArrayView<int32> CsrSlice(TConstArrayView<int32> Buffer, TConstArrayView<int32> Offsets, int32 Index)
{
	return Buffer.Slice(Offsets[Index], Offsets[Index + 1] - Offsets[Index]);
}

// Breadth-first gather of every package reachable from RootPackageName. Assigns each discovered package a dense
// vertex id (OutKeys[v] = package, OutKeyToVertex[package] = v) and records its dependency package names in
// OutAdjacency, ready for normalization by ConvertToGraph.
static void GatherReachablePackages(
	IAssetRegistry& AssetRegistry,
	FName RootPackageName,
	TArray<FName>& OutKeys,
	TMap<FName, int32>& OutKeyToVertex,
	TMap<FName, TArray<FName>>& OutAdjacency)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ObjectToActorResolver_GatherPackages);
	auto Discover = [&OutKeys, &OutKeyToVertex](FName Pkg) -> bool
	{
		int32& Vertex = OutKeyToVertex.FindOrAdd(Pkg, INDEX_NONE);
		if (Vertex != INDEX_NONE)
		{
			return false;
		}
		Vertex = OutKeys.Add(Pkg);
		return true;
	};

	TArray<FName> Worklist;
	Discover(RootPackageName);
	Worklist.Add(RootPackageName);

	TArray<FAssetIdentifier> Deps;
	while (!Worklist.IsEmpty())
	{
		const FName Cur = Worklist.Pop(EAllowShrinking::No);
		Deps.Reset();
		AssetRegistry.GetDependencies(FAssetIdentifier(Cur), Deps);
		TArray<FName>& Adj = OutAdjacency.Add(Cur);
		Adj.Reserve(Deps.Num());
		for (const FAssetIdentifier& Dep : Deps)
		{
			Adj.Add(Dep.PackageName);
			if (Discover(Dep.PackageName))
			{
				Worklist.Add(Dep.PackageName);
			}
		}
	}
}

// Break actor -> owning-world back-edges in the adjacency. Without this, external actors (which depend on their
// world/level) plus the world (which transitively reaches them) collapse into one giant strongly-connected component
// whose actor set is inherited by every object below it - the "all actors reference everything" symptom. Cutting only
// the owning-world edge preserves forward cross-world references such as a Level Instance actor referencing its
// sub-world, so nested actors stay reachable and correctly attributed.
static void CutOwningWorldEdges(
	TConstArrayView<FName> Keys,
	TConstArrayView<FName> OwningWorldOfVertex,
	TMap<FName, TArray<FName>>& Adjacency)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ObjectToActorResolver_CutBackEdges);
	for (int32 Vertex = 0; Vertex < Keys.Num(); ++Vertex)
	{
		const FName OwningWorld = OwningWorldOfVertex[Vertex];
		if (!OwningWorld.IsNone())
		{
			Adjacency.FindChecked(Keys[Vertex]).Remove(OwningWorld);
		}
	}
}

// Map each input vertex to its group (OutGroupOfVertex) and aggregate per-group actor sets in CSR form
// (OutGroupActorBuffer / OutGroupActorOffsets). GroupMembers is iterated in topological order, so groups are numbered
// root->leaf. Built by appending each group's deduped actor set in group order, so each slice is contiguous and no
// per-group allocation is needed; because the slice being deduped is always at the tail of the buffer, dropping the
// duplicate remainder is a plain truncation. OutGroupHasActors[g] is set iff group g owns >=1 actor.
static void BuildGroupActors(
	const Graph::FMappingOneToMany& GroupMembers,
	int32 NumVertices,
	const TArray<int32>& VertexActorBuffer,
	const TArray<int32>& VertexActorOffsets,
	TArray<int32>& OutGroupOfVertex,
	TBitArray<>& OutGroupHasActors,
	TArray<int32>& OutGroupActorBuffer,
	TArray<int32>& OutGroupActorOffsets)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ObjectToActorResolver_BuildGroups);
	const int32 NumGroups = GroupMembers.Mapping.Num();
	OutGroupOfVertex.Init(INDEX_NONE, NumVertices);
	OutGroupHasActors.Init(false, NumGroups);
	OutGroupActorOffsets.SetNumUninitialized(NumGroups + 1);
	for (int32 Group = 0; Group < NumGroups; ++Group)
	{
		const int32 Start = OutGroupActorBuffer.Num();
		OutGroupActorOffsets[Group] = Start;
		for (Graph::FVertex Vertex : GroupMembers.Mapping[Group])
		{
			OutGroupOfVertex[Vertex] = Group;
			OutGroupActorBuffer.Append(CsrSlice(VertexActorBuffer, VertexActorOffsets, Vertex)); // Empty for non-actor vertices.
		}
		const TArrayView<int32> AppendedView = MakeArrayView(OutGroupActorBuffer).RightChop(Start);
		if (!AppendedView.IsEmpty())
		{
			OutGroupHasActors[Group] = true;
			Algo::Sort(AppendedView);
			OutGroupActorBuffer.SetNum(Start + Algo::Unique(AppendedView), EAllowShrinking::No);
		}
	}
	OutGroupActorOffsets[NumGroups] = OutGroupActorBuffer.Num();
}

// Propagate referencing actors over the condensation DAG, returning ReferencingActors where ReferencingActors[g] is
// the sorted set of actor groups that transitively reference (reach) group g.
//
// Pull/wavefront formulation: each group gathers its set from its referrers (predecessors - groups with an edge into
// it), so a group writes only its own slot and reads only its predecessors'. Groups are layered by longest path from
// a root; within a layer every group's predecessors sit in earlier layers (already final) and no two groups in a
// layer touch each other, so each layer is computed in parallel with no races. Output is identical to a serial pass.
static TArray<TArray<int32>> PropagateReferencingActors(
	TConstArrayView<TConstArrayView<Graph::FVertex>> EdgeLists,
	const Graph::FMappingOneToMany& GroupMembers,
	const TArray<int32>& GroupOfVertex,
	const TBitArray<>& GroupHasActors)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ObjectToActorResolver_Propagate);
	const int32 NumGroups = GroupMembers.Mapping.Num();

	// Deduped predecessor (referrer) lists: GroupPredecessors[T] = groups with an edge into T. An edge Vertex ->
	// TargetVertex means Vertex references TargetVertex, so Vertex's group is a referrer of TargetVertex's group;
	// referrers have a smaller (earlier) topological group index than their referents.
	TArray<TArray<int32>> GroupPredecessors;
	GroupPredecessors.SetNum(NumGroups);
	for (int32 Group = 0; Group < NumGroups; ++Group)
	{
		for (Graph::FVertex Vertex : GroupMembers.Mapping[Group])
		{
			for (Graph::FVertex TargetVertex : EdgeLists[Vertex])
			{
				const int32 TargetGroup = GroupOfVertex[TargetVertex];
				if (TargetGroup != Group) // Skip intra-group edges.
				{
					GroupPredecessors[TargetGroup].Add(Group);
				}
			}
		}
	}
	for (TArray<int32>& Predecessors : GroupPredecessors)
	{
		if (Predecessors.Num() > 1)
		{
			Predecessors.Sort();
			Predecessors.SetNum(Algo::Unique(Predecessors), EAllowShrinking::No);
		}
	}

	// Layer groups by longest path from a root: Level[T] = 1 + max(Level[predecessor]). Predecessors have a smaller
	// group index (topological order), so a single forward sweep computes all levels.
	TArray<int32> Level;
	Level.SetNumZeroed(NumGroups);
	int32 NumLevels = 0;
	for (int32 Group = 0; Group < NumGroups; ++Group)
	{
		int32 GroupLevel = 0;
		for (int32 Predecessor : GroupPredecessors[Group])
		{
			GroupLevel = FMath::Max(GroupLevel, Level[Predecessor] + 1);
		}
		Level[Group] = GroupLevel;
		NumLevels = FMath::Max(NumLevels, GroupLevel + 1);
	}

	TArray<TArray<int32>> Layers;
	Layers.SetNum(NumLevels);
	int32 WidestLayer = 0;
	for (int32 Group = 0; Group < NumGroups; ++Group)
	{
		TArray<int32>& Layer = Layers[Level[Group]];
		Layer.Add(Group);
		WidestLayer = FMath::Max(WidestLayer, Layer.Num());
	}
	UE_LOGFMT(LogObjectToActorResolver, Display,
		"Propagate: {NumGroups} groups across {NumLevels} levels, widest level {Widest}",
		NumGroups, NumLevels, WidestLayer);

	// Compute layer by layer; each group gathers its referrers' (already-final) sets into its own slot. Layers wide
	// enough to be worth the task overhead run in parallel; narrow layers run inline.
	TArray<TArray<int32>> ReferencingActors;
	ReferencingActors.SetNum(NumGroups);
	auto GatherGroup = [&ReferencingActors, &GroupPredecessors, &GroupHasActors](int32 Group)
	{
		TArray<int32>& Out = ReferencingActors[Group];
		for (int32 Predecessor : GroupPredecessors[Group])
		{
			Out.Append(ReferencingActors[Predecessor]);
			if (GroupHasActors[Predecessor])
			{
				Out.Add(Predecessor);
			}
		}
		if (Out.Num() > 1)
		{
			Out.Sort();
			Out.SetNum(Algo::Unique(Out), EAllowShrinking::No);
		}
	};

	static constexpr int32 ParallelLayerThreshold = 256;
	for (const TArray<int32>& Layer : Layers)
	{
		if (Layer.Num() >= ParallelLayerThreshold)
		{
			ParallelFor(Layer.Num(), [&Layer, &GatherGroup](int32 Index) { GatherGroup(Layer[Index]); });
		}
		else
		{
			for (int32 Group : Layer)
			{
				GatherGroup(Group);
			}
		}
	}
	return ReferencingActors;
}

void FBuildPackageDependencyMapBuilder::CollectActorsForPackage(FName PackageName, TArray<int32>& OutActorIndices, FName& OutOwningWorld)
{
	// An actor here is an external-actor (OFPA) package that resolves to >=1 actor asset. A path-only match that
	// yields no actors is intentionally not treated as an actor.
	if (!FNameBuilder(PackageName).ToView().Contains(ExternalActorsFolderName, ESearchCase::IgnoreCase))
	{
		return;
	}
	Assets.Reset();
	AssetRegistry.GetAssetsByPackageName(PackageName, Assets, true);
	for (const FAssetData& AssetData : Assets)
	{
		FSoftObjectPath ActorPath = AssetData.GetSoftObjectPath();
		FGuid ActorGuid;
#if WITH_EDITOR
		if (const TUniquePtr<FWorldPartitionActorDesc> ActorDesc =
			FWorldPartitionActorDescUtils::GetActorDescriptorFromAssetData(AssetData))
		{
			ActorGuid = ActorDesc->GetGuid();
			// The actor desc's soft path is the actor's runtime path (World.World:PersistentLevel.Actor), so its
			// package is the actor's owning world/level - the back-edge we cut to avoid the world<->actor cycle.
			if (OutOwningWorld.IsNone())
			{
				OutOwningWorld = ActorDesc->GetActorSoftPath().GetLongPackageFName();
			}
		}
#endif // WITH_EDITOR
		OutActorIndices.Add(InternActorInfo(FActorInfo(MoveTemp(ActorPath), MoveTemp(ActorGuid))));
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Graph-based object-to-actor resolver. For every target package, finds the full set of external-actor (OFPA)
// packages that transitively reference it -- a superset of the DFS resolver above, which records only the
// nearest-to-root actor per path. ExecuteViaGraph() orchestrates the pipeline; each step is one helper, in order:
//
//   GatherReachablePackages        BFS the AssetRegistry dependency graph from the root -> vertices + adjacency.
//   CollectActorsForPackage        Per vertex: the actor(s) it owns (OFPA) and its owning world.
//   CutOwningWorldEdges            Drop actor -> owning-world edges (breaks the world<->actor cycle; see below).
//   ConvertToGraph                 Normalize adjacency into GraphConvert.h's FGraph form.        (GraphConvert.h)
//   TryConstructCondensationGraph  Collapse cycles into a DAG, topologically sorted root->leaf.  (GraphConvert.h)
//   BuildGroupActors               Map vertex -> group; gather each group's owned actors.
//   PropagateReferencingActors     For each group, the actor groups that transitively reach it.
//   write + materialize            Expand each target's reaching groups into its actor set.
//
// A "group" is a strongly-connected component of the dependency graph, collapsed to one node by condensation; a
// package on no cycle is its own singleton group (the common case). Named "group" rather than "component" to avoid
// confusion with other engine terminology. The condensation and topological sort come from GraphConvert.h; this code owns
// the gather, the actor bookkeeping, and the propagation.
//
// Example (X -> Y means "X references Y"). Root world W owns external-actor packages EA1, EA2 (actors A1, A2); both
// actors reference a shared mesh M and, being OFPA, their owning world W:
//     W -> EA1, EA2 ;  EA1 -> M, W ;  EA2 -> M, W
// CutOwningWorldEdges drops EA1->W and EA2->W; without it, W->EA1->W is a cycle and W/EA1/EA2 condense into one
// group whose actors are inherited by everything below it (every object would reference every actor). The cut graph
// is acyclic, so propagation yields ReferencingActors[M] = {EA1, EA2}, i.e. M -> {A1, A2} -- the shared mesh is
// attributed to both actors.
//
// Invariant: condensation numbers groups in topological order, so a group's referrers have a smaller group index;
// PropagateReferencingActors relies on this to layer the DAG and run each layer in parallel.
TMap<FName, TSet<FActorInfo>> FBuildPackageDependencyMapBuilder::ExecuteViaGraph()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FBuildPackageDependencyMapBuilder_ExecuteViaGraph);

	const FAssetIdentifier RootAssetIdentifier(RootPackage.GetLongPackageFName());
	// We don't want to bother recording actor references to the root world package.
	TargetPackageIndices.Remove(RootAssetIdentifier.PackageName);
	RootWorld = RootPackage.Get(); // Used by the reference-chain fallback.
	if (!RootWorld)
	{
		UE_LOGFMT(LogObjectToActorResolver, Warning,
			"Root world package {PackageName} not loaded, actor references may be incomplete",
			RootPackage.ToSoftObjectPath());
	}

	FScopedSlowTask SlowTask(3.0f, NSLOCTEXT("ObjectToActorResolver", "ResolveActorReferences", "Resolving actor references"));
	SlowTask.MakeDialog(/*bShowCancelButton=*/true);

	// Gather the packages reachable from the root and their dependency adjacency.
	SlowTask.EnterProgressFrame(1.0f, NSLOCTEXT("ObjectToActorResolver", "CollectDependencies", "Collecting package dependencies"));
	TArray<FName> Keys; // Vertex i corresponds to package Keys[i].
	TMap<FName, int32> KeyToVertex;
	TMap<FName, TArray<FName>> Adjacency;
	GatherReachablePackages(AssetRegistry, RootAssetIdentifier.PackageName, Keys, KeyToVertex, Adjacency);

	const int32 NumVertices = Keys.Num();

	// Detect actor packages per vertex into the VertexActor* CSR buffers (flat index buffer + per-vertex offsets), and
	// capture each external actor's owning world so its back-edge can be cut before condensing.
	TArray<int32> VertexActorBuffer;
	TArray<int32> VertexActorOffsets;
	VertexActorOffsets.SetNumUninitialized(NumVertices + 1);
	TArray<FName> OwningWorldOfVertex; // Owning world/level package per actor vertex (NAME_None for non-actors).
	OwningWorldOfVertex.Init(NAME_None, NumVertices);
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FBuildPackageDependencyMapBuilder_DetectActors);
		for (int32 Vertex = 0; Vertex < NumVertices; ++Vertex)
		{
			VertexActorOffsets[Vertex] = VertexActorBuffer.Num();
			CollectActorsForPackage(Keys[Vertex], VertexActorBuffer, OwningWorldOfVertex[Vertex]);
		}
		VertexActorOffsets[NumVertices] = VertexActorBuffer.Num();
	}

	// Always required for correctness: without cutting the actor -> owning-world back-edges, the world and (nearly)
	// all actors collapse into a single group and every object is attributed every actor. See CutOwningWorldEdges.
	CutOwningWorldEdges(Keys, OwningWorldOfVertex, Adjacency);

	Graph::FGraph DependencyGraph;
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FBuildPackageDependencyMapBuilder_ConvertToGraph);
		DependencyGraph = ConvertToGraph(Keys,
			[&Adjacency](FName Key) -> const TArray<FName>& { return Adjacency.FindChecked(Key); },
			Graph::EConvertToGraphOptions::Shrink);
	}

	// Condense cycles into a DAG (topologically sorted root->leaf). Condensation may be empty on the acyclic
	// fast-path; GroupMembers (group -> member vertices, in topological order) is what the steps below rely on.
	SlowTask.EnterProgressFrame(1.0f, NSLOCTEXT("ObjectToActorResolver", "OrderDependencies", "Ordering dependencies"));
	Graph::FGraph Condensation;
	Graph::FMappingOneToMany GroupMembers;
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FBuildPackageDependencyMapBuilder_Condense);
		TryConstructCondensationGraph(DependencyGraph.EdgeLists, Condensation, &GroupMembers, /*OutInputVertexToCondensationVertex*/ nullptr, Graph::EConvertToGraphOptions::Shrink);
	}

	// Map vertices to groups and aggregate per-group actor sets (CSR), then log the group structure.
	TArray<int32> GroupOfVertex;
	TBitArray<> GroupHasActors;
	TArray<int32> GroupActorBuffer;
	TArray<int32> GroupActorOffsets;
	BuildGroupActors(GroupMembers, NumVertices, VertexActorBuffer, VertexActorOffsets,
		GroupOfVertex, GroupHasActors, GroupActorBuffer, GroupActorOffsets);

	// Propagate "referencing actors" over the condensation DAG.
	// ReferencingActors[g] = sorted set of actor groups that reference group g.
	SlowTask.EnterProgressFrame(1.0f, NSLOCTEXT("ObjectToActorResolver", "PropagateReferences", "Resolving references"));
	const TArray<TArray<int32>> ReferencingActors = PropagateReferencingActors(DependencyGraph.EdgeLists, GroupMembers, GroupOfVertex, GroupHasActors);

	// Flatten the target set (a TMap) so the per-target write and materialize below can run in parallel.
	TArray<TPair<FName, int32>> Targets = TargetPackageIndices.Array();

	// Write each target's referencing actors into a flat per-target buffer (interned indices). Kept graph-local rather
	// than written into the shared TargetPackageActorInfos, so the DFS path and the fallback are untouched; a flat array
	// also avoids per-element set hashing. Disjoint by construction (an actor index belongs to exactly one group, and a
	// target's label groups are distinct), so no dedup is needed here. Parallel-safe: each target writes its own slot.
	TArray<TArray<int32>> GraphTargetActors;
	GraphTargetActors.SetNum(NumTargetPackages);
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FBuildPackageDependencyMapBuilder_WriteTargetSets);
		ParallelFor(Targets.Num(), [&](int32 Index)
		{
			const TPair<FName, int32>& Pair = Targets[Index];
			const int32* VertexPtr = KeyToVertex.Find(Pair.Key);
			if (!VertexPtr)
			{
				return; // Target not reachable from the root -> stays empty -> handled by the fallback below.
			}
			const int32 Group = GroupOfVertex[*VertexPtr];
			TArray<int32>& OutActors = GraphTargetActors[Pair.Value];
			for (int32 ActorGroup : ReferencingActors[Group])
			{
				OutActors.Append(CsrSlice(GroupActorBuffer, GroupActorOffsets, ActorGroup));
			}
			// Self-attribution: a target that is itself an actor group references its own actors.
			if (GroupHasActors[Group])
			{
				OutActors.Append(CsrSlice(GroupActorBuffer, GroupActorOffsets, Group));
			}
		});
	}

	// Reference-chain fallback for targets the graph left empty (writes into the shared TargetPackageActorInfos).
	TSet<int32> TargetIndicesNeedingSearch;
	for (const TPair<FName, int32>& Pair : TargetPackageIndices)
	{
		if (GraphTargetActors[Pair.Value].IsEmpty())
		{
			TargetIndicesNeedingSearch.Add(Pair.Value);
		}
	}
	if (GPerformInternalActorSearch && !TargetIndicesNeedingSearch.IsEmpty() && !SlowTask.ShouldCancel())
	{
		PerformBatchedReferenceChainSearch(TargetIndicesNeedingSearch);
	}

	// Materialize the public map. Each target is filled by exactly one source: the graph (GraphTargetActors) or, when
	// the graph left it empty, the reference-chain fallback (TargetPackageActorInfos). Build each FActorInfo set in
	// parallel (independent slots; ActorInfoPool is read-only), then assemble the map single-threaded (TMap::Add is not
	// thread-safe). The TSet<FActorInfo> also dedups, so any stray duplicate indices are harmless.
	TMap<FName, TSet<FActorInfo>> PackageToActorInfos;
	PackageToActorInfos.Reserve(Targets.Num());
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FBuildPackageDependencyMapBuilder_Materialize);
		TArray<TSet<FActorInfo>> OutSets;
		OutSets.SetNum(Targets.Num());
		ParallelFor(Targets.Num(), [&](int32 Index)
		{
			const int32 TargetIndex = Targets[Index].Value;
			const TArray<int32>& GraphActors = GraphTargetActors[TargetIndex];
			TSet<FActorInfo>& OutActors = OutSets[Index];
			if (!GraphActors.IsEmpty())
			{
				OutActors.Reserve(GraphActors.Num());
				for (int32 ActorIdx : GraphActors)
				{
					OutActors.Emplace(ActorInfoPool[ActorIdx]);
				}
			}
			else
			{
				const TSet<int32>& FallbackActors = TargetPackageActorInfos[TargetIndex];
				OutActors.Reserve(FallbackActors.Num());
				for (int32 ActorIdx : FallbackActors)
				{
					OutActors.Emplace(ActorInfoPool[ActorIdx]);
				}
			}
		});
		for (int32 Index = 0; Index < Targets.Num(); ++Index)
		{
			PackageToActorInfos.Add(Targets[Index].Key, MoveTemp(OutSets[Index]));
		}
	}
	return PackageToActorInfos;
}

TMap<FName, TSet<FActorInfo>> FBuildPackageDependencyMapBuilder::Execute()
{
	const double StartSeconds = FPlatformTime::Seconds();
	TMap<FName, TSet<FActorInfo>> Result = GUseGraphResolver ? ExecuteViaGraph() : ExecuteViaDFS();
	const double ElapsedSeconds = FPlatformTime::Seconds() - StartSeconds;

	int32 NumTargetsWithActors = 0;
	int32 NumActorRefs = 0;
	for (const TPair<FName, TSet<FActorInfo>>& Pair : Result)
	{
		if (!Pair.Value.IsEmpty())
		{
			++NumTargetsWithActors;
			NumActorRefs += Pair.Value.Num();
		}
	}
	UE_LOGFMT(LogObjectToActorResolver, Display,
		"ObjectToActorResolver finished: mode={Mode}, {Elapsed}s, {NumTargets} targets, {NumWithActors} with actor(s), {NumActorRefs} total actor refs",
		GUseGraphResolver ? TEXT("Graph") : TEXT("DFS"),
		ElapsedSeconds,
		Result.Num(),
		NumTargetsWithActors,
		NumActorRefs);
	return Result;
}
} // namespace UE::Insights::ObjectProfiler

#undef LOCTEXT_NAMESPACE

#endif	// WITH_EDITOR || defined(__INTELLISENSE__)