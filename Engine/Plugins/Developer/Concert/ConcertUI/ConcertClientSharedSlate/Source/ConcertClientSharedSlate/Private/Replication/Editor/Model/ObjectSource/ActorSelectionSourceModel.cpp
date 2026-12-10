// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Editor/Model/ObjectSource/ActorSelectionSourceModel.h"

#include "Replication/Editor/Model/ObjectSource/SelectedActorsSource.h"
#include "Replication/Editor/Model/ObjectSource/WorldActorSource.h"

#include "GameFramework/Actor.h"

#define LOCTEXT_NAMESPACE "FEditorObjectSelectionSourceModel"

namespace UE::ConcertClientSharedSlate
{
	FActorSelectionSourceModel::FActorSelectionSourceModel()
		: BaseActorCategory([this]()
		{
			return ConcertSharedSlate::FObjectSourceCategory
			{
				ConcertSharedSlate::FBaseDisplayInfo
				{
					LOCTEXT("ObjectsCategory.Label", "Add"),
					LOCTEXT("ObjectsCategory.Tooltip", "Add objects from the open editor world")
				},
				{
					MakeShared<FSelectedActorsSource>(),
					MakeShared<FWorldActorSource>()
				}
			};
		}())
	{}

	TArray<ConcertSharedSlate::FObjectSourceCategory> FActorSelectionSourceModel::GetRootSources() const
	{
		ConcertSharedSlate::FObjectSourceCategory ActorCategory = BaseActorCategory;
		return { ActorCategory };
	}

	TArray<TSharedRef<ConcertSharedSlate::IObjectSourceModel>> FActorSelectionSourceModel::GetContextMenuOptions(const FSoftObjectPath& Item)
	{
		return {};
	}
}

#undef LOCTEXT_NAMESPACE