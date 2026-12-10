// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorMode/Tools/Helpers/PCGEdModeActorHelpers.h"

#include "PCGComponent.h"
#include "PCGGraph.h"
#include "ActorFactories/ActorFactoryEmptyActor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Helpers/PCGActorHelpers.h"
#include "LevelUtils.h"

#define LOCTEXT_NAMESPACE "PCGEditorMode"

namespace UE::PCG::EditorMode
{
	namespace Actor
	{
		static const FLazyName DefaultWorkingActorName = "PCGToolWorkingActor";

		// Spawn tool actors in the level currently being edited, like regular editor actor placement.
		ULevel* GetSpawnLevel(UWorld* World)
		{
			if (!World)
			{
				return nullptr;
			}

			ULevel* CurrentLevel = World->GetCurrentLevel();
			return CurrentLevel ? CurrentLevel : World->PersistentLevel.Get();
		}

		AActor* Spawn(UWorld* World, const FName ActorName, const FTransform& Transform)
		{
			if (!ensure(World && !ActorName.IsNone()))
			{
				return nullptr;
			}

			ULevel* Level = GetSpawnLevel(World);

			// Like regular editor actor placement, don't spawn into a locked level.
			if (!Level || FLevelUtils::IsLevelLocked(Level))
			{
				return nullptr;
			}

			FActorSpawnParameters SpawnParams;
			SpawnParams.Name = ActorName;
			SpawnParams.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
			SpawnParams.OverrideLevel = Level;

			UPCGActorHelpers::FSpawnDefaultActorParams SpawnDefaultActorParams(World, AActor::StaticClass(), Transform, SpawnParams);
			SpawnDefaultActorParams.bForceStaticMobility = false;

			return UPCGActorHelpers::SpawnDefaultActor(SpawnDefaultActorParams);
		}

		AActor* SpawnWorking(UWorld* World, const FTransform& Transform, TSubclassOf<AActor> ActorClass)
		{
			if (!ensure(World && World->PersistentLevel))
			{
				return nullptr;
			}

			ULevel* Level = GetSpawnLevel(World);

			// Like regular editor actor placement, don't spawn into a locked level.
			if (!Level || FLevelUtils::IsLevelLocked(Level))
			{
				return nullptr;
			}

			FActorSpawnParameters SpawnParams;
			// SpawnActor doesn't give transient actors a globally unique name, but the actor needs one to be made external on Apply.
			SpawnParams.Name = FActorSpawnUtils::MakeUniqueActorName(Level, ActorClass, DefaultWorkingActorName, Level->ShouldCreateNewExternalActors());
			SpawnParams.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Required_ErrorAndReturnNull;
			// Actor needs to be transactional, otherwise it can't be deleted.
			SpawnParams.ObjectFlags = RF_Transient | RF_Transactional;
			SpawnParams.OverrideLevel = Level;

			UPCGActorHelpers::FSpawnDefaultActorParams SpawnDefaultActorParams(World, ActorClass, Transform, SpawnParams);

			return UPCGActorHelpers::SpawnDefaultActor(SpawnDefaultActorParams);
		}
	}

	namespace PCGComponent
	{
		UPCGComponent* Find(const AActor* Owner, const FName ToolTag)
		{
			if (!Owner)
			{
				return nullptr;
			}

			TArray<UPCGComponent*, TInlineAllocator<8>> Components;
			Owner->GetComponents<UPCGComponent>(Components);

			// Priority order:
			// 1. A tool-marked pcg component with a graph that has the same tool tags
			// 2. A pcg component with a graph that has the same tool tags ("tentative").
			// 3. Any pcg component with no graph - especially useful to pickup PCG components on PCG Volumes ("fallback").
			UPCGComponent* TentativeComponent = nullptr;
			UPCGComponent* FallbackComponent = nullptr;

			for (UPCGComponent* Component : Components)
			{
				if (Component)
				{
					const bool bComponentHasToolTag = Component->ComponentHasTag(Tags::ToolGeneratedTag);
					const bool bComponentHasCompatibleGraph = Component->GetGraph() && Component->GetGraph()->ToolData.CompatibleToolTags.Contains(ToolTag);
					const bool bComponentHasNoGraph = !Component->GetGraph();

					if (bComponentHasToolTag && bComponentHasCompatibleGraph)
					{
						return Component;
					}
					else if (bComponentHasCompatibleGraph && !TentativeComponent)
					{
						TentativeComponent = Component;
					}
					else if (bComponentHasNoGraph && !FallbackComponent)
					{
						FallbackComponent = Component;
					}
				}
			}

			return TentativeComponent ? TentativeComponent : FallbackComponent;
		}

		UPCGComponent* Create(AActor* Owner, const FName ComponentName)
		{
			if (!ensure(Owner && !ComponentName.IsNone()))
			{
				return nullptr;
			}

			UPCGComponent* PCGComponent = NewObject<UPCGComponent>(Owner, MakeUniqueObjectName(Owner, UPCGComponent::StaticClass(), ComponentName));
			PCGComponent->ComponentTags.Add(Tags::ToolGeneratedTag);
			PCGComponent->RegisterComponent();
			Owner->AddInstanceComponent(PCGComponent);
			return PCGComponent;
		}

		UPCGComponent* CreateWorking(AActor* Owner)
		{
			return Create(Owner, Actor::DefaultWorkingActorName);
		}
	}
}

#undef LOCTEXT_NAMESPACE
