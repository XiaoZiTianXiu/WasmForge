// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Views/SubmixDashboardViewFactory.h"

#include "AudioInsightsModule.h"
#include "AudioInsightsStyle.h"
#include "AudioInsightsTimingViewExtender.h"
#include "IAudioInsightsModule.h"
#include "Internationalization/Text.h"
#include "Providers/AudioMeterProvider.h"
#include "Providers/SubmixTraceProvider.h"
#include "Widgets/Input/SCheckBox.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#endif // WITH_EDITOR

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
#include "Audio/AudioDebug.h"
#include "AudioDeviceManager.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG

#define LOCTEXT_NAMESPACE "AudioInsights"

namespace UE::Audio::Insights
{
	namespace FSubmixDashboardViewFactoryPrivate
	{
		const FSubmixDashboardEntry& CastEntry(const IDashboardDataViewEntry& InData)
		{
			return static_cast<const FSubmixDashboardEntry&>(InData);
		};

		const FSlateColor SubmixMeterTextColor(FColor(30, 240, 90));

		TSharedRef<SWidget> CreateActivityDot(const TSharedRef<IDashboardDataViewEntry>& InRowData, const FSlateBrush& InDotBrush, const TFunction<bool(const FSubmixDashboardEntry&)>& InHasActivity)
		{
			return SNew(SBox)
				.Clipping(EWidgetClipping::ClipToBounds)
				.Padding(6.0f)
				.Visibility_Lambda([InRowData, InHasActivity]()
				{
					const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(InRowData.Get());
					return InHasActivity(SubmixDashboardEntry) ? EVisibility::Visible : EVisibility::Hidden;
				})
				[
					SNew(SImage)
					.Image(&InDotBrush)
				];
		}

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
		enum class ESubmixMuteSoloMode : uint8
		{
			Mute,
			Solo
		};

		constexpr float MuteSoloLowerAlpha = 0.6f;

		const FName MuteColumnName        = "Mute";
		const FText MuteColumnDisplayName = LOCTEXT("SubmixDashboard_MuteColumnDisplayName", "Mute");
		const FText MuteColumnTooltip     = LOCTEXT("SubmixDashboard_MuteColumnTooltip", "Mute a submix.");
		const FText MuteButtonTooltip     = LOCTEXT("SubmixDashboard_MuteButtonTooltip", "Mute this submix.");

		const FName SoloColumnName        = "Solo";
		const FText SoloColumnDisplayName = LOCTEXT("SubmixDashboard_SoloColumnDisplayName", "Solo");
		const FText SoloColumnTooltip     = LOCTEXT("SubmixDashboard_SoloColumnTooltip", "Solo a submix.\nSolo will apply to all submixes connected to the soloed submix.");
		const FText SoloButtonTooltip     = LOCTEXT("SubmixDashboard_SoloButtonTooltip", "Solo this submix.\nSolo will apply to all submixes connected to this submix.");

		FName GetSubmixAssetFName(const FSubmixDashboardEntry& InEntry)
		{
			const FSoftObjectPath AssetPath(InEntry.Name);

			return AssetPath.IsValid() ? AssetPath.GetAssetFName() : FName(InEntry.Name);
		}

		TSharedRef<SWidget> CreateMuteSoloButton(const ESubmixMuteSoloMode InMode, const FName InAssetName)
		{
			const bool bIsMute = (InMode == ESubmixMuteSoloMode::Mute);
			const FString AssetString = InAssetName.ToString();

			return SNew(SCheckBox)
				.Style(&FSlateStyle::Get().GetWidgetStyle<FCheckBoxStyle>("SoundDashboard.MuteSoloButton"))
				.IsChecked(ECheckBoxState::Unchecked)
				.OnCheckStateChanged_Lambda([InAssetName, bIsMute](ECheckBoxState)
				{
					if (FAudioDeviceManager* AudioDeviceManager = FAudioDeviceManager::Get())
					{
						::Audio::FAudioDebugger& Debugger = AudioDeviceManager->GetDebugger();

						if (bIsMute)
						{
							Debugger.ToggleMuteSubmix(InAssetName);
						}
						else
						{
							Debugger.ToggleSoloSubmixChain(InAssetName);
						}
					}
				})
				[
					SNew(SImage)
					.Image(FSlateStyle::Get().CreateIcon(bIsMute ? "AudioInsights.Icon.SoundDashboard.Mute" : "AudioInsights.Icon.SoundDashboard.Solo").GetIcon())
					.ToolTipText(bIsMute ? MuteButtonTooltip : SoloButtonTooltip)
					.ColorAndOpacity_Lambda([InAssetName, AssetString, bIsMute]()
					{
						FAudioDeviceManager* AudioDeviceManager = FAudioDeviceManager::Get();
						if (AudioDeviceManager == nullptr)
						{
							return FSlateColor(FLinearColor::Transparent);
						}

						const ::Audio::FAudioDebugger& Debugger = AudioDeviceManager->GetDebugger();

						bool bIsSoloed = false;
						bool bIsMuted  = false;
						FString Reason;

						Debugger.QuerySoloMuteSubmix(AssetString, bIsSoloed, bIsMuted, Reason);

						if (bIsMute)
						{
							if (Debugger.IsSubmixExplicitlyMuted(InAssetName))
							{
								return bIsSoloed
									? FSlateColor(FStyleColors::White.GetSpecifiedColor().CopyWithNewOpacity(0.25f))
									: FSlateColor(FStyleColors::White);
							}

							if (bIsMuted)
							{
								return FSlateColor(FStyleColors::White.GetSpecifiedColor().CopyWithNewOpacity(0.25f));
							}
						}
						else
						{
							if (bIsSoloed)
							{
								return Debugger.IsSubmixExplicitlySoloed(InAssetName)
									? FSlateColor(FStyleColors::White)
									: FSlateColor(FStyleColors::White.GetSpecifiedColor().CopyWithNewOpacity(MuteSoloLowerAlpha));
							}
						}

						return FSlateColor(FLinearColor::Transparent);
					})
				];
		}

		TSharedRef<SWidget> CreateClearMuteSoloButton()
		{
			return SNew(SButton)
				.ButtonStyle(&FAppStyle::Get().GetWidgetStyle<FButtonStyle>("SimpleButton"))
				.ToolTipText(LOCTEXT("SubmixDashboard_ClearMutesAndSolosTooltip", "Clears all assigned submix mute/solo states."))
				.OnClicked_Lambda([]()
				{
					if (FAudioDeviceManager* const AudioDeviceManager = FAudioDeviceManager::Get())
					{
						AudioDeviceManager->GetDebugger().ClearSubmixMuteSoloState();
					}

					return FReply::Handled();
				})
				[
					FSlateStyle::Get().CreateButtonContentWidget("AudioInsights.Icon.SoundDashboard.Reset", LOCTEXT("SubmixDashboard_ClearMutesAndSolosText", "Clear All Submix Mutes/Solos"), "SmallButtonText")
				];
		}
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG
	}

	FSubmixDashboardViewFactory::FSubmixDashboardViewFactory()
	{
		IAudioInsightsTraceModule& AudioInsightsTraceModule = IAudioInsightsModule::GetChecked().GetTraceModule();

		SubmixProvider = MakeShared<FSubmixTraceProvider>();

		AudioInsightsTraceModule.AddTraceProvider(SubmixProvider);

		Providers = TArray<TSharedPtr<FTraceProviderBase>>
		{
			SubmixProvider
		};

		SortByColumn = "Name";
		SortMode     = EColumnSortMode::Ascending;

		SubmixProvider->OnSubmixAdded.BindRaw(this, &FSubmixDashboardViewFactory::HandleOnSubmixAdded);
		SubmixProvider->OnSubmixRemoved.BindRaw(this, &FSubmixDashboardViewFactory::HandleOnSubmixRemoved);
		SubmixProvider->OnSubmixLoaded.BindRaw(this, &FSubmixDashboardViewFactory::HandleOnSubmixLoaded);
		SubmixProvider->OnSubmixListUpdated.BindRaw(this, &FSubmixDashboardViewFactory::RequestListRefresh);
		SubmixProvider->OnTimeMarkerUpdated.BindRaw(this, &FSubmixDashboardViewFactory::HandleOnTimeMarkerUpdated);
	}

	FSubmixDashboardViewFactory::~FSubmixDashboardViewFactory()
	{
		SubmixProvider->OnSubmixAdded.Unbind();
		SubmixProvider->OnSubmixRemoved.Unbind();
		SubmixProvider->OnSubmixLoaded.Unbind();
		SubmixProvider->OnSubmixListUpdated.Unbind();
		SubmixProvider->OnTimeMarkerUpdated.Unbind();
	}

	FName FSubmixDashboardViewFactory::GetName() const
	{
		return "Submix";
	}

	FText FSubmixDashboardViewFactory::GetDisplayName() const
	{
		return LOCTEXT("AudioDashboard_Submix_DisplayName", "Submixes");
	}
	
	FSlateIcon FSubmixDashboardViewFactory::GetIcon() const
	{
		return FSlateStyle::Get().CreateIcon("AudioInsights.Icon.Submix");
	}

	EDefaultDashboardTabStack FSubmixDashboardViewFactory::GetDefaultTabStack() const
	{
		return EDefaultDashboardTabStack::Analysis;
	}

	TSharedRef<SWidget> FSubmixDashboardViewFactory::GenerateWidgetForColumn(TSharedRef<IDashboardDataViewEntry> InRowData, const FName& InColumnName)
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		constexpr float ActivityDotRadius = 4.0f;
		static const FVector2f ActivityDotSize(7.0f, 7.0f);

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
		if (InColumnName == MuteColumnName || InColumnName == SoloColumnName)
		{
			const FSubmixDashboardEntry& Entry = CastEntry(InRowData.Get());
			const FName AssetName = GetSubmixAssetFName(Entry);
			const ESubmixMuteSoloMode Mode = (InColumnName == MuteColumnName) ? ESubmixMuteSoloMode::Mute : ESubmixMuteSoloMode::Solo;

			return CreateMuteSoloButton(Mode, AssetName);
		}
		else
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG
		if (InColumnName == "In")
		{
			constexpr FLinearColor InputDotColor(0.027f, 0.6f, 0.7f);
			static const FSlateRoundedBoxBrush InputDotBrush(InputDotColor, ActivityDotRadius, ActivityDotSize);

			return CreateActivityDot(InRowData, InputDotBrush, [](const FSubmixDashboardEntry& InEntry) { return InEntry.bHasInputActivity; });
		}
		else if (InColumnName == "Out")
		{
			constexpr FLinearColor OutputDotColor(0.027f, 0.541f, 0.22f);
			static const FSlateRoundedBoxBrush OutputDotBrush(OutputDotColor, ActivityDotRadius, ActivityDotSize);

			return CreateActivityDot(InRowData, OutputDotBrush, [](const FSubmixDashboardEntry& InEntry) { return InEntry.bHasActivity; });
		}
		else if (InColumnName == "Name")
		{
			const FColumnData& ColumnData = GetColumns()[InColumnName];
			const FText ValueText = ColumnData.GetDisplayValue(InRowData.Get());

			if (ValueText.IsEmpty())
			{
				return SNullWidget::NullWidget;
			}

			const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(*InRowData);

			if (ShouldUpdateAudioMeter(SubmixDashboardEntry) && !SubmixDashboardEntry.AudioMeterInfo->EnvelopeValues.IsEmpty())
			{
				FAudioMeterProvider::OnUpdateAudioMeterInfo.ExecuteIfBound(SubmixDashboardEntry.SubmixId, SubmixDashboardEntry.AudioMeterInfo, SubmixDashboardEntry.GetDisplayName());
			}

			return SNew(SHorizontalBox)
				.Clipping(EWidgetClipping::ClipToBounds)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SCheckBox)
					.IsChecked_Lambda([this, InRowData]()
					{
						const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(*InRowData);

						return CheckedSubmixes.Contains(SubmixDashboardEntry.SubmixId) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
					})
					.OnCheckStateChanged_Lambda([this, InRowData](ECheckBoxState NewState)
					{
						const bool bIsChecked = NewState == ECheckBoxState::Checked;

						// When the clicked row is part of the current multi-selection, the new state propagates to
						// every selected row (bulk-enable after Shift+Click). Otherwise it only affects the clicked row.
						TArray<TSharedPtr<IDashboardDataViewEntry>> EntriesToToggle;

						if (FilteredEntriesListView.IsValid())
						{
							const TArray<TSharedPtr<IDashboardDataViewEntry>> SelectedItems = FilteredEntriesListView->GetSelectedItems();

							if (SelectedItems.Contains(InRowData.ToSharedPtr()))
							{
								EntriesToToggle = SelectedItems;
							}
						}

						// Clicked row is not part of the current selection: toggle only that one row.
						if (EntriesToToggle.IsEmpty())
						{
							EntriesToToggle.Emplace(InRowData.ToSharedPtr());
						}

						for (const TSharedPtr<IDashboardDataViewEntry>& Entry : EntriesToToggle)
						{
							if (Entry.IsValid())
							{
								const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(*Entry);
								SetSubmixEnvelopeFollowerEnabled(SubmixDashboardEntry, bIsChecked);
							}
						}
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.MinDesiredWidth(5.0f)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text(ValueText)
					.ToolTipText(ValueText)
					.OnDoubleClicked_Lambda([this, InRowData](const FGeometry& MyGeometry, const FPointerEvent& PointerEvent)
					{
#if WITH_EDITOR
						if (GEditor)
						{
							const TSharedPtr<IObjectDashboardEntry> ObjectData = StaticCastSharedPtr<IObjectDashboardEntry>(InRowData.ToSharedPtr());
							if (ObjectData.IsValid())
							{
								const TObjectPtr<UObject> Object = ObjectData->GetObject();
								if (Object && Object->IsAsset())
								{
									GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Object);
									return FReply::Handled();
								}
							}
						}
#endif // WITH_EDITOR

						return FReply::Unhandled();
					})
				];
		}

		return SNullWidget::NullWidget;
	}

	void FSubmixDashboardViewFactory::ProcessEntries(FTraceTableDashboardViewFactory::EProcessReason Reason)
	{
		const FString FilterString = GetSearchFilterText().ToString();
		
		FTraceTableDashboardViewFactory::FilterEntries<FSubmixTraceProvider>([&FilterString](const IDashboardDataViewEntry& Entry)
		{
			const FSubmixDashboardEntry& SubmixEntry = static_cast<const FSubmixDashboardEntry&>(Entry);
			
			return SubmixEntry.GetDisplayName().ToString().Contains(FilterString);
		});

		if (bShouldRebuildAudioMeters)
		{
			RebuildAudioMeters();
			bShouldRebuildAudioMeters = false;
		}
		else if (bListRefreshed)
		{
			UpdateAudioMeters();
			bListRefreshed = false;
		}
		else if (bShouldReactivateAudioMeters)
		{
			ReactivateAudioMeters();
			bShouldReactivateAudioMeters = false;
		}
	}

	TSharedRef<SWidget> FSubmixDashboardViewFactory::MakeWidget(TSharedRef<SDockTab> OwnerTab, const FSpawnTabArgs& SpawnTabArgs)
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		if (!DashboardWidget.IsValid())
		{
			FAudioInsightsModule& AudioInsightsModule = FAudioInsightsModule::GetChecked();
			AudioInsightsModule.GetTimingViewExtender().OnTimeControlMethodReset.AddSP(this, &FSubmixDashboardViewFactory::HandleOnTimeControlMethodReset);

			TSharedRef<SWidget> TableWidget = FTraceTableDashboardViewFactory::MakeWidget(OwnerTab, SpawnTabArgs);

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
			SAssignNew(DashboardWidget, SVerticalBox)
			// Clear All Submix Mutes/Solos
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			.Padding(3.0f, 5.0f, 0.0f, 0.0f)
			[
				CreateClearMuteSoloButton()
			]
			// Table
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				TableWidget
			];
#else
			DashboardWidget = TableWidget;
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG
		}
#if WITH_EDITOR
		else
		{
			if (SubmixProvider.IsValid())
			{
				SubmixProvider->RequestEntriesUpdate();
			}
		}
#endif // WITH_EDITOR

		// Update audio meters (if any has been checked previously)
		UpdateAudioMeters();

		return DashboardWidget->AsShared();
	}

	void FSubmixDashboardViewFactory::SetSubmixEnvelopeFollowerEnabled(const FSubmixDashboardEntry& InSubmixDashboardEntry, const bool bInEnabled)
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		if (bInEnabled)
		{
			CheckedSubmixes.Emplace(InSubmixDashboardEntry.SubmixId);
			FAudioMeterProvider::OnAddAudioMeter.ExecuteIfBound(InSubmixDashboardEntry.SubmixId, InSubmixDashboardEntry.AudioMeterInfo, InSubmixDashboardEntry.GetDisplayName(), SubmixMeterTextColor, FSoftObjectPath(InSubmixDashboardEntry.Name).GetAssetFName());
			FAudioMeterProvider::OnUserEnabledAudioMeter.ExecuteIfBound();
		}
		else
		{
			CheckedSubmixes.Remove(InSubmixDashboardEntry.SubmixId);
			FAudioMeterProvider::OnRemoveAudioMeter.ExecuteIfBound(InSubmixDashboardEntry.SubmixId);
		}
	}

	const TMap<FName, FTraceTableDashboardViewFactory::FColumnData>& FSubmixDashboardViewFactory::GetColumns() const
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		auto CreateColumnData = []()
		{
			return TMap<FName, FTraceTableDashboardViewFactory::FColumnData>
			{
#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
				{
					MuteColumnName,
					{
						MuteColumnDisplayName,
						nullptr,									/* GetDisplayValue */
						nullptr,									/* GetIconName */
						false,										/* bDefaultHidden */
						0.0f,										/* FillWidth (unused) */
						TOptional<float>(30.0f),					/* FixedWidth */
						EHorizontalAlignment::HAlign_Center,
						nullptr,									/* GetIconColor */
						nullptr,									/* GetIconTooltip */
						"AudioInsights.Icon.SoundDashboard.Mute",	/* HeaderRowIconName */
						MuteColumnTooltip,							/* HeaderRowTooltip */
						false										/* bShowDisplayName */
					}
				},
				{
					SoloColumnName,
					{
						SoloColumnDisplayName,
						nullptr,									/* GetDisplayValue */
						nullptr,									/* GetIconName */
						false,										/* bDefaultHidden */
						0.0f,										/* FillWidth (unused) */
						TOptional<float>(30.0f),					/* FixedWidth */
						EHorizontalAlignment::HAlign_Center,
						nullptr,									/* GetIconColor */
						nullptr,									/* GetIconTooltip */
						"AudioInsights.Icon.SoundDashboard.Solo",	/* HeaderRowIconName */
						SoloColumnTooltip,							/* HeaderRowTooltip */
						false										/* bShowDisplayName */
					}
				},
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG
				{
					"In",
					{
						LOCTEXT("SubmixDashboard_InDisplayName", "In"),
						[](const IDashboardDataViewEntry& InData) { return FText::GetEmpty(); },
						nullptr,	/* GetIconName */
						false,		/* bDefaultHidden */
						0.0f,		/* FillWidth (unused) */
						TOptional<float>(44.0f),	/* FixedWidth */
						EHorizontalAlignment::HAlign_Center,
						nullptr,	/* GetIconColor */
						nullptr,	/* GetIconTooltip */
						NAME_None,	/* HeaderRowIconName */
						LOCTEXT("SubmixDashboard_InTooltip", "Input activity: this submix is receiving audio.")
					}
				},
				{
					"Out",
					{
						LOCTEXT("SubmixDashboard_OutDisplayName", "Out"),
						[](const IDashboardDataViewEntry& InData) { return FText::GetEmpty(); },
						nullptr,	/* GetIconName */
						false,		/* bDefaultHidden */
						0.0f,		/* FillWidth (unused) */
						TOptional<float>(44.0f),	/* FixedWidth */
						EHorizontalAlignment::HAlign_Center,
						nullptr,	/* GetIconColor */
						nullptr,	/* GetIconTooltip */
						NAME_None,	/* HeaderRowIconName */
						LOCTEXT("SubmixDashboard_OutTooltip", "Output activity: this submix is producing audio.")
					}
				},
				{
					"Name",
					{
						LOCTEXT("SubmixDashboard_NameColumnDisplayName", "Name"),
						[](const IDashboardDataViewEntry& InData) { return CastEntry(InData).GetDisplayName(); },
						nullptr,	/* GetIconName */
						false,		/* bDefaultHidden */
						1.0f,		/* FillWidth */
						{},			/* FixedWidth */
						EHorizontalAlignment::HAlign_Left
					}
				}
			};
		};

		static const TMap<FName, FTraceTableDashboardViewFactory::FColumnData> ColumnData = CreateColumnData();

		return ColumnData;
	}

	void FSubmixDashboardViewFactory::SortTable()
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		if (SortByColumn == "In")
		{
			SortByPredicate<FSubmixDashboardEntry>([](const FSubmixDashboardEntry& InA, const FSubmixDashboardEntry& InB)
			{
				return InA.bHasInputActivity && !InB.bHasInputActivity;
			});
		}
		else if (SortByColumn == "Out")
		{
			SortByPredicate<FSubmixDashboardEntry>([](const FSubmixDashboardEntry& InA, const FSubmixDashboardEntry& InB)
			{
				return InA.bHasActivity && !InB.bHasActivity;
			});
		}
		else if (SortByColumn == "Name")
		{
			SortByPredicate<FSubmixDashboardEntry>([](const FSubmixDashboardEntry& InA, const FSubmixDashboardEntry& InB)
			{
				return InA.GetDisplayName().CompareToCaseIgnored(InB.GetDisplayName()) < 0;
			});
		}
	}

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
	bool FSubmixDashboardViewFactory::IsColumnSortable(const FName& InColumnId) const
	{
		return InColumnId != "Mute" && InColumnId != "Solo";
	}

#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG

	void FSubmixDashboardViewFactory::RebuildAudioMeters() const
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		for (const TSharedPtr<IDashboardDataViewEntry>& Entry : DataViewEntries)
		{
			const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(*Entry);

			if (ShouldUpdateAudioMeter(SubmixDashboardEntry))
			{
				FAudioMeterProvider::OnAddAudioMeter.ExecuteIfBound(SubmixDashboardEntry.SubmixId, SubmixDashboardEntry.AudioMeterInfo, SubmixDashboardEntry.GetDisplayName(), SubmixMeterTextColor, FSoftObjectPath(SubmixDashboardEntry.Name).GetAssetFName());

				if (!SubmixDashboardEntry.AudioMeterInfo->EnvelopeValues.IsEmpty())
				{
					FAudioMeterProvider::OnUpdateAudioMeterInfo.ExecuteIfBound(SubmixDashboardEntry.SubmixId, SubmixDashboardEntry.AudioMeterInfo, SubmixDashboardEntry.GetDisplayName());
				}
			}
			else
			{
				FAudioMeterProvider::OnRemoveAudioMeter.ExecuteIfBound(SubmixDashboardEntry.SubmixId);
			}
		}
	}

	bool FSubmixDashboardViewFactory::ShouldUpdateAudioMeter(const FSubmixDashboardEntry& InSubmixDashboardEntry) const
	{
#if WITH_EDITOR
		if (!SubmixProvider.IsValid())
		{
			return false;
		}
#endif // WITH_EDITOR

		return CheckedSubmixes.Contains(InSubmixDashboardEntry.SubmixId);
	}

	void FSubmixDashboardViewFactory::UpdateAudioMeters() const
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		for (const TSharedPtr<IDashboardDataViewEntry>& Entry : DataViewEntries)
		{
			const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(*Entry);

			if (CheckedSubmixes.Find(SubmixDashboardEntry.SubmixId) != nullptr)
			{
				FAudioMeterProvider::OnUpdateAudioMeterInfo.ExecuteIfBound(SubmixDashboardEntry.SubmixId, SubmixDashboardEntry.AudioMeterInfo, SubmixDashboardEntry.GetDisplayName());
			}
		}
	}

	void FSubmixDashboardViewFactory::HandleOnSubmixAdded(const uint32 InSubmixId)
	{
		RequestListRefresh();
	}

	void FSubmixDashboardViewFactory::HandleOnSubmixRemoved(const uint32 InSubmixId)
	{
		FAudioMeterProvider::OnRemoveAudioMeter.ExecuteIfBound(InSubmixId);
		RequestListRefresh();
	}

	void FSubmixDashboardViewFactory::ReactivateAudioMeters()
	{
		using namespace FSubmixDashboardViewFactoryPrivate;

		for (auto It = PendingToReactivateSubmixIds.CreateIterator(); It; ++It)
		{
			const TSharedPtr<IDashboardDataViewEntry>* FoundEntry = DataViewEntries.FindByPredicate([&InSubmixId = *It](const TSharedPtr<IDashboardDataViewEntry>& Entry)
				{
					const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(*Entry);

					return SubmixDashboardEntry.SubmixId == InSubmixId;
				});

			if (FoundEntry)
			{
				const TSharedPtr<IDashboardDataViewEntry> Entry = *FoundEntry;
				const FSubmixDashboardEntry& SubmixDashboardEntry = CastEntry(*Entry);

				FAudioMeterProvider::OnAddAudioMeter.ExecuteIfBound(SubmixDashboardEntry.SubmixId, SubmixDashboardEntry.AudioMeterInfo, SubmixDashboardEntry.GetDisplayName(), SubmixMeterTextColor, FSoftObjectPath(SubmixDashboardEntry.Name).GetAssetFName());
				FAudioMeterProvider::OnUpdateAudioMeterInfo.ExecuteIfBound(SubmixDashboardEntry.SubmixId, SubmixDashboardEntry.AudioMeterInfo, SubmixDashboardEntry.GetDisplayName());

				It.RemoveCurrent();
			}
		}
	}

	void FSubmixDashboardViewFactory::HandleOnSubmixLoaded(const uint32 InSubmixId)
	{
		if (CheckedSubmixes.Contains(InSubmixId))
		{
			PendingToReactivateSubmixIds.Emplace(InSubmixId);
			bShouldReactivateAudioMeters = true;
		}
	}

	void FSubmixDashboardViewFactory::HandleOnTimeMarkerUpdated()
	{
		bShouldRebuildAudioMeters = true;
	}

	void FSubmixDashboardViewFactory::HandleOnTimeControlMethodReset()
	{
		bShouldRebuildAudioMeters = true;
	}

	void FSubmixDashboardViewFactory::RequestListRefresh()
	{
		if (FilteredEntriesListView.IsValid())
		{
			FilteredEntriesListView->RequestListRefresh();
		}

		bListRefreshed = true;
	}
} // namespace UE::Audio::Insights

#undef LOCTEXT_NAMESPACE
