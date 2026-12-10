// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelEditorInternalTools.h"

#include "Elements/Framework/TypedElementSelectionSet.h"
#include "Elements/Interfaces/TypedElementDetailsInterface.h"

namespace InternalEditorLevelLibrary
{
	TSharedPtr<SLevelViewport> GetLevelViewport(const FName& ViewportConfigKey)
	{
		FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");

		TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
		if (LevelEditor.IsValid())
		{
			if (ViewportConfigKey != NAME_None)
			{
				for (TSharedPtr<SLevelViewport> LevelViewport : LevelEditor->GetViewports())
				{
					if (LevelViewport.IsValid() && LevelViewport->GetConfigKey() == ViewportConfigKey)
					{
						return LevelViewport;
					}
				}
			}

			TSharedPtr<SLevelViewport> ActiveLevelViewport = LevelEditor->GetActiveViewportInterface();
			return ActiveLevelViewport;
		}

		return nullptr;
	}

	TSharedPtr<SLevelViewport> GetActiveLevelViewport()
	{
		return GetLevelViewport(NAME_None);
	}

	bool IsEditingLevelInstanceCurrentLevel(UWorld* InWorld)
	{
		if (InWorld)
		{
			if (ULevelInstanceSubsystem* LevelInstanceSubsystem = InWorld->GetSubsystem<ULevelInstanceSubsystem>())
			{
				if (ILevelInstanceInterface* LevelInstance = LevelInstanceSubsystem->GetEditingLevelInstance())
				{
					return LevelInstanceSubsystem->GetLevelInstanceLevel(LevelInstance) == InWorld->GetCurrentLevel();
				}
			}
		}

		return false;
	}

	AActor* GetEditingLevelInstance(UWorld* InWorld)
	{
		ULevelInstanceSubsystem* LevelInstanceSubsystem = InWorld ? InWorld->GetSubsystem<ULevelInstanceSubsystem>() : nullptr;
		return LevelInstanceSubsystem ? Cast<AActor>(LevelInstanceSubsystem->GetEditingLevelInstance()) : nullptr;
	}

	bool IsActorEditorContextVisible(UWorld* InWorld)
	{
		return InWorld && (InWorld->GetCurrentLevel()->OwningWorld->GetLevels().Num() > 1 && (!InWorld->IsPartitionedWorld() || GetEditingLevelInstance(InWorld) != nullptr));
	}

	bool DoesDetailSelectionContainNonActorsOrComponents(const UTypedElementSelectionSet* SelectionSet)
	{
		if (!ensure(SelectionSet))
		{
			return false;
		}
	
		bool bFoundNonActorOrComponent = false;
		SelectionSet->ForEachSelectedElement<ITypedElementDetailsInterface>([&bFoundNonActorOrComponent](const TTypedElement<ITypedElementDetailsInterface>& InDetailsElement)
		{
			if (TUniquePtr<ITypedElementDetailsObject> ElementDetailsObject = InDetailsElement.GetDetailsObject())
			{
				UObject* Object = ElementDetailsObject->GetObject();
				if (!Object || (!Object->IsA<AActor>() && !Object->IsA<UActorComponent>()))
				{
					bFoundNonActorOrComponent = true;
					return false;
				}
			}
			return true;
		});

		return bFoundNonActorOrComponent;
	}
}
