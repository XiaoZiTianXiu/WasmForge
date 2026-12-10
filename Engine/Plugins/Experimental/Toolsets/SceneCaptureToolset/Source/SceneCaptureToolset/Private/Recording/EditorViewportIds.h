// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Misc/Guid.h"
#include "Templates/SharedPointer.h"

namespace UE::SceneCaptureToolset::Recording
{
	/**
	 * Ids for viewport widgets. Each is a fresh GUID, so an id never names a different widget later, not even one in
	 * a later editor session, and never leaks a pointer address. Holds widgets weakly; ids of destroyed widgets are
	 * pruned on every call. A template only so tests can use it without Slate.
	 */
	template <typename WidgetType>
	class TEditorViewportIds
	{
	public:
		/** The widget's existing id, or a new one. */
		FGuid FindOrAdd(const TSharedRef<WidgetType>& Widget)
		{
			Prune();
			for (const TPair<FGuid, TWeakPtr<WidgetType>>& Entry : Entries)
			{
				if (Entry.Value.Pin().Get() == &Widget.Get())
				{
					return Entry.Key;
				}
			}
			const FGuid Id = FGuid::NewGuid();
			Entries.Add(Id, Widget);
			return Id;
		}

		/** The live widget with Id; null when the id was never assigned or its widget is gone. */
		TSharedPtr<WidgetType> Find(const FGuid& Id)
		{
			Prune();
			const TWeakPtr<WidgetType>* Found = Entries.Find(Id);
			return Found ? Found->Pin() : nullptr;
		}

		/** Ids currently held, live or not yet pruned. */
		int32 Num() const
		{
			return Entries.Num();
		}

	private:
		void Prune()
		{
			for (auto It = Entries.CreateIterator(); It; ++It)
			{
				if (!It->Value.IsValid())
				{
					It.RemoveCurrent();
				}
			}
		}

		TMap<FGuid, TWeakPtr<WidgetType>> Entries;
	};
}
