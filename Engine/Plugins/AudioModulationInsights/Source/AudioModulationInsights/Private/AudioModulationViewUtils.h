// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioInsightsStyle.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Providers/AudioModulationTraceProvider.h"
#include "Views/AudioModulationInsightsCommands.h"
#include "Views/TableDashboardViewFactory.h"

namespace AudioModulationInsights
{
	inline bool SelectedItemIsAsset(const TSharedPtr<UE::Audio::Insights::SScrollableListView<TSharedPtr<UE::Audio::Insights::IDashboardDataViewEntry>>>& InFilteredEntriesListView)
	{
		if (!InFilteredEntriesListView.IsValid())
		{
			return false;
		}

		const TArray<TSharedPtr<UE::Audio::Insights::IDashboardDataViewEntry>> Items = InFilteredEntriesListView->GetSelectedItems();
		for (const TSharedPtr<UE::Audio::Insights::IDashboardDataViewEntry>& Item : Items)
		{
			if (Item.IsValid())
			{
				const FAudioModulationDashboardEntry& Entry = FAudioModulationDashboardEntry::CastEntry(*Item);
				if (Entry.bIsAsset)
				{
					return true;
				}
			}
		}

		return false;
	}

	inline UE::Audio::Insights::FTraceTableDashboardViewFactory::FColumnData MakeIDColumnData()
	{
		using namespace UE::Audio::Insights;

		return
		{
			.DisplayName = NSLOCTEXT("AudioModulationInsights", "AudioModulation_ModulatorIDColumnName", "Modulator ID"),
			.GetDisplayValue = [](const IDashboardDataViewEntry& InData) { return FText::AsNumber(FAudioModulationDashboardEntry::CastEntry(InData).ModulatorId); },
			.GetIconName = nullptr,
			.bDefaultHidden = true,
			.FillWidth = 0.08f
		};
	}

	inline UE::Audio::Insights::FTraceTableDashboardViewFactory::FColumnData MakeNameColumnData()
	{
		using namespace UE::Audio::Insights;

		return
		{
			.DisplayName = NSLOCTEXT("AudioModulationInsights", "AudioModulation_ModulatorNameColumnName", "Modulator Name"),
			.GetDisplayValue = [](const IDashboardDataViewEntry& InData) { return FText::FromString(FAudioModulationDashboardEntry::CastEntry(InData).DisplayName); },
			.GetIconName = nullptr,
			.bDefaultHidden = false,
			.FillWidth = 0.15f
		};
	}

	inline UE::Audio::Insights::FTraceTableDashboardViewFactory::FColumnData MakeTypeColumnData()
	{
		using namespace UE::Audio::Insights;

		return
		{
			.DisplayName = NSLOCTEXT("AudioModulationInsights", "AudioModulation_ModulatorTypeColumnName", "Modulator Type"),
			.GetDisplayValue = [](const IDashboardDataViewEntry& InData)
			{
				return GetModulatorTraceTypeName(FAudioModulationDashboardEntry::CastEntry(InData).ModulatorType);
			},
			.GetIconName = [](const IDashboardDataViewEntry& InData)
			{
				switch (FAudioModulationDashboardEntry::CastEntry(InData).ModulatorType)
				{
					case EModulatorTraceType::ControlBus: return "AudioInsights.Icon.Modulation.ControlBus";
					case EModulatorTraceType::ControlBusMix: return "AudioInsights.Icon.Modulation.ControlBusMix";
					case EModulatorTraceType::Generator: return "AudioInsights.Icon.Modulation.Generator";
					case EModulatorTraceType::ParameterPatch: return "AudioInsights.Icon.Modulation.ParameterPatch";
					case EModulatorTraceType::COUNT: break;
				}

				return "";
			},
			.bDefaultHidden = false,
			.FillWidth = 0.15f
		};
	}

	inline UE::Audio::Insights::FTraceTableDashboardViewFactory::FColumnData MakeBypassedColumnData()
	{
		using namespace UE::Audio::Insights;

		return
		{
			.DisplayName = NSLOCTEXT("AudioModulationInsights", "AudioModulation_ModulatorBypassedColumnName", "Bypassed"),
			.GetDisplayValue = [](const IDashboardDataViewEntry& InData) { return FText::GetEmpty(); },
			.GetIconName = [](const IDashboardDataViewEntry& InData) { return FAudioModulationDashboardEntry::CastEntry(InData).bIsBypassed ? "AudioInsights.Icon.CheckBoxCheck" : "AudioInsights.Icon.CheckBoxIndeterminate"; },
			.bDefaultHidden = false,
			.FillWidth = 0.08f
		};
	}

	inline UE::Audio::Insights::FTraceTableDashboardViewFactory::FColumnData MakeAssetColumnData()
	{
		using namespace UE::Audio::Insights;

		return
		{
			.DisplayName = NSLOCTEXT("AudioModulationInsights", "AudioModulation_ModulatorAssetColumnName", "Asset"),
			.GetDisplayValue = [](const IDashboardDataViewEntry& InData) { return FText::GetEmpty(); },
			.GetIconName = [](const IDashboardDataViewEntry& InData) { return FAudioModulationDashboardEntry::CastEntry(InData).bIsAsset ? "AudioInsights.Icon.CheckBoxCheck" : "AudioInsights.Icon.CheckBoxIndeterminate"; },
			.bDefaultHidden = false,
			.FillWidth = 0.04f,
			.HeaderRowTooltip = NSLOCTEXT("AudioModulationInsights", "AudioModulation_ModulatorAssetColumnTooltip", "Non-asset entries are generated at runtime (e.g. via Blueprints or code).")
		};
	}

	inline void AddBrowseEditMenuEntries(FMenuBuilder& InMenuBuilder, const TSharedPtr<UE::Audio::Insights::SScrollableListView<TSharedPtr<UE::Audio::Insights::IDashboardDataViewEntry>>>& InFilteredEntriesListView)
	{
		if (SelectedItemIsAsset(InFilteredEntriesListView))
		{
			const FAudioModulationInsightsCommands& Commands = FAudioModulationInsightsCommands::Get();
			InMenuBuilder.AddMenuEntry(Commands.GetBrowseCommand(), NAME_None, TAttribute<FText>(), TAttribute<FText>(), UE::Audio::Insights::FSlateStyle::Get().CreateIcon("AudioInsights.Icon.SoundDashboard.Browse"));
			InMenuBuilder.AddMenuEntry(Commands.GetEditCommand(), NAME_None, TAttribute<FText>(), TAttribute<FText>(), UE::Audio::Insights::FSlateStyle::Get().CreateIcon("AudioInsights.Icon.SoundDashboard.Edit"));
		}
	}
} // namespace AudioModulationInsights
