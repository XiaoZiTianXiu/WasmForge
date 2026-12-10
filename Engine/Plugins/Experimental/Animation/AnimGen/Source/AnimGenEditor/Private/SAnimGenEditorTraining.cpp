// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAnimGenEditorTraining.h"
#include "AnimGenTraining.h"

#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AnimGenEditorTraining"

namespace UE::AnimGen::Editor
{
	void STraining::Construct(const FArguments& InArgs, UAnimGenTrainer* InTrainer)
	{
		Trainer = InTrainer;

		TSharedRef<SVerticalBox> VerticalBox = SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.Padding(10.0f, 10.0f)
			.MaxHeight(30.0f)
			[
				SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.HAlign(HAlign_Left)
					.VAlign(VAlign_Center)
					.Padding(10.0f, 0.0f)
					.AutoWidth()
					[
						SNew(SButton)
							.Text(LOCTEXT("Train", "Train"))
							.IsEnabled_Lambda([this]() { return Trainer.IsValid() ? !Trainer->IsTraining() : false;  })
							.OnClicked_Lambda([this]() { if (Trainer.IsValid()) { Trainer->StartTraining(); return FReply::Handled(); } return FReply::Unhandled(); })
					]
					+ SHorizontalBox::Slot()
					.HAlign(HAlign_Left)
					.VAlign(VAlign_Center)
					.Padding(10.0f, 0.0f)
					.AutoWidth()
					[
						SNew(SButton)
							.Text(LOCTEXT("Cancel", "Cancel"))
							.IsEnabled_Lambda([this]() { return Trainer.IsValid() ? Trainer->IsTraining() : false;  })
							.OnClicked_Lambda([this]() { if (Trainer.IsValid()) { Trainer->StopTraining(); return FReply::Handled(); } return FReply::Unhandled(); })
					]

			];

		const int32 ProgressBarNum = Trainer.IsValid() ? Trainer->GetTrainingProcessNum() : 0;

		for (int32 ProgressBarIdx = 0; ProgressBarIdx < ProgressBarNum; ProgressBarIdx++)
		{
			VerticalBox->AddSlot()
				.Padding(10.0f, 10.0f)
				.MaxHeight(20.0f)
				[
					SNew(SProgressBar)
						.Percent_Lambda([this, ProgressBarIdx]()
							{
								if (Trainer.IsValid())
								{
									const int32 Iteration = Trainer->GetIteration(ProgressBarIdx);
									const int32 MaxIteration = Trainer->GetMaxIterations(ProgressBarIdx);
									return MaxIteration > 1 ? TOptional<float>((float)Iteration / (MaxIteration - 1)) : TOptional<float>(0.0f);
								}

								return TOptional<float>(0.0f);
							})
				];

			VerticalBox->AddSlot()
				.Padding(10.0f, 10.0f)
				.MaxHeight(30.0f)
				[
					SNew(STextBlock).Text_Lambda([this, ProgressBarIdx]()
						{
							if (Trainer.IsValid())
							{
								const UAnimGenTrainer* Model = Trainer.Get();

								const FText Name = Model->GetTrainingProcessName(ProgressBarIdx);
								const FText ErrorMessage = Model->GetErrorMessage();

								if (!ErrorMessage.IsEmpty()) { return ErrorMessage; }

								switch (Model->GetTrainingStatus(ProgressBarIdx))
								{
								case EAnimGenTrainingStatus::NotStarted: return FText::Format(LOCTEXT("NotStartedStatus", "Status: {0} not started."), Name);
								case EAnimGenTrainingStatus::Preparing: return FText::Format(LOCTEXT("PreparingStatus", "Status: {0} waiting..."), Name);
								case EAnimGenTrainingStatus::Training:
								{
									FTimespan RemainingTime;

									FText TimeRemainingText;
									if (Model->GetEstimatedTimeRemaining(RemainingTime, ProgressBarIdx))
									{
										FNumberFormattingOptions DigitsFormatOptions;
										DigitsFormatOptions.SetMinimumIntegralDigits(2);
										DigitsFormatOptions.SetMaximumIntegralDigits(2);

										TimeRemainingText = FText::Format(
											LOCTEXT("RemainingTime", ", time remaining {0}:{1}:{2}"),
											FText::AsNumber(RemainingTime.GetDays() * 24 + RemainingTime.GetHours(), &DigitsFormatOptions),
											FText::AsNumber(RemainingTime.GetMinutes(), &DigitsFormatOptions),
											FText::AsNumber(RemainingTime.GetSeconds(), &DigitsFormatOptions));
									}

									FNumberFormattingOptions LossFormatOptions;
									LossFormatOptions.SetMinimumFractionalDigits(5);
									LossFormatOptions.SetMaximumFractionalDigits(5);

									FNumberFormattingOptions IterationFormatOptions;
									IterationFormatOptions.SetMinimumIntegralDigits(7);
									IterationFormatOptions.SetUseGrouping(false);

									return FText::Format(LOCTEXT("TrainingStatus", "Status: {0} iteration {1} of {2}, loss {3}{4}"),
										Name,
										FText::AsNumber(Model->GetIteration(ProgressBarIdx), &IterationFormatOptions),
										FText::AsNumber(Model->GetMaxIterations(ProgressBarIdx), &IterationFormatOptions),
										FText::AsNumber(Model->GetTrainingLoss(ProgressBarIdx), &LossFormatOptions),
										TimeRemainingText);
								}
								case EAnimGenTrainingStatus::Done: return FText::Format(LOCTEXT("DoneStatus", "Status: {0} complete."), Name);
								default: return LOCTEXT("ErrorStatus", "Error");
								}
							}
							else
							{
								return FText();
							}
						})
				];
		}


		ChildSlot
			[
				StaticCastSharedRef<SWidget>(VerticalBox)
			];

	}
}

#undef LOCTEXT_NAMESPACE