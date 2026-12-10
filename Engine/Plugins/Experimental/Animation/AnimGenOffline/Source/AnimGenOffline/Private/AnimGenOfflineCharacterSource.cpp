// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterSource.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AnimGenOfflineCharacterContext.h"
#include "Components/ChildActorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "IMessageLogListing.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/TokenizedMessage.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "RigEditor/IKRigAutoCharacterizer.h"
#include "RigEditor/IKRigController.h"
#include "Rig/IKRigDefinition.h"
#include "Containers/Set.h"
#include "Containers/Map.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Containers/BitArray.h"
#include "GameFramework/Actor.h"
#include "Misc/StringBuilder.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Misc/CoreDelegates.h"
#include "UObject/Package.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/StrongObjectPtr.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterSource"

namespace UE::AnimGenOffline
{
	class FAnimGenOfflinePreparationWorld : public FGCObject
	{
	public:
		FAnimGenOfflinePreparationWorld()
		{
			check(IsInGameThread());
			if (!GEngine)
			{
				return;
			}
			const FName PackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), "/Engine/Transient/AnimGenOfflinePreparation");
			UPackage* Package = CreatePackage(*PackageName.ToString());
			if (!Package)
			{
				return;
			}
			Package->SetFlags(RF_Transient);
			UWorld* World = NewObject<UWorld>(Package, "PreparationWorld", RF_Transient | RF_Transactional);
			PreviewWorld = World;
			World->WorldType = EWorldType::EditorPreview;
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(World->WorldType);
			WorldContext.SetCurrentWorld(World);
			World->InitializeNewWorld(UWorld::InitializationValues()
				.AllowAudioPlayback(false).CreatePhysicsScene(true).RequiresHitProxies(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(true));
			World->InitializeActorsForPlay(FURL());
			FCoreDelegates::OnEnginePreExit.AddRaw(this, &FAnimGenOfflinePreparationWorld::Cleanup);
		}

		virtual ~FAnimGenOfflinePreparationWorld() override
		{
			FCoreDelegates::OnEnginePreExit.RemoveAll(this);
			Cleanup();
		}

		UWorld* GetWorld() const
		{
			return PreviewWorld;
		}

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			Collector.AddReferencedObject(PreviewWorld);
		}

		virtual FString GetReferencerName() const override
		{
			return TEXT("FAnimGenOfflinePreparationWorld");
		}

	private:
		void Cleanup()
		{
			check(IsInGameThread());
			const TStrongObjectPtr<UWorld> WorldGuard(PreviewWorld.Get());
			PreviewWorld = nullptr;
			UWorld* World = WorldGuard.Get();
			if (!World || !GEngine)
			{
				return;
			}
			World->CleanupWorld();
			GEngine->DestroyWorldContext(World);
			World->ReleasePhysicsScene();
		}

		TObjectPtr<UWorld> PreviewWorld;
	};

	static bool ValidateCharacterBlueprintClass(const UClass* ActorClass, FText& OutError)
	{
		check(IsInGameThread());
		for (const UClass* CurrentClass = ActorClass; CurrentClass; CurrentClass = CurrentClass->GetSuperClass())
		{
			UBlueprint* Blueprint = UBlueprint::GetBlueprintFromClass(CurrentClass);
			if (!Blueprint || Blueprint->Status != BS_Error)
			{
				continue;
			}
			TStringBuilder<2048> Diagnostics;
			TArray<UEdGraph*> Graphs;
			Graphs.Reserve(Blueprint->UbergraphPages.Num() + Blueprint->FunctionGraphs.Num() + Blueprint->MacroGraphs.Num());
			Blueprint->GetAllGraphs(Graphs);
			for (const UEdGraph* Graph : Graphs)
			{
				if (!Graph)
				{
					continue;
				}
				for (const UEdGraphNode* Node : Graph->Nodes)
				{
					if (!Node || !Node->bHasCompilerMessage || Node->ErrorType > EMessageSeverity::Error || Node->ErrorMsg.IsEmpty())
					{
						continue;
					}
					if (Diagnostics.Len() > 0)
					{
						Diagnostics.Append(TEXT("\n\n"));
					}
					Diagnostics.Appendf(TEXT("%s / %s: %s"), *Graph->GetName(), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString(), *Node->ErrorMsg);
				}
			}
			if (Diagnostics.Len() == 0)
			{
				const FString CachedMessages = FCompilerResultsLog::GetBlueprintMessageLog(Blueprint)->GetAllMessagesAsString().TrimStartAndEnd();
				if (!CachedMessages.IsEmpty())
				{
					Diagnostics.Append(FText::Format(LOCTEXT("CachedBlueprintCompilerMessages", "Cached compiler messages:\n{0}"), FText::FromString(CachedMessages)).ToString());
				}
			}
			const FText Summary = FText::Format(LOCTEXT("CharacterBlueprintCompilationError", "Blueprint '{0}' has compilation errors. Open this Blueprint and fix the errors in Compiler Results, then compile it and select the character again."), FText::FromString(Blueprint->GetPathName()));
			OutError = Diagnostics.Len() > 0 ? FText::Format(LOCTEXT("CharacterBlueprintCompilationDetails", "{0}\n\n{1}"), Summary, FText::FromString(FString(Diagnostics.ToView()))) : Summary;
			return false;
		}
		return true;
	}

	static bool ValidateCharacterActorBlueprints(AActor& RootActor, FText& OutError)
	{
		if (!ValidateCharacterBlueprintClass(RootActor.GetClass(), OutError))
		{
			return false;
		}
		TInlineComponentArray<UChildActorComponent*> ChildComponents;
		RootActor.GetComponents(ChildComponents, true);
		for (const UChildActorComponent* ChildComponent : ChildComponents)
		{
			if (!ChildComponent)
			{
				continue;
			}
			const AActor* ChildActor = ChildComponent->GetChildActor();
			const UClass* ChildClass = ChildActor ? ChildActor->GetClass() : ChildComponent->GetChildActorClass().Get();
			if (!ValidateCharacterBlueprintClass(ChildClass, OutError))
			{
				return false;
			}
		}
		return true;
	}

	static bool HasCompilingCharacterMeshes(AActor& Actor)
	{
		TInlineComponentArray<USkeletalMeshComponent*> Components;
		Actor.GetComponents(Components, true);
		for (const USkeletalMeshComponent* Component : Components)
		{
			const USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
			if (Mesh && Mesh->IsCompiling())
			{
				return true;
			}
		}
		return false;
	}
	FAnimGenOfflinePreparedCharacter::FAnimGenOfflinePreparedCharacter()
	{
		ObjectsReplacedHandle = FCoreUObjectDelegates::OnObjectsReplaced.AddRaw(this, &FAnimGenOfflinePreparedCharacter::OnObjectsReplaced);
	}

	FAnimGenOfflinePreparedCharacter::~FAnimGenOfflinePreparedCharacter()
	{
		FCoreUObjectDelegates::OnObjectsReplaced.Remove(ObjectsReplacedHandle);
		Cancel();
	}

	void FAnimGenOfflinePreparedCharacter::Cancel()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ReleaseCharacterSource);
		PreparationSettings = FAnimGenOfflineCharacterSettings();
		Actor.Reset();
		PreviewScene.Reset();
		MeshChoices.Reset();
		State = EAnimGenOfflinePreparationState::Failed;
	}

	AActor* SpawnCharacterBlueprintDefaults(UWorld& World, UClass& ActorClass, FText& OutError)
	{
		check(IsInGameThread());
		OutError = FText::GetEmpty();
		if (!ValidateCharacterBlueprintClass(&ActorClass, OutError))
		{
			return nullptr;
		}
		if (!ActorClass.IsChildOf(AActor::StaticClass()) || ActorClass.HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
		{
			OutError = LOCTEXT("InvalidDefaultClass", "Select a concrete Actor Blueprint that can be constructed in the editor.");
			return nullptr;
		}
		const AActor* ClassDefaults = ActorClass.GetDefaultObject<AActor>();
		if (!ClassDefaults)
		{
			OutError = LOCTEXT("NoBlueprintActorDefaults", "The character class has no Actor defaults.");
			return nullptr;
		}
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags = RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* DefaultActor = World.SpawnActor<AActor>(&ActorClass, FTransform::Identity, Parameters);
		if (!DefaultActor)
		{
			OutError = LOCTEXT("BlueprintDefaultConstructionFailed", "The Actor Blueprint could not be constructed in the editor.");
			return nullptr;
		}
		if (DefaultActor->SpawnCollisionHandlingMethod == Parameters.SpawnCollisionHandlingOverride)
		{
			DefaultActor->SpawnCollisionHandlingMethod = ClassDefaults->SpawnCollisionHandlingMethod;
		}
		return DefaultActor;
	}

	bool FAnimGenOfflinePreparedCharacter::Prepare(const FAnimGenOfflineCharacterSettings& Settings)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_PrepareCharacterSource);
		check(IsInGameThread());
		const FAnimGenOfflineCharacterSettings RequestedSettings = Settings;
		Cancel();
		Error = FText::GetEmpty();
		UClass* ActorClass = RequestedSettings.ActorClassPath.TryLoadClass<AActor>();
		if (!ActorClass)
		{
			Error = LOCTEXT("InvalidDefaultClass", "Select a concrete Actor Blueprint that can be constructed in the editor.");
			return false;
		}
		PreviewScene = MakeUnique<FAnimGenOfflinePreparationWorld>();
		UWorld* World = PreviewScene->GetWorld();
		if (!World)
		{
			Error = LOCTEXT("NoBlueprintPreviewWorld", "Could not create the character preview world.");
			return false;
		}
		AActor* PreparedActor = SpawnCharacterBlueprintDefaults(*World, *ActorClass, Error);
		return PreparedActor && BeginPreparation(*PreparedActor, RequestedSettings);
	}

	bool FAnimGenOfflinePreparedCharacter::BeginPreparation(AActor& PreparedActor, const FAnimGenOfflineCharacterSettings& Settings)
	{
		++PreparationRevision;
		Actor = &PreparedActor;
		PreparationSettings = Settings;
		State = EAnimGenOfflinePreparationState::Ready;
		Refresh();
		return State == EAnimGenOfflinePreparationState::Ready || State == EAnimGenOfflinePreparationState::Pending;
	}

	bool FAnimGenOfflinePreparedCharacter::PrepareExisting(AActor& LiveActor, const FAnimGenOfflineCharacterSettings& Settings)
	{
		check(IsInGameThread());
		const FAnimGenOfflineCharacterSettings RequestedSettings = Settings;
		Cancel();
		return BeginPreparation(LiveActor, RequestedSettings);
	}

	void FAnimGenOfflinePreparedCharacter::OnObjectsReplaced(const TMap<UObject*, UObject*>& ReplacementObjects)
	{
		const TWeakObjectPtr<AActor> PreviousActor = Actor;
		bool bCharacterReplaced = false;
		for (const TPair<UObject*, UObject*>& Entry : ReplacementObjects)
		{
			UObject* PreviousObject = Entry.Key;
			if (!PreviousObject)
			{
				continue;
			}
			AActor* ReplacedActor = Cast<AActor>(PreviousObject);
			if (ReplacedActor && PreviousActor == ReplacedActor)
			{
				Actor = Cast<AActor>(Entry.Value);
				bCharacterReplaced = true;
				continue;
			}
			const UActorComponent* Component = Cast<UActorComponent>(PreviousObject);
			const AActor* Owner = Component ? Component->GetOwner() : ReplacedActor;
			for (int32 ParentDepth = 0; Owner && ParentDepth < 64; ++ParentDepth)
			{
				if (PreviousActor == Owner)
				{
					bCharacterReplaced = true;
					break;
				}
				Owner = Owner->GetParentActor();
			}
		}
		if (bCharacterReplaced)
		{
			++PreparationRevision;
		}
	}

	void FAnimGenOfflinePreparedCharacter::AddReferencedObjects(FReferenceCollector& Collector)
	{
		Collector.AddPropertyReferencesWithStructARO(FAnimGenOfflineCharacterSettings::StaticStruct(), &PreparationSettings);
	}

	FString FAnimGenOfflinePreparedCharacter::GetReferencerName() const
	{
		return TEXT("FAnimGenOfflinePreparedCharacter");
	}

	uint64 FAnimGenOfflinePreparedCharacter::GetPreparationRevision() const
	{
		return PreparationRevision;
	}

	const FAnimGenOfflineCharacterSettings& FAnimGenOfflinePreparedCharacter::GetSettings() const
	{
		return PreparationSettings;
	}

	void FAnimGenOfflinePreparedCharacter::Refresh()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_RefreshCharacterSource);
		check(IsInGameThread());
		AActor* PreparedActor = Actor.Get();
		if (!PreparedActor)
		{
			Cancel();
			Error = LOCTEXT("PreviewExpired", "The prepared character is no longer available.");
			return;
		}
		MeshChoices.Reset();
		Error = FText::GetEmpty();
		if (!ValidateCharacterActorBlueprints(*PreparedActor, Error))
		{
			State = EAnimGenOfflinePreparationState::Failed;
			return;
		}
		if (HasCompilingCharacterMeshes(*PreparedActor))
		{
			State = EAnimGenOfflinePreparationState::Pending;
			return;
		}
		InspectMeshes(*PreparedActor, MeshChoices);
		if (State != EAnimGenOfflinePreparationState::Ready && !MeshChoices.IsEmpty())
		{
			++PreparationRevision;
		}
		State = MeshChoices.IsEmpty() ? EAnimGenOfflinePreparationState::Unsupported : EAnimGenOfflinePreparationState::Ready;
		if (MeshChoices.IsEmpty())
		{
			Error = LOCTEXT("NoEditorMeshes", "No Skeletal Mesh components were created for this character in the editor. Check the Blueprint component setup. Characters that create their meshes only during gameplay need editor-compatible setup.");
		}
	}

	AActor* FAnimGenOfflinePreparedCharacter::GetActor() const
	{
		return Actor.Get();
	}

	EAnimGenOfflinePreparationState FAnimGenOfflinePreparedCharacter::GetState() const
	{
		return State;
	}

	const FText& FAnimGenOfflinePreparedCharacter::GetError() const
	{
		return Error;
	}

	const TArray<TSharedPtr<FAnimGenOfflineCharacterMeshChoice>>& FAnimGenOfflinePreparedCharacter::GetMeshChoices() const
	{
		return MeshChoices;
	}

	FAnimGenOfflineComponentLocator FAnimGenOfflinePreparedCharacter::GetUnambiguousMainMesh() const
	{
		const FAnimGenOfflineCharacterMeshChoice* Result = nullptr;
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : MeshChoices)
		{
			if (Choice && Choice->bCanGenerate)
			{
				if (Result)
				{
					return FAnimGenOfflineComponentLocator();
				}
				Result = Choice.Get();
			}
		}
		return Result ? Result->Locator : FAnimGenOfflineComponentLocator();
	}

	FAnimGenOfflineComponentLocator FAnimGenOfflinePreparedCharacter::GetRecommendedMainMesh(USkeletalMesh* GenerationMesh) const
	{
		AActor* PreparedActor = Actor.Get();
		if (!PreparedActor || (GenerationMesh && GenerationMesh->IsCompiling()))
		{
			return FAnimGenOfflineComponentLocator();
		}
		if (HasCompilingCharacterMeshes(*PreparedActor))
		{
			return FAnimGenOfflineComponentLocator();
		}
		struct FMeshScore
		{
			int32 NumCommonRetargetChains = 0;
			int32 NumCommonRetargetBones = 0;
			int32 NumMatchingBones = 0;
			int32 NumMatchingSkinnedBones = 0;
			int32 BodyNamePriority = 0;
			bool bActorRoot = false;

			bool operator==(const FMeshScore& Other) const = default;
			bool IsBetterThan(const FMeshScore& Other) const
			{
				if (NumCommonRetargetChains != Other.NumCommonRetargetChains)
				{
					return NumCommonRetargetChains > Other.NumCommonRetargetChains;
				}
				if (NumCommonRetargetBones != Other.NumCommonRetargetBones)
				{
					return NumCommonRetargetBones > Other.NumCommonRetargetBones;
				}
				if (NumMatchingBones != Other.NumMatchingBones)
				{
					return NumMatchingBones > Other.NumMatchingBones;
				}
				if (BodyNamePriority != Other.BodyNamePriority)
				{
					return BodyNamePriority > Other.BodyNamePriority;
				}
				if (NumMatchingSkinnedBones != Other.NumMatchingSkinnedBones)
				{
					return NumMatchingSkinnedBones > Other.NumMatchingSkinnedBones;
				}
				return bActorRoot && !Other.bActorRoot;
			}
		};
		const FReferenceSkeleton* GenerationSkeleton = GenerationMesh ? &GenerationMesh->GetRefSkeleton() : nullptr;
		TStrongObjectPtr<UIKRigDefinition> CharacterizationRig;
		const UIKRigController* CharacterizationController = nullptr;
		TSet<FName> GenerationChainNames;
		if (GenerationMesh && GenerationSkeleton && GenerationSkeleton->GetNum() > 0)
		{
			CharacterizationRig.Reset(NewObject<UIKRigDefinition>(GetTransientPackage(), NAME_None, RF_Transient));
			CharacterizationController = UIKRigController::GetController(CharacterizationRig.Get());
			FAutoCharacterizeResults GenerationResults;
			if (CharacterizationController && CharacterizationController->SetSkeletalMesh(GenerationMesh))
			{
				CharacterizationController->AutoGenerateRetargetDefinition(GenerationResults);
			}
			if (GenerationResults.bUsedTemplate)
			{
				GenerationChainNames.Reserve(GenerationResults.AutoRetargetDefinition.RetargetDefinition.BoneChains.Num());
				for (const FBoneChain& Chain : GenerationResults.AutoRetargetDefinition.RetargetDefinition.BoneChains)
				{
					GenerationChainNames.Add(Chain.ChainName);
				}
			}
		}
		const FAnimGenOfflineCharacterMeshChoice* BestChoice = nullptr;
		FMeshScore BestScore;
		bool bTied = false;
		TBitArray<> MatchingBones;
		TBitArray<> SkinnedBones;
		TBitArray<> RetargetedBones;
		FAutoCharacterizeResults CharacterResults;
		TMap<USkeletalMesh*, FMeshScore> RetargetCoverageByMesh;
		RetargetCoverageByMesh.Reserve(MeshChoices.Num());
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : MeshChoices)
		{
			if (!Choice || !Choice->bCanGenerate)
			{
				continue;
			}
			USkeletalMeshComponent* Component = Choice->Locator.ResolveComponent(*PreparedActor);
			if (!Component)
			{
				continue;
			}
			USkeletalMesh* MeshAsset = Component->GetSkeletalMeshAsset();
			if (!MeshAsset)
			{
				continue;
			}
			FMeshScore Score;
			const FReferenceSkeleton& Skeleton = MeshAsset->GetRefSkeleton();
			const FMeshScore* CachedRetargetCoverage = RetargetCoverageByMesh.Find(MeshAsset);
			if (CachedRetargetCoverage)
			{
				Score.NumCommonRetargetChains = CachedRetargetCoverage->NumCommonRetargetChains;
				Score.NumCommonRetargetBones = CachedRetargetCoverage->NumCommonRetargetBones;
			}
			else if (CharacterizationController && !GenerationChainNames.IsEmpty() && Skeleton.GetNum() > 0)
			{
				CharacterResults = FAutoCharacterizeResults();
				if (CharacterizationController->SetSkeletalMesh(MeshAsset))
				{
					CharacterizationController->AutoGenerateRetargetDefinition(CharacterResults);
				}
				if (CharacterResults.bUsedTemplate)
				{
					RetargetedBones.Init(false, Skeleton.GetNum());
					for (const FBoneChain& Chain : CharacterResults.AutoRetargetDefinition.RetargetDefinition.BoneChains)
					{
						if (!GenerationChainNames.Contains(Chain.ChainName))
						{
							continue;
						}
						const int32 StartBoneIndex = Skeleton.FindBoneIndex(Chain.StartBone.BoneName);
						const int32 EndBoneIndex = Skeleton.FindBoneIndex(Chain.EndBone.BoneName);
						if (StartBoneIndex == INDEX_NONE || EndBoneIndex == INDEX_NONE)
						{
							continue;
						}
						int32 BoneIndex = EndBoneIndex;
						while (BoneIndex > StartBoneIndex)
						{
							BoneIndex = Skeleton.GetParentIndex(BoneIndex);
						}
						if (BoneIndex != StartBoneIndex)
						{
							continue;
						}
						++Score.NumCommonRetargetChains;
						BoneIndex = EndBoneIndex;
						while (BoneIndex >= StartBoneIndex)
						{
							if (!RetargetedBones[BoneIndex])
							{
								RetargetedBones[BoneIndex] = true;
								++Score.NumCommonRetargetBones;
							}
							if (BoneIndex == StartBoneIndex)
							{
								break;
							}
							BoneIndex = Skeleton.GetParentIndex(BoneIndex);
						}
					}
				}
			}
			if (!CachedRetargetCoverage)
			{
				RetargetCoverageByMesh.Add(MeshAsset, Score);
			}
			if (GenerationSkeleton)
			{
				MatchingBones.Init(false, Skeleton.GetNum());
				SkinnedBones.Init(false, Skeleton.GetNum());
				for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
				{
					const bool bMatches = GenerationSkeleton->FindBoneIndex(Skeleton.GetBoneName(BoneIndex)) != INDEX_NONE;
					MatchingBones[BoneIndex] = bMatches;
					Score.NumMatchingBones += bMatches ? 1 : 0;
				}
				const FSkeletalMeshRenderData* RenderData = MeshAsset->GetResourceForRendering();
				if (RenderData && !RenderData->LODRenderData.IsEmpty())
				{
					for (const FSkelMeshRenderSection& Section : RenderData->LODRenderData[0].RenderSections)
					{
						for (FBoneIndexType BoneIndex : Section.BoneMap)
						{
							if (MatchingBones.IsValidIndex(BoneIndex) && MatchingBones[BoneIndex] && !SkinnedBones[BoneIndex])
							{
								SkinnedBones[BoneIndex] = true;
								++Score.NumMatchingSkinnedBones;
							}
						}
					}
				}
			}
			const FName ComponentName = Component->GetFName();
			Score.BodyNamePriority = ComponentName == "Body" || ComponentName == "MainBody" ? 2 :
				(ComponentName == "Mesh" || ComponentName == "MainMesh" ? 1 : 0);
			Score.bActorRoot = Component == PreparedActor->GetRootComponent();
			if (!BestChoice || Score.IsBetterThan(BestScore))
			{
				BestChoice = Choice.Get();
				BestScore = Score;
				bTied = false;
			}
			else if (Score == BestScore)
			{
				bTied = true;
			}
		}
		return BestChoice && !bTied ? BestChoice->Locator : FAnimGenOfflineComponentLocator();
	}

	void FAnimGenOfflinePreparedCharacter::InspectMeshes(AActor& RootActor, TArray<TSharedPtr<FAnimGenOfflineCharacterMeshChoice>>& OutChoices)
	{
		OutChoices.Reset();
		TInlineComponentArray<USkeletalMeshComponent*> Components;
		RootActor.GetComponents(Components, true);
		OutChoices.Reserve(Components.Num());
		for (USkeletalMeshComponent* Component : Components)
		{
			if (!Component)
			{
				continue;
			}
			TSharedRef<FAnimGenOfflineCharacterMeshChoice> Choice = MakeShared<FAnimGenOfflineCharacterMeshChoice>();
			if (!Choice->Locator.InitializeFromComponent(RootActor, *Component))
			{
				Choice->Label = FText::FromName(Component->GetFName());
				Choice->Error = LOCTEXT("UnstableComponent", "This component has no reproducible identity. Expose it as a Blueprint component property.");
			}
			else
			{
				TStringBuilder<256> Path;
				Choice->Locator.ToString(Path);
				Choice->Label = FText::FromString(FString::Printf(TEXT("%s (%s)"), Path.ToString(), *GetNameSafe(Component->GetSkeletalMeshAsset())));
				const USkeletalMesh* Mesh = Component->GetSkeletalMeshAsset();
				if (Mesh && Mesh->IsCompiling())
				{
					Choice->Error = LOCTEXT("CharacterMeshCompiling", "The skeletal mesh is still compiling.");
				}
				else
				{
					FAnimGenOfflineCharacterContext Context;
					Choice->bCanGenerate = FAnimGenOfflineCharacterContext::Inspect(RootActor, Choice->Locator, Context, Choice->Error);
				}
			}
			OutChoices.Add(Choice);
		}
	}
}

#undef LOCTEXT_NAMESPACE
