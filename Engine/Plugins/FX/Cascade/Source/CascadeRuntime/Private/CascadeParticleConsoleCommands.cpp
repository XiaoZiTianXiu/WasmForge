// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/StaticMesh.h"
#include "FXSystemAsset.h"
#include "FXSystemComponent.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/OutputDevice.h"
#include "ParticleEmitterInstances.h"
#include "ParticleHelper.h"
#include "Particles/ParticleEmitter.h"
#include "Particles/ParticleLODLevel.h"
#include "Particles/ParticleModule.h"
#include "Particles/ParticleModuleRequired.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Particles/Spawn/ParticleModuleSpawn.h"
#include "Particles/TypeData/ParticleModuleTypeDataBase.h"
#include "Particles/TypeData/ParticleModuleTypeDataMesh.h"
#include "Serialization/ArchiveCountMem.h"
#include "UnrealEngine.h"
#include "UObject/UObjectIterator.h"

extern CASCADERUNTIME_API bool GbEnableGameThreadLODCalculation;
extern CASCADERUNTIME_API bool GTrackParticleRenderingStats;
extern CASCADERUNTIME_API float GTimeBetweenParticleRenderStatCaptures;
extern CASCADERUNTIME_API float GMinParticleDrawTimeToTrack;

#if STATS
static FAutoConsoleCommandWithOutputDevice GDumpParticleMemCommand(
	TEXT("DUMPPARTICLEMEM"),
	TEXT("Dumps particle memory stats."),
	FConsoleCommandWithOutputDeviceDelegate::CreateStatic([](FOutputDevice& Ar)
	{
		FParticleMemoryStatManager::DumpParticleMemoryStats(Ar);
	}));
#endif

static FAutoConsoleCommandWithOutputDevice GParticleMeshUsageCommand(
	TEXT("PARTICLEMESHUSAGE"),
	TEXT("Lists static meshes referenced by particle systems, sorted by resource size."),
	FConsoleCommandWithOutputDeviceDelegate::CreateStatic([](FOutputDevice& Ar)
	{
		// Mapping from static mesh to particle systems using it.
		TMultiMap<UStaticMesh*, UParticleSystem*> StaticMeshToParticleSystemMap;
		// Unique array of referenced static meshes, used for sorting and index into map.
		TArray<UStaticMesh*> UniqueReferencedMeshes;

		// Iterate over all mesh modules to find and keep track of mesh to system mappings.
		for (TObjectIterator<UParticleModuleTypeDataMesh> It; It; ++It)
		{
			UStaticMesh* StaticMesh = It->Mesh;
			if (StaticMesh)
			{
				UParticleSystem* ParticleSystem = nullptr;
				UObject* Outer = It->GetOuter();
				while (Outer && !ParticleSystem)
				{
					ParticleSystem = Cast<UParticleSystem>(Outer);
					Outer = Outer->GetOuter();
				}

				if (ParticleSystem)
				{
					StaticMeshToParticleSystemMap.AddUnique(StaticMesh, ParticleSystem);
					UniqueReferencedMeshes.AddUnique(StaticMesh);
				}
			}
		}

		struct FCompareUStaticMeshByResourceSize
		{
			FORCEINLINE bool operator()(UStaticMesh& A, UStaticMesh& B) const
			{
				const SIZE_T ResourceSizeA = A.GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal);
				const SIZE_T ResourceSizeB = B.GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal);
				return ResourceSizeB < ResourceSizeA;
			}
		};

		UniqueReferencedMeshes.Sort(FCompareUStaticMeshByResourceSize());

		int32 TotalSize = 0;
		for (int32 StaticMeshIndex = 0; StaticMeshIndex < UniqueReferencedMeshes.Num(); StaticMeshIndex++)
		{
			UStaticMesh* StaticMesh = UniqueReferencedMeshes[StaticMeshIndex];
			const SIZE_T StaticMeshResourceSize = StaticMesh->GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal);
			TotalSize += StaticMeshResourceSize;
		}

		Ar.Logf(TEXT("%5i KByte of static meshes referenced by particle systems:"), TotalSize / 1024);
		for (int32 StaticMeshIndex = 0; StaticMeshIndex < UniqueReferencedMeshes.Num(); StaticMeshIndex++)
		{
			UStaticMesh* StaticMesh = UniqueReferencedMeshes[StaticMeshIndex];

			TArray<UParticleSystem*> ParticleSystems;
			StaticMeshToParticleSystemMap.MultiFind(StaticMesh, ParticleSystems);

			const SIZE_T StaticMeshResourceSize = StaticMesh->GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal);

			Ar.Logf(TEXT("%5i KByte  %s"), StaticMeshResourceSize / 1024, *StaticMesh->GetFullName());
			for (int32 ParticleSystemIndex = 0; ParticleSystemIndex < ParticleSystems.Num(); ParticleSystemIndex++)
			{
				UParticleSystem* ParticleSystem = ParticleSystems[ParticleSystemIndex];
				Ar.Logf(TEXT("             %s"), *ParticleSystem->GetFullName());
			}
		}
	}));

namespace CascadeParticleConsoleCommands_Private
{
	class FParticleSystemUsage
	{
	public:
		UParticleSystem* Template = nullptr;
		int32 Count = 0;
		int32 ActiveTotal = 0;
		int32 MaxActiveTotal = 0;
		int32 StoredMaxActiveTotal = 0;

		TArray<int32> EmitterActiveTotal;
		TArray<int32> EmitterMaxActiveTotal;
		TArray<int32> EmitterStoredMaxActiveTotal;
	};
}

static FAutoConsoleCommandWithArgsAndOutputDevice GDumpParticleCountsCommand(
	TEXT("DUMPPARTICLECOUNTS"),
	TEXT("Dumps active particle counts. Optional args: USAGE (verbose + usage summary), USAGEONLY (usage summary only)."),
	FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic([](const TArray<FString>& Args, FOutputDevice& Ar)
	{
		using CascadeParticleConsoleCommands_Private::FParticleSystemUsage;

		TMap<UParticleSystem*, FParticleSystemUsage> UsageMap;

		const bool bTrackUsage = Args.Num() > 0 && Args[0].Equals(TEXT("USAGE"), ESearchCase::IgnoreCase);
		const bool bTrackUsageOnly = Args.Num() > 0 && Args[0].Equals(TEXT("USAGEONLY"), ESearchCase::IgnoreCase);

		for (TObjectIterator<UObject> It; It; ++It)
		{
			UParticleSystemComponent* PSysComp = Cast<UParticleSystemComponent>(*It);
			if (PSysComp)
			{
				FParticleSystemUsage* Usage = nullptr;

				if (bTrackUsageOnly == false)
				{
					Ar.Logf(TEXT("ParticleSystemComponent %s"), *(PSysComp->GetName()));
				}

				UParticleSystem* PSysTemplate = PSysComp->Template;
				if (PSysTemplate != nullptr)
				{
					if (bTrackUsage || bTrackUsageOnly)
					{
						FParticleSystemUsage* pUsage = UsageMap.Find(PSysTemplate);
						if (pUsage == nullptr)
						{
							FParticleSystemUsage TempUsage;
							TempUsage.Template = PSysTemplate;
							TempUsage.Count = 1;

							UsageMap.Add(PSysTemplate, TempUsage);
							Usage = UsageMap.Find(PSysTemplate);
							check(Usage);
						}
						else
						{
							Usage = pUsage;
							Usage->Count++;
						}
					}
					if (bTrackUsageOnly == false)
					{
						Ar.Logf(TEXT("\tTemplate         : %s"), *(PSysTemplate->GetPathName()));
					}
				}
				else
				{
					if (bTrackUsageOnly == false)
					{
						Ar.Logf(TEXT("\tTemplate         : %s"), TEXT("NULL"));
					}
				}

				int32 TotalActiveCount = 0;
				if (bTrackUsageOnly == false)
				{
					Ar.Logf(TEXT("\tEmitterCount     : %d"), PSysComp->EmitterInstances.Num());
				}

				if (PSysComp->EmitterInstances.Num() > 0)
				{
					for (int32 EmitterIndex = 0; EmitterIndex < PSysComp->EmitterInstances.Num(); EmitterIndex++)
					{
						FParticleEmitterInstance* EmitInst = PSysComp->EmitterInstances[EmitterIndex];
						if (EmitInst)
						{
							UParticleLODLevel* LODLevel = EmitInst->SpriteTemplate ? ToRawPtr(EmitInst->SpriteTemplate->LODLevels[0]) : nullptr;
							if (bTrackUsageOnly == false)
							{
								Ar.Logf(TEXT("\t\tEmitter %2d:\tActive = %4d\tMaxActive = %4d"),
									EmitterIndex, EmitInst->ActiveParticles, EmitInst->MaxActiveParticles);
							}
							TotalActiveCount += EmitInst->MaxActiveParticles;
							if (bTrackUsage || bTrackUsageOnly)
							{
								check(Usage);
								Usage->ActiveTotal += EmitInst->ActiveParticles;
								Usage->MaxActiveTotal += EmitInst->MaxActiveParticles;
								Usage->StoredMaxActiveTotal += EmitInst->MaxActiveParticles;
								if (Usage->EmitterActiveTotal.Num() <= EmitterIndex)
								{
									int32 CheckIndex;
									CheckIndex = Usage->EmitterActiveTotal.AddZeroed(1);
									check(CheckIndex == EmitterIndex);
									CheckIndex = Usage->EmitterMaxActiveTotal.AddZeroed(1);
									check(CheckIndex == EmitterIndex);
									CheckIndex = Usage->EmitterStoredMaxActiveTotal.AddZeroed(1);
									check(CheckIndex == EmitterIndex);
								}
								Usage->EmitterActiveTotal[EmitterIndex] = Usage->EmitterActiveTotal[EmitterIndex] + EmitInst->ActiveParticles;
								Usage->EmitterMaxActiveTotal[EmitterIndex] = Usage->EmitterMaxActiveTotal[EmitterIndex] + EmitInst->MaxActiveParticles;
								Usage->EmitterStoredMaxActiveTotal[EmitterIndex] = Usage->EmitterStoredMaxActiveTotal[EmitterIndex] + EmitInst->MaxActiveParticles;
							}
						}
						else
						{
							if (bTrackUsageOnly == false)
							{
								Ar.Logf(TEXT("\t\tEmitter %2d:\tActive = %4d\tMaxActive = %4d"), EmitterIndex, 0, 0);
							}
						}
					}
				}
				else if (PSysTemplate != nullptr)
				{
					for (int32 EmitterIndex = 0; EmitterIndex < PSysTemplate->Emitters.Num(); EmitterIndex++)
					{
						UParticleEmitter* Emitter = PSysTemplate->Emitters[EmitterIndex];
						if (Emitter)
						{
							int32 MaxActive = 0;

							for (int32 LODIndex = 0; LODIndex < Emitter->LODLevels.Num(); LODIndex++)
							{
								UParticleLODLevel* LODLevel = Emitter->LODLevels[LODIndex];
								if (LODLevel)
								{
									if (LODLevel->PeakActiveParticles > MaxActive)
									{
										MaxActive = LODLevel->PeakActiveParticles;
									}
								}
							}

							if (bTrackUsage || bTrackUsageOnly)
							{
								check(Usage);
								Usage->StoredMaxActiveTotal += MaxActive;
								if (Usage->EmitterStoredMaxActiveTotal.Num() <= EmitterIndex)
								{
									int32 CheckIndex;
									CheckIndex = Usage->EmitterActiveTotal.AddZeroed(1);
									check(CheckIndex == EmitterIndex);
									CheckIndex = Usage->EmitterMaxActiveTotal.AddZeroed(1);
									check(CheckIndex == EmitterIndex);
									CheckIndex = Usage->EmitterStoredMaxActiveTotal.AddZeroed(1);
									check(CheckIndex == EmitterIndex);
								}
								Usage->EmitterStoredMaxActiveTotal[EmitterIndex] = Usage->EmitterStoredMaxActiveTotal[EmitterIndex] + MaxActive;
							}
						}
					}
				}
				if (bTrackUsageOnly == false)
				{
					Ar.Logf(TEXT("\tTotalActiveCount : %d"), TotalActiveCount);
				}
			}
		}

		if (bTrackUsage || bTrackUsageOnly)
		{
			Ar.Logf(TEXT("PARTICLE USAGE DUMP:"));
			for (TMap<UParticleSystem*, FParticleSystemUsage>::TIterator It(UsageMap); It; ++It)
			{
				FParticleSystemUsage& Usage = It.Value();
				UParticleSystem* Template = Usage.Template;
				check(Template);

				Ar.Logf(TEXT("\tParticleSystem..%s"), *(Usage.Template->GetPathName()));
				Ar.Logf(TEXT("\t\tCount.....................%d"), Usage.Count);
				Ar.Logf(TEXT("\t\tActiveTotal...............%5d"), Usage.ActiveTotal);
				Ar.Logf(TEXT("\t\tMaxActiveTotal............%5d (%4d per instance)"), Usage.MaxActiveTotal, (Usage.MaxActiveTotal / Usage.Count));
				Ar.Logf(TEXT("\t\tPotentialMaxActiveTotal...%5d (%4d per instance)"), Usage.StoredMaxActiveTotal, (Usage.StoredMaxActiveTotal / Usage.Count));
				Ar.Logf(TEXT("\t\tEmitters..................%d"), Usage.EmitterActiveTotal.Num());
				check(Usage.EmitterActiveTotal.Num() == Usage.EmitterMaxActiveTotal.Num());
				for (int32 EmitterIndex = 0; EmitterIndex < Usage.EmitterActiveTotal.Num(); EmitterIndex++)
				{
					int32 EActiveTotal = Usage.EmitterActiveTotal[EmitterIndex];
					int32 EMaxActiveTotal = Usage.EmitterMaxActiveTotal[EmitterIndex];
					int32 EStoredMaxActiveTotal = Usage.EmitterStoredMaxActiveTotal[EmitterIndex];
					Ar.Logf(TEXT("\t\t\tEmitter %2d - AT = %5d, MT = %5d (%4d per emitter), Potential MT = %5d (%4d per emitter)"),
						EmitterIndex, EActiveTotal,
						EMaxActiveTotal, (EMaxActiveTotal / Usage.Count),
						EStoredMaxActiveTotal, (EStoredMaxActiveTotal / Usage.Count)
					);
				}
			}
		}
	}));

static FAutoConsoleCommandWithOutputDevice GTogglegtPsysLODCommand(
	TEXT("TOGGLEGTPSYSLOD"),
	TEXT("Toggles particle LOD determination between the game thread and render thread."),
	FConsoleCommandWithOutputDeviceDelegate::CreateStatic([](FOutputDevice& Ar)
	{
		GbEnableGameThreadLODCalculation = !GbEnableGameThreadLODCalculation;
		UE_LOG(LogParticles, Warning, TEXT("Particle LOD determination is now on the %s thread!"),
			GbEnableGameThreadLODCalculation ? TEXT("GAME") : TEXT("RENDER"));
	}));

static FAutoConsoleCommandWithArgsAndOutputDevice GTrackParticleRenderingStatsCommand(
	TEXT("TRACKPARTICLERENDERINGSTATS"),
	TEXT("Toggles particle rendering stat tracking. Optional args: [seconds-between-captures] [min-tracked-time]."),
	FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic([](const TArray<FString>& Args, FOutputDevice& Ar)
	{
		if (Args.Num() > 0)
		{
			GTimeBetweenParticleRenderStatCaptures = FCString::Atof(*Args[0]);
		}

		if (Args.Num() > 1)
		{
			GMinParticleDrawTimeToTrack = FCString::Atof(*Args[1]);
		}

		GTrackParticleRenderingStats = !GTrackParticleRenderingStats;
		if (GTrackParticleRenderingStats)
		{
			if (GetCachedScalabilityCVars().DetailMode >= DM_High)
			{
				Ar.Logf(TEXT("Currently in at least high detail mode, note that particle stats will only be captured in medium or low detail modes (eg splitscreen)."));
			}
			Ar.Logf(TEXT("Enabled particle render stat tracking with %.1fs between captures, min tracked time of %.4fs, use DUMPPARTICLERENDERINGSTATS to save results."),
				GTimeBetweenParticleRenderStatCaptures, GMinParticleDrawTimeToTrack);
		}
		else
		{
			Ar.Logf(TEXT("Disabled particle render stat tracking."));
		}
	}));

#if !UE_BUILD_SHIPPING
static FAutoConsoleCommandWithOutputDevice GCountDisabledParticleItemsCommand(
	TEXT("CountDisabledParticleItems"),
	TEXT("Counts disabled emitters, LOD levels, and modules across all loaded particle systems."),
	FConsoleCommandWithOutputDeviceDelegate::CreateStatic([](FOutputDevice& Ar)
	{
		int32 ParticleSystemCount = 0;
		int32 EmitterCount = 0;
		int32 DisabledEmitterCount = 0;
		int32 CookedOutEmitterCount = 0;
		int32 LODLevelCount = 0;
		int32 DisabledLODLevelCount = 0;
		int32 ModuleCount = 0;
		int32 DisabledModuleCount = 0;
		TMap<FString, int32> ModuleMap;
		for (TObjectIterator<UParticleSystem> It; It; ++It)
		{
			ParticleSystemCount++;

			TArray<UParticleModule*> ProcessedModules;
			TArray<UParticleModule*> DisabledModules;

			UParticleSystem* PSys = *It;
			for (int32 EmitterIdx = 0; EmitterIdx < PSys->Emitters.Num(); EmitterIdx++)
			{
				UParticleEmitter* Emitter = PSys->Emitters[EmitterIdx];
				if (Emitter != nullptr)
				{
					bool bDisabledEmitter = true;
					EmitterCount++;
					if (Emitter->bCookedOut == true)
					{
						CookedOutEmitterCount++;
					}
					for (int32 LODIdx = 0; LODIdx < Emitter->LODLevels.Num(); LODIdx++)
					{
						UParticleLODLevel* LODLevel = Emitter->LODLevels[LODIdx];
						if (LODLevel != nullptr)
						{
							LODLevelCount++;
							if (LODLevel->bEnabled == false)
							{
								DisabledLODLevelCount++;
							}
							else
							{
								bDisabledEmitter = false;
							}
							for (int32 ModuleIdx = -3; ModuleIdx < LODLevel->Modules.Num(); ModuleIdx++)
							{
								UParticleModule* Module = nullptr;
								switch (ModuleIdx)
								{
								case -3:	Module = LODLevel->RequiredModule;		break;
								case -2:	Module = LODLevel->SpawnModule;			break;
								case -1:	Module = LODLevel->TypeDataModule;		break;
								default:	Module = LODLevel->Modules[ModuleIdx];	break;
								}

								int32 DummyIdx;
								if ((Module != nullptr) && (ProcessedModules.Find(Module, DummyIdx) == false))
								{
									ModuleCount++;
									ProcessedModules.AddUnique(Module);
									if (Module->bEnabled == false)
									{
										check(DisabledModules.Find(Module, DummyIdx) == false);
										DisabledModules.AddUnique(Module);
										DisabledModuleCount++;
									}

									FString ModuleName = Module->GetClass()->GetName();
									int32* ModuleCounter = ModuleMap.Find(ModuleName);
									if (ModuleCounter == nullptr)
									{
										int32 TempInt = 0;
										ModuleMap.Add(ModuleName, TempInt);
										ModuleCounter = ModuleMap.Find(ModuleName);
									}
									check(ModuleCounter != nullptr);
									*ModuleCounter = (*ModuleCounter + 1);
								}
							}
						}
					}

					if (bDisabledEmitter)
					{
						DisabledEmitterCount++;
					}
				}
			}
		}

		UE_LOGF(LogEngine, Log, "%5d particle systems w/ %7d emitters (%5d disabled or %5.3f%% - %4d cookedout)",
			ParticleSystemCount, EmitterCount, DisabledEmitterCount, (float)DisabledEmitterCount / (float)EmitterCount, CookedOutEmitterCount);
		UE_LOGF(LogEngine, Log, "\t%8d lodlevels (%5d disabled or %5.3f%%)",
			LODLevelCount, DisabledLODLevelCount, (float)DisabledLODLevelCount / (float)LODLevelCount);
		UE_LOGF(LogEngine, Log, "\t\t%10d modules (%5d disabled or %5.3f%%)",
			ModuleCount, DisabledModuleCount, (float)DisabledModuleCount / (float)ModuleCount);
		for (TMap<FString, int32>::TIterator MapIt(ModuleMap); MapIt; ++MapIt)
		{
			FString ModuleName = MapIt.Key();
			int32 ModuleCounter = MapIt.Value();

			UE_LOGF(LogEngine, Log, "\t\t\t%4d....%ls", ModuleCounter, *ModuleName);
		}
	}));

namespace CascadeParticleConsoleCommands_Private
{
	struct FSortedParticleSet
	{
		FString Name;
		int32 Size;
		int32 PSysSize;
		int32 ModuleSize;
		int32 ComponentSize;
		int32 ComponentCount;
		FResourceSizeEx ComponentResourceSize;
		FResourceSizeEx ComponentTrueResourceSize;

		FSortedParticleSet(const FString& InName, int32 InSize, int32 InPSysSize, int32 InModuleSize,
			int32 InComponentSize, int32 InComponentCount, FResourceSizeEx InComponentResourceSize, FResourceSizeEx InComponentTrueResourceSize)
			: Name(InName)
			, Size(InSize)
			, PSysSize(InPSysSize)
			, ModuleSize(InModuleSize)
			, ComponentSize(InComponentSize)
			, ComponentCount(InComponentCount)
			, ComponentResourceSize(InComponentResourceSize)
			, ComponentTrueResourceSize(InComponentTrueResourceSize)
		{}

		FSortedParticleSet(const FString& InName)
			: Name(InName)
			, Size(0)
			, PSysSize(0)
			, ModuleSize(0)
			, ComponentSize(0)
			, ComponentCount(0)
			, ComponentResourceSize(EResourceSizeMode::EstimatedTotal)
			, ComponentTrueResourceSize(EResourceSizeMode::Exclusive)
		{}

		const FSortedParticleSet& operator+=(const FSortedParticleSet& InOther)
		{
			Size += InOther.Size;
			PSysSize += InOther.PSysSize;
			ModuleSize += InOther.ModuleSize;
			ComponentSize += InOther.ComponentSize;
			ComponentCount += InOther.ComponentCount;
			ComponentResourceSize += InOther.ComponentResourceSize;
			ComponentTrueResourceSize += InOther.ComponentTrueResourceSize;
			return *this;
		}

		void Dump(FOutputDevice& InArchive)
		{
			InArchive.Logf(TEXT("%10d,%s,%d,%d,%d,%d,%d,%d"),
				Size, *Name, PSysSize, ModuleSize, ComponentSize,
				ComponentCount, ComponentResourceSize.GetTotalMemoryBytes(), ComponentTrueResourceSize.GetTotalMemoryBytes());
		}
	};

	struct FCompareFSortedParticleSet
	{
		bool bAlphaSort;
		FCompareFSortedParticleSet(bool InAlphaSort)
			: bAlphaSort(InAlphaSort)
		{}
		FORCEINLINE bool operator()(const FSortedParticleSet& A, const FSortedParticleSet& B) const
		{
			if (bAlphaSort || A.Size == B.Size)
			{
				return A.Name < B.Name;
			}

			return B.Size < A.Size;
		}
	};
}

static FAutoConsoleCommandWithArgsAndOutputDevice GListParticleSystemsCommand(
	TEXT("LISTPARTICLESYSTEMS"),
	TEXT("Lists all loaded particle systems with memory usage. Optional args: ALPHASORT, DUMPMESH."),
	FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateStatic([](const TArray<FString>& Args, FOutputDevice& Ar)
	{
		using CascadeParticleConsoleCommands_Private::FSortedParticleSet;
		using CascadeParticleConsoleCommands_Private::FCompareFSortedParticleSet;

		const bool bAlphaSort = Args.ContainsByPredicate([](const FString& S) { return S.Equals(TEXT("ALPHASORT"), ESearchCase::IgnoreCase); });
		const bool bDumpMesh = Args.ContainsByPredicate([](const FString& S) { return S.Equals(TEXT("DUMPMESH"), ESearchCase::IgnoreCase); });

		TArray<FSortedParticleSet> SortedSets;
		TMap<UObject*, int32> SortMap;

		FString Description;
		for (TObjectIterator<UFXSystemAsset> SystemIt; SystemIt; ++SystemIt)
		{
			UFXSystemAsset* Tree = *SystemIt;
			Description = FString::Printf(TEXT("%s"), *Tree->GetPathName());

			int32 RootSize = 0;
			if (Tree->IsA<UParticleSystem>())
			{
				RootSize = FArchiveCountMem(Tree).GetMax();
			}
			else
			{
				FResourceSizeEx ResSize = FResourceSizeEx(EResourceSizeMode::EstimatedTotal);
				Tree->GetResourceSizeEx(ResSize);
				RootSize = ResSize.GetTotalMemoryBytes();
			}

			SortedSets.Add(FSortedParticleSet(Description, RootSize, RootSize, 0, 0, 0, FResourceSizeEx(EResourceSizeMode::EstimatedTotal), FResourceSizeEx(EResourceSizeMode::Exclusive)));
			SortMap.Add(Tree, SortedSets.Num() - 1);
		}

		for (TObjectIterator<UParticleModule> It; It; ++It)
		{
			UParticleModule* Module = *It;
			int32* pIndex = SortMap.Find(Module->GetOuter());

			if (pIndex && SortedSets.IsValidIndex(*pIndex))
			{
				FSortedParticleSet& Set = SortedSets[*pIndex];
				FArchiveCountMem ModuleCount(Module);
				Set.ModuleSize += ModuleCount.GetMax();
				Set.Size += ModuleCount.GetMax();
			}
		}

		for (TObjectIterator<UFXSystemComponent> It; It; ++It)
		{
			UFXSystemComponent* Comp = *It;
			int32* pIndex = SortMap.Find(Comp->GetFXSystemAsset());

			if (pIndex && SortedSets.IsValidIndex(*pIndex))
			{
				FSortedParticleSet& Set = SortedSets[*pIndex];
				FArchiveCountMem ComponentCount(Comp);
				Set.ComponentSize += ComponentCount.GetMax();

				FResourceSizeEx CompResSize = FResourceSizeEx(EResourceSizeMode::EstimatedTotal);
				Comp->GetResourceSizeEx(CompResSize);

				Set.ComponentResourceSize += CompResSize;
				Comp->GetResourceSizeEx(Set.ComponentTrueResourceSize);

				Set.Size += ComponentCount.GetMax();
				Set.Size += CompResSize.GetTotalMemoryBytes();
				Set.ComponentCount++;

				if (UParticleSystemComponent* PSC = Cast<UParticleSystemComponent>(Comp))
				{
					UParticleSystem* Tree = PSC->Template;
					if (bDumpMesh && Tree != nullptr)
					{
						for (int32 EmitterIdx = 0; (EmitterIdx < Tree->Emitters.Num()); EmitterIdx++)
						{
							if (UParticleEmitter* Emitter = Tree->Emitters[EmitterIdx])
							{
								if (Emitter->LODLevels.Num() > 0)
								{
									if (UParticleLODLevel* LODLevel = Emitter->LODLevels[0])
									{
										if (LODLevel->RequiredModule->bUseLocalSpace == true)
										{
											UParticleModuleTypeDataMesh* MeshTD = Cast<UParticleModuleTypeDataMesh>(LODLevel->TypeDataModule);
											if (MeshTD != nullptr)
											{
												int32 InstCount = 0;
												if (EmitterIdx < PSC->EmitterInstances.Num())
												{
													FParticleEmitterInstance* Inst = PSC->EmitterInstances[EmitterIdx];
													if (Inst != nullptr)
													{
														InstCount = Inst->ActiveParticles;
													}

													UE_LOGF(LogEngine, Warning, "---> PSys w/ mesh emitters: %2d %4d %ls %ls ", EmitterIdx, InstCount,
														PSC->SceneProxy ? TEXT("Y") : TEXT("N"),
														*(Tree->GetPathName()));
												}
											}
										}
									}
								}
							}
						}
					}
				}
			}
		}

		SortedSets.Sort(FCompareFSortedParticleSet(bAlphaSort));

		Ar.Logf(TEXT("ParticleSystems:"));
		Ar.Logf(TEXT("Size,Name,PSysSize,ModuleSize,ComponentSize,ComponentCount,CompResSize,CompTrueResSize"));
		FSortedParticleSet TotalSet(TEXT("Total"));
		int32 TotalSize = 0;
		for (int32 i = 0; i < SortedSets.Num(); i++)
		{
			FSortedParticleSet& SetInfo = SortedSets[i];
			TotalSize += SetInfo.Size;
			TotalSet += SetInfo;
			SetInfo.Dump(Ar);
		}
		TotalSet.Dump(Ar);
	}));
#endif // !UE_BUILD_SHIPPING
