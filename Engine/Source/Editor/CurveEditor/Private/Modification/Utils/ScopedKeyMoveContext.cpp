// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modification/Utils/ScopedKeyMoveContext.h"

#include "CurveEditor.h"
#include "CurveModel.h"

namespace UE::CurveEditor
{
	namespace Private
	{
		/** The move context currently in scope for this module, or nullptr when no interactive move is publishing one. */
		static const FScopedKeyMoveContext* GActiveKeyMoveContext = nullptr;
	}

	void AppendMoveEntry(TArray<FKeyMoveEntry>& OutEntries, FCurveModelID InCurveID, TArray<FKeyHandle> InHandles)
	{
		if (InHandles.IsEmpty())
		{
			return;
		}

		FKeyMoveEntry& Entry = OutEntries.Emplace_GetRef();
		Entry.CurveID = InCurveID;
		Entry.Handles = MoveTemp(InHandles);
	}

	FScopedKeyMoveContext::FScopedKeyMoveContext(TWeakPtr<FCurveEditor> InCurveEditor, TArray<FKeyMoveEntry> InEntries)
		: WeakCurveEditor(InCurveEditor)
	{
		// Retain only driver curves - the only entries a lock check consults - so an ordinary drag stays trivial.
		if (const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin())
		{
			for (FKeyMoveEntry& Entry : InEntries)
			{
				const FCurveModel* Curve = CurveEditor->FindCurve(Entry.CurveID);
				if (Curve && Curve->DrivesOtherKeysOnMove())
				{
					DriverEntries.Add(MoveTemp(Entry));
				}
				else if (!Entry.Handles.IsEmpty())
				{
					bHasNonDriverKeys = true;
				}
			}
		}
		else
		{
			// Unresolved curves count as non-driver keys.
			bHasNonDriverKeys = InEntries.ContainsByPredicate([](const FKeyMoveEntry& InEntry) { return !InEntry.Handles.IsEmpty(); });
		}

		Previous = Private::GActiveKeyMoveContext;
		Private::GActiveKeyMoveContext = this;
	}

	FScopedKeyMoveContext::~FScopedKeyMoveContext()
	{
		Private::GActiveKeyMoveContext = Previous;
	}

	const FScopedKeyMoveContext* FScopedKeyMoveContext::GetActive()
	{
		return Private::GActiveKeyMoveContext;
	}

	FCurveEditor* FScopedKeyMoveContext::GetCurveEditor() const
	{
		return WeakCurveEditor.Pin().Get();
	}

	bool IsKeyLocked(const FCurveModel& InCurve, FKeyHandle InHandle, const FScopedKeyMoveContext& InMove)
	{
		FCurveEditor* CurveEditor = InMove.GetCurveEditor();
		if (!CurveEditor)
		{
			return false;
		}

		for (const FKeyMoveEntry& Driver : InMove.GetDrivers())
		{
			const FCurveModel* DriverCurve = CurveEditor->FindCurve(Driver.CurveID);
			if (!DriverCurve || DriverCurve == &InCurve)
			{
				continue;
			}

			if (InCurve.IsKeyDrivenByCoMovingKey(InHandle, *DriverCurve, Driver.Handles))
			{
				return true;
			}
		}

		return false;
	}

	bool IsKeyLocked(const FCurveModel& InCurve, FKeyHandle InHandle)
	{
		if (const FScopedKeyMoveContext* Active = FScopedKeyMoveContext::GetActive())
		{
			return IsKeyLocked(InCurve, InHandle, *Active);
		}
		return false;
	}
}
