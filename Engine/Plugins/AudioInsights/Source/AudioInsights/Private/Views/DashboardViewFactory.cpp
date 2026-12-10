// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Views/DashboardViewFactory.h"

#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"

namespace UE::Audio::Insights
{
	void IDashboardViewFactory::DrawAttentionToTab()
	{
		const TSharedPtr<FTabManager> TabManager = OwningTabManager.Pin();
		if (!TabManager.IsValid())
		{
			return;
		}

		const TSharedPtr<SDockTab> LiveTab = TabManager->FindExistingLiveTab(GetName());
		if (!LiveTab.IsValid())
		{
			// Not docked anywhere: open it (this also brings it to the foreground of its stack).
			TabManager->TryInvokeTab(GetName());
		}
		else if (!LiveTab->IsForeground())
		{
			// Docked but hidden behind another tab in its stack: flash to indicate an update.
			LiveTab->FlashTab();
		}
	}

	FTraceDashboardViewFactoryBase::FTraceDashboardViewFactoryBase()
	{
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(TEXT("TraceDashboardViewFactoryBase"), 0.0f, [this](float DeltaTime)
		{
			Tick(DeltaTime);
			return true;
		});
	}

	FTraceDashboardViewFactoryBase::~FTraceDashboardViewFactoryBase()
	{
		FTSTicker::RemoveTicker(TickerHandle);
	}

	void FTraceDashboardViewFactoryBase::Tick(float InElapsed)
	{
		for (const TSharedPtr<FTraceProviderBase>& Provider : Providers)
		{
			if (!Provider.IsValid())
			{
				continue;
			}

			if (Provider->ShouldForceUpdate())
			{
				Provider->ResetShouldForceUpdate();
 
				UpdateFilterReason = EProcessReason::EntriesUpdated;
			}
			else if (const uint64* CurrentUpdateId = UpdateIds.Find(Provider->GetName()))
			{
				if (*CurrentUpdateId != Provider->GetLastUpdateId())
				{
					UpdateFilterReason = EProcessReason::EntriesUpdated;
				}
			}
			else
			{
				UpdateFilterReason = EProcessReason::EntriesUpdated;
			}
		}

		if (UpdateFilterReason != EProcessReason::None)
		{
			ProcessEntries(UpdateFilterReason);
			if (UpdateFilterReason == EProcessReason::EntriesUpdated)
			{
				for (TSharedPtr<FTraceProviderBase> Provider : Providers)
				{
					if (!Provider.IsValid())
					{
						continue;
					}

					const FName ProviderName = Provider->GetName();
					const uint64 LastUpdateId = Provider->GetLastUpdateId();
					UpdateIds.FindOrAdd(ProviderName) = LastUpdateId;
				}
			}

			RefreshFilteredEntriesListView();
			UpdateFilterReason = EProcessReason::None;
		}

#if WITH_EDITOR
		UpdateDebugDraw(InElapsed);
#endif // WITH_EDITOR
	}
}