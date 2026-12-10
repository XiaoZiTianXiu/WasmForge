// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/SAudioMeterView.h"

#include "AudioDefines.h"
#include "AudioInsightsDataSource.h"
#include "AudioMeterWidgetStyle.h"
#include "DSP/Dsp.h"
#include "Providers/AudioMeterProvider.h"
#include "SAudioMeterWidget.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
#include "Audio/AudioDebug.h"
#include "AudioDeviceManager.h"
#include "AudioInsightsStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG

#define LOCTEXT_NAMESPACE "AudioInsights"

namespace UE::Audio::Insights
{
	namespace SAudioMeterViewPrivate
	{
		float ComputeAudioMeterContainerWidth(const int32 InNumChannels)
		{
			constexpr float MonoAudioMeterMinWidth = 96.0f;
			constexpr float AudioMeterDbScaleWidth = 35.0f;

			const FAudioMeterWidgetStyle& AudioMeterWidgetStyle = FAudioMeterWidgetStyle::GetDefault();

			const float PerChannelWidth = AudioMeterWidgetStyle.MeterSize.Y + AudioMeterWidgetStyle.MeterPadding.Y;
			const float FinalWidth      = PerChannelWidth * FMath::Max(InNumChannels, 1) + AudioMeterDbScaleWidth;

			return FMath::Max(FinalWidth, MonoAudioMeterMinWidth);
		}

		float ComputeNameMaxWidth(const int32 InNumChannels)
		{
			constexpr float NameInnerPadding = 3.0f;

			return ComputeAudioMeterContainerWidth(InNumChannels) - 2.0f * NameInnerPadding;
		}

		const TAttribute<TArray<FAudioMeterChannelInfo>> CreateMeterChannelInfoAttribute(const TSharedRef<FAudioMeterInfo>& InAudioMeterInfo)
		{
			return TAttribute<TArray<FAudioMeterChannelInfo>>::Create([InAudioMeterInfo]()
				{
					TArray<FAudioMeterChannelInfo> MeterChannelInfo;

					const TArray<float>& EnvelopeValues = InAudioMeterInfo->EnvelopeValues;

					if (!EnvelopeValues.IsEmpty())
					{
						MeterChannelInfo.Reserve(EnvelopeValues.Num());

						for (const float EnvelopeValue : EnvelopeValues)
						{
							MeterChannelInfo.Emplace(::Audio::ConvertToDecibels(EnvelopeValue), MIN_VOLUME_DECIBELS, MIN_VOLUME_DECIBELS);
						}
					}
					else
					{
						const int32 NumChannels = InAudioMeterInfo->NumChannels;
							
						for (int32 Index = 0; Index < NumChannels; ++Index)
						{
							MeterChannelInfo.Emplace(MIN_VOLUME_DECIBELS, MIN_VOLUME_DECIBELS, MIN_VOLUME_DECIBELS);
						}
					}

					return MeterChannelInfo;
				});
		}

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
		enum class EMuteSoloMode : uint8
		{
			Mute,
			Solo
		};

		const FText MuteTooltip = LOCTEXT("AudioMeter_MuteTooltip", "Mute this submix.");
		const FText SoloTooltip = LOCTEXT("AudioMeter_SoloTooltip", "Solo this submix.\nSolo will apply to all submixes connected to this submix.");

		TSharedRef<SWidget> CreateMuteSoloButton(const EMuteSoloMode InMode, const FName& InAssetName)
		{
			const bool bIsMute = (InMode == EMuteSoloMode::Mute);
			const FString AssetString = InAssetName.ToString();

			return SNew(SCheckBox)
				.Style(&FSlateStyle::Get().GetWidgetStyle<FCheckBoxStyle>("SoundDashboard.MuteSoloButton"))
				.IsChecked(ECheckBoxState::Unchecked)
				.OnCheckStateChanged_Lambda([InAssetName, bIsMute](ECheckBoxState)
				{
					if (FAudioDeviceManager* AudioDeviceManager = FAudioDeviceManager::Get())
					{
						if (bIsMute)
						{
							AudioDeviceManager->GetDebugger().ToggleMuteSubmix(InAssetName);
						}
						else
						{
							AudioDeviceManager->GetDebugger().ToggleSoloSubmixChain(InAssetName);
						}
					}
				})
				[
					SNew(SImage)
					.Image(FSlateStyle::Get().CreateIcon(bIsMute ? "AudioInsights.Icon.SoundDashboard.Mute" : "AudioInsights.Icon.SoundDashboard.Solo").GetIcon())
					.ToolTipText(bIsMute ? MuteTooltip : SoloTooltip)
					.ColorAndOpacity_Lambda([InAssetName, AssetString, bIsMute]()
					{
						FAudioDeviceManager* AudioDeviceManager = FAudioDeviceManager::Get();
						if (AudioDeviceManager == nullptr)
						{
							return FSlateColor(FStyleColors::White25);
						}

						const ::Audio::FAudioDebugger& Debugger = AudioDeviceManager->GetDebugger();

						bool bIsSoloed = false;
						bool bIsMuted  = false;
						FString Reason;
						Debugger.QuerySoloMuteSubmix(AssetString, bIsSoloed, bIsMuted, Reason);

						if (bIsMute)
						{
							if (!Debugger.IsSubmixExplicitlyMuted(InAssetName))
							{
								return FSlateColor(FStyleColors::White25);
							}

							return FSlateColor(bIsSoloed
								? FStyleColors::AccentBlue.GetSpecifiedColor().CopyWithNewOpacity(0.25f)
								: FSlateColor(FStyleColors::AccentBlue));
						}

						if (!bIsSoloed)
						{
							return FSlateColor(FStyleColors::White25);
						}

						return Debugger.IsSubmixExplicitlySoloed(InAssetName)
							? FSlateColor(FStyleColors::AccentYellow)
							: FSlateColor(FStyleColors::AccentYellow.GetSpecifiedColor().CopyWithNewOpacity(0.6f));
					})
				];
		}
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG
	}

	void SAudioMeterView::Construct(const SAudioMeterView::FArguments& InArgs, const TSharedRef<FAudioMeterInfo>& InAudioMeterInfo)
	{
		using namespace SAudioMeterViewPrivate;

		NameText = InArgs._NameText;

#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
		AssetName = InArgs._AssetName;
#endif

		ChildSlot
		[
			SAssignNew(AudioMeterContainer, SBox)
			.WidthOverride(ComputeAudioMeterContainerWidth(InAudioMeterInfo->NumChannels))
			.ToolTipText_Lambda([this]()
			{
				return NameText;
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				[
					SNew(SVerticalBox)
					.Clipping(EWidgetClipping::ClipToBounds)
					// Height padding
					+ SVerticalBox::Slot()
					.FillHeight(0.05)
					[
						SNew(SBox)
					]
					// Audio Meter container
					+ SVerticalBox::Slot()
					.FillHeight(1.0)
					[
						// Audio Meter
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Fill)
						[
							SAssignNew(AudioMeterWidget, SAudioMeterWidget)
							.Orientation(EOrientation::Orient_Vertical)
							.BackgroundColor(FLinearColor::Transparent)
							.MeterBackgroundColor(FAudioMeterDefaultColorWidgetStyle::GetDefault().MeterBackgroundColor)
							.MeterValueColor(FAudioMeterDefaultColorWidgetStyle::GetDefault().MeterValueColor)
							.MeterPeakColor(FLinearColor::Transparent)
							.MeterClippingColor(FAudioMeterDefaultColorWidgetStyle::GetDefault().MeterClippingColor)
							.MeterScaleColor(FAudioMeterDefaultColorWidgetStyle::GetDefault().MeterScaleColor)
							.MeterScaleLabelColor(FAudioMeterDefaultColorWidgetStyle::GetDefault().MeterScaleLabelColor)
							.MeterChannelInfo(CreateMeterChannelInfoAttribute(InAudioMeterInfo))
						]
					]
					// Height padding
					+ SVerticalBox::Slot()
					.FillHeight(0.025)
					[
						SNew(SBox)
					]
					// Audio meter name label
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SAssignNew(NameBox, SBox)
						.MaxDesiredWidth(ComputeNameMaxWidth(InAudioMeterInfo->NumChannels))
						[
							SNew(STextBlock)
							.Text_Lambda([this]()
							{
								return NameText;
							})
							.Justification(ETextJustify::Left)
							.ColorAndOpacity(InArgs._NameTextColor)
							.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						]
					]
#if WITH_EDITOR && ENABLE_AUDIO_DEBUG
					// Mute/Solo buttons
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(0.0f, 2.0f, 0.0f, 0.0f)
					[
						SNew(SHorizontalBox)
						.Visibility_Lambda([this]()
						{
							return AssetName != NAME_None ? EVisibility::Visible : EVisibility::Collapsed;
						})
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(2.0f, 0.0f)
						[
							CreateMuteSoloButton(EMuteSoloMode::Mute, AssetName)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(2.0f, 0.0f)
						[
							CreateMuteSoloButton(EMuteSoloMode::Solo, AssetName)
						]
					]
#endif // WITH_EDITOR && ENABLE_AUDIO_DEBUG
					// Height padding
					+ SVerticalBox::Slot()
					.FillHeight(0.025)
					[
						SNew(SBox)
					]
				]
			]
		];
	}

	void SAudioMeterView::SetAudioMeterChannelInfo(const TSharedRef<FAudioMeterInfo>& InAudioMeterInfo)
	{
		using namespace SAudioMeterViewPrivate;

		AudioMeterWidget->SetMeterChannelInfo(CreateMeterChannelInfoAttribute(InAudioMeterInfo));

		// NumChannels is often 0 at construction and only becomes known once audio flows, so keep the column width in sync here.
		const int32 NumChannels = InAudioMeterInfo->NumChannels;

		if (AudioMeterContainer.IsValid())
		{
			AudioMeterContainer->SetWidthOverride(ComputeAudioMeterContainerWidth(NumChannels));
		}

		if (NameBox.IsValid())
		{
			NameBox->SetMaxDesiredWidth(ComputeNameMaxWidth(NumChannels));
		}
	}

	void SAudioMeterView::SetName(const FText& InName)
	{
		NameText = InName;
	}
} // namespace UE::Audio::Insights

#undef LOCTEXT_NAMESPACE
