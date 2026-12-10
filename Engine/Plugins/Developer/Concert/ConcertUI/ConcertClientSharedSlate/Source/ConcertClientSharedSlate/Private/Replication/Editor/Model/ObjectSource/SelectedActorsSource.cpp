// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Replication/Editor/Model/ObjectSource/SelectedActorsSource.h"

#include "Editor.h"
#include "Selection.h"

#define LOCTEXT_NAMESPACE "FSelectedActorsSourceModel"

namespace UE::ConcertClientSharedSlate
{
	ConcertSharedSlate::FSourceDisplayInfo FSelectedActorsSource::GetDisplayInfo() const
	{
		return
		{
			{
				LOCTEXT("Label", "Selected Actors"),
			   LOCTEXT("Tooltip", "Add the actors under your current selection in the world outliner"),
			   FSlateIcon{}
			},
			ConcertSharedSlate::ESourceType::AddOnClick
		};
	}

	uint32 FSelectedActorsSource::GetNumSelectableItems() const
	{
		return ensure(GEditor)
			? GEditor->GetSelectedActors()->Num()
			: 0;
	}

	void FSelectedActorsSource::EnumerateSelectableItems(TFunctionRef<EBreakBehavior(const ConcertSharedSlate::FSelectableObjectInfo& SelectableOption)> Delegate) const
	{
		if (!ensure(GEditor))
		{
			return;
		}

		USelection* SelectedActors = GEditor->GetSelectedActors();
		for (int32 i = 0; i < SelectedActors->Num(); ++i)
		{
			UObject* SelectedActor = SelectedActors->GetSelectedObject(i);
			if (SelectedActor && Delegate({ *SelectedActor }) == EBreakBehavior::Break)
			{
				return;
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE