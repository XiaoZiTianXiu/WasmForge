// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Workspace/SDebugObjectSelector.h"

#include "EditorModeManager.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Input/STextComboBox.h"

#define LOCTEXT_NAMESPACE "UE::UAF::Editor::SDebugObjectSelector"

namespace UE::UAF::Editor
{
	namespace Private
	{
		static constexpr float ReattachRetryIntervalSeconds = 0.25f;
		static constexpr double ReattachTimeoutSeconds = 5.0;
	}

	void SDebugObjectSelector::Construct(const FArguments& InArgs)
	{
		GetDebugObjectsDelegate = InArgs._GetDebugObjects;
		ClearDebugObjectItem = MakeShared<FDebugObjectIdentifier>();

		FWorldDelegates::OnWorldInitializedActors.AddSP(this, &SDebugObjectSelector::HandleWorldInitializedActors);
		FWorldDelegates::OnWorldBeginTearDown.AddSP(this, &SDebugObjectSelector::HandleWorldBeginTearDown);

		ChildSlot
		[
			SNew(SComboBox<TSharedPtr<FDebugObjectIdentifier>>)
			.OptionsSource(&DebugObjects)
			// The combo's own selection can go stale when the selection is set externally, so picking an item it
			// already considers selected (e.g. the clear item) must still be honored
			.ReselectionTriggersOnSelectionChanged(true)
			.OnComboBoxOpening(this, &SDebugObjectSelector::ComboBox_OnComboBoxOpening)
			.OnSelectionChanged(this, &SDebugObjectSelector::ComboBox_OnSelectionChanged)
			.OnGenerateWidget(this, &SDebugObjectSelector::ComboBox_OnGenerateWidget)
			.ContentPadding(FMargin(0.f, 4.f))
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					return Selected.IsValid()
						? FText::FromString(Selected->Label)
						: LOCTEXT("NoDebugObjectSelected", "No debug object selected");
				})
			]
		];
	}

	SDebugObjectSelector::~SDebugObjectSelector()
	{
		StopReattach();
		FWorldDelegates::OnWorldInitializedActors.RemoveAll(this);
		FWorldDelegates::OnWorldBeginTearDown.RemoveAll(this);
	}

	TSharedRef<SWidget> SDebugObjectSelector::ComboBox_OnGenerateWidget(TSharedPtr<FDebugObjectIdentifier> InItem)
	{
		if (InItem == ClearDebugObjectItem)
		{
			return SNew(STextBlock)
				.Text(LOCTEXT("ClearDebugTarget", "<clear debug target>"));
		}

		FString ItemString;
		FString ItemTooltip;

		if (InItem.IsValid())
		{
			ItemString = InItem->Label;
			ItemTooltip = InItem->FullPath;
		}

		return SNew(STextBlock)
			.Text(FText::FromString(*ItemString))
			.ToolTipText(FText::FromString(*ItemTooltip));
	}

	void SDebugObjectSelector::ComboBox_OnSelectionChanged(TSharedPtr<FDebugObjectIdentifier> NewSelection, ESelectInfo::Type SelectInfo)
	{
		StopReattach();
		Selected = NewSelection == ClearDebugObjectItem ? TSharedPtr<FDebugObjectIdentifier>() : NewSelection;
		OnDebugObjectChangedDelegate.Broadcast();
	}
	
	void SDebugObjectSelector::ComboBox_OnComboBoxOpening()
	{
		RegenerateDebugObjects();
	}
	
	void SDebugObjectSelector::RegenerateDebugObjects()
	{
		TArray<FDebugObjectIdentifier> NewDebugObjects;
		GetDebugObjectsDelegate.ExecuteIfBound(NewDebugObjects);
		
		DebugObjects.Empty();

		const FDebugObjectIdentifier* SelectedId = nullptr;
		
		// try to find current selection in list:
		if (Selected)
		{
			// first match by object pointer
			for (const FDebugObjectIdentifier& DebugObject : NewDebugObjects)
			{
				if (Selected->Object.IsValid())
				{
					if (DebugObject.Object == Selected->Object)
					{
						SelectedId = &DebugObject;
						break;
					}
				}
			}
		
			if (SelectedId == nullptr)
			{
				// next match by trace id (objects are always null when debugging a loaded trace file)
				for (const FDebugObjectIdentifier& DebugObject : NewDebugObjects)
				{
					if (Selected->TraceId != 0)
					{
						if (DebugObject.TraceId == Selected->TraceId)
						{
							SelectedId = &DebugObject;
							break;
						}
					}
				}
			
				if (SelectedId == nullptr)
				{
					// then match by Label  (when you stop and restart pie, selection will be retained by name)
					for (const FDebugObjectIdentifier& DebugObject : NewDebugObjects)
					{
						if (!Selected->Label.IsEmpty())
						{
							if (DebugObject.Label == Selected->Label)
							{
								SelectedId = &DebugObject;
								break;
							}
						}
					}			
				}
			}
		}
		
		if (SelectedId)
		{
			// if we found a selection copy over it
			*Selected = *SelectedId;
		}

		DebugObjects.Add(ClearDebugObjectItem);
		for (const FDebugObjectIdentifier& DebugObject : NewDebugObjects)
		{
			// SComboBox tracks its selection by shared pointer identity, so the entry standing for the current selection
			// has to be the retained one rather than a fresh copy of it - otherwise the combo loses its selection.
			DebugObjects.Add(&DebugObject == SelectedId ? Selected : MakeShared<FDebugObjectIdentifier>(DebugObject));
		}
	}

	void SDebugObjectSelector::HandleWorldInitializedActors(const FActorsInitializedParams& InParams)
	{
		// Only a selection whose object has gone away needs carrying over. A live one is still valid, which is also
		// the case for every client world after the first in a networked session once the selection has reattached.
		if (InParams.World == nullptr || InParams.World->WorldType != EWorldType::PIE || !Selected.IsValid() || Selected->Object.IsValid())
		{
			return;
		}

		// Each world coming up can bring the candidate with it, so a pending reattach gets the full window again
		ReattachDeadline = FPlatformTime::Seconds() + Private::ReattachTimeoutSeconds;
		if (ReattachTickerHandle.IsValid() || TryReattach())
		{
			return;
		}

		ReattachTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SDebugObjectSelector::TickReattach), Private::ReattachRetryIntervalSeconds);
	}

	void SDebugObjectSelector::HandleWorldBeginTearDown(UWorld* InWorld)
	{
		// The selection is kept while stopped so the next session can reattach to it
		if (InWorld != nullptr && InWorld->WorldType == EWorldType::PIE)
		{
			StopReattach();
		}
	}

	bool SDebugObjectSelector::TickReattach(float InDeltaTime)
	{
		if (!Selected.IsValid() || TryReattach())
		{
			ReattachTickerHandle.Reset();
			return false;
		}

		if (FPlatformTime::Seconds() < ReattachDeadline)
		{
			return true;
		}

		ReattachTickerHandle.Reset();
		Selected.Reset();
		RegenerateDebugObjects();
		OnDebugObjectChangedDelegate.Broadcast();
		return false;
	}

	bool SDebugObjectSelector::TryReattach()
	{
		if (Selected->Label.IsEmpty())
		{
			return false;
		}

		TArray<FDebugObjectIdentifier> Candidates;
		GetDebugObjectsDelegate.ExecuteIfBound(Candidates);

		// A live object is required: a Rewind Debugger session left over from the previous run still lists the old
		// objects under the same labels, but they no longer resolve to anything
		const FDebugObjectIdentifier* Match = Candidates.FindByPredicate([this](const FDebugObjectIdentifier& InCandidate)
		{
			return InCandidate.Object.IsValid() && InCandidate.Label == Selected->Label;
		});

		if (Match == nullptr)
		{
			return false;
		}

		*Selected = *Match;
		RegenerateDebugObjects();
		OnDebugObjectChangedDelegate.Broadcast();
		return true;
	}

	void SDebugObjectSelector::StopReattach()
	{
		if (ReattachTickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(ReattachTickerHandle);
			ReattachTickerHandle.Reset();
		}
	}
	
	FDebugObjectIdentifier SDebugObjectSelector::GetDebugObject() const
	{
		return Selected.IsValid() ? *Selected : FDebugObjectIdentifier();
	}

	void SDebugObjectSelector::SetDebugObject(const FDebugObjectIdentifier& InDebugObject)
	{
		StopReattach();

		const bool bIsEmpty =!InDebugObject.Object.IsValid() && InDebugObject.TraceId == 0 && InDebugObject.Label.IsEmpty();
		Selected = bIsEmpty ? TSharedPtr<FDebugObjectIdentifier>() : MakeShared<FDebugObjectIdentifier>(InDebugObject);

		// Re-resolve against the current candidates so the combo list holds the new selection's shared pointer
		RegenerateDebugObjects();
		OnDebugObjectChangedDelegate.Broadcast();
	}

	FDelegateHandle SDebugObjectSelector::RegisterOnDebugObjectChanged(FOnDebugObjectChanged::FDelegate InDelegate)
	{
		return OnDebugObjectChangedDelegate.Add(InDelegate);
	}
	
	bool SDebugObjectSelector::UnregisterOnDebugObjectChanged(const FDelegateHandle InHandle)
	{
		return OnDebugObjectChangedDelegate.Remove(InHandle);
	}
}

#undef LOCTEXT_NAMESPACE