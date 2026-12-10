// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanUnappliedEditsExitPrompt.h"

#include "Dialog/SCustomDialog.h"
#include "Editor.h"
#include "MetaHumanCollection.h"
#include "MetaHumanCollectionEditingSubsystem.h"
#include "MetaHumanCollectionEditingSession.h"
#include "MetaHumanEditingSessionBase.h"
#include "MetaHumanInstance.h"
#include "MetaHumanInstanceEditingSession.h"
#include "Styling/StyleColors.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MetaHumanUnappliedEditsExitPrompt"

namespace UE::MetaHuman::Private
{
	/** An asset whose editing session holds unapplied edits. Exactly one of the two sessions is set. */
	struct FPendingAsset
	{
		TWeakObjectPtr<UObject> Asset;
		TWeakObjectPtr<UMetaHumanCollectionEditingSession> CollectionSession;
		TWeakObjectPtr<UMetaHumanInstanceEditingSession> InstanceSession;
	};

	TArray<FPendingAsset> CollectPendingAssets(const UMetaHumanCollectionEditingSubsystem& Subsystem)
	{
		TArray<FPendingAsset> PendingAssets;
		for (UMetaHumanCollectionEditingSession* Session : Subsystem.GetActiveCollectionSessions())
		{
			if (Session->HasUnappliedEdits() && Session->GetSourceCollection())
			{
				PendingAssets.Add({ Session->GetSourceCollection(), Session, nullptr });
			}
		}
		for (UMetaHumanInstanceEditingSession* Session : Subsystem.GetActiveInstanceSessions())
		{
			if (Session->HasUnappliedEdits() && Session->GetSourceInstance())
			{
				PendingAssets.Add({ Session->GetSourceInstance(), nullptr, Session });
			}
		}

		PendingAssets.Sort([](const FPendingAsset& A, const FPendingAsset& B)
		{
			return A.Asset->GetPathName() < B.Asset->GetPathName();
		});
		return PendingAssets;
	}

	TValueOrError<void, FText> ApplyPendingAsset(const FPendingAsset& PendingAsset)
	{
		if (UMetaHumanCollectionEditingSession* CollectionSession = PendingAsset.CollectionSession.Get())
		{
			return CollectionSession->TryApplyChanges();
		}
		if (UMetaHumanInstanceEditingSession* InstanceSession = PendingAsset.InstanceSession.Get())
		{
			return InstanceSession->TryApplyChanges();
		}
		return MakeValue();
	}

	TValueOrError<void, FText> DiscardPendingAsset(const FPendingAsset& PendingAsset)
	{
		if (UMetaHumanCollectionEditingSession* CollectionSession = PendingAsset.CollectionSession.Get())
		{
			return CollectionSession->TryDiscardChanges();
		}
		if (UMetaHumanInstanceEditingSession* InstanceSession = PendingAsset.InstanceSession.Get())
		{
			return InstanceSession->TryDiscardChanges();
		}
		return MakeValue();
	}

	TSharedRef<SWidget> MakePendingAssetRow(const FPendingAsset& PendingAsset, bool& bSelected, const FText* Error)
	{
		const FText Kind = PendingAsset.CollectionSession.IsValid()
			? LOCTEXT("CollectionKind", "Collection")
			: LOCTEXT("InstanceKind", "Instance");

		const UMetaHumanEditingSessionBase* Session = PendingAsset.CollectionSession.IsValid()
			? static_cast<const UMetaHumanEditingSessionBase*>(PendingAsset.CollectionSession.Get())
			: PendingAsset.InstanceSession.Get();
		TArray<FString> ScriptClients = Session ? Session->GetActiveScriptClientsWithChanges() : TArray<FString>();
		if (Session)
		{
			ScriptClients.Append(Session->GetDepartedScriptClientsWithChanges());
		}
		const FText ScriptClientsText = ScriptClients.IsEmpty()
			? FText::GetEmpty()
			: FText::Format(LOCTEXT("ScriptClientsFmt", "includes edits by {0}"), FText::FromString(FString::Join(ScriptClients, TEXT(", "))));

		TSharedRef<SVerticalBox> Row = SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([&bSelected]()
				{
					return bSelected ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([&bSelected](ECheckBoxState NewState)
				{
					bSelected = NewState == ECheckBoxState::Checked;
				})
				.ToolTipText(FText::FromString(PendingAsset.Asset->GetPathName()))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(STextBlock)
						.Text(FText::FromString(PendingAsset.Asset->GetName()))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(8.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(Kind)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(8.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(ScriptClientsText)
						.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					]
				]
			];

		if (Error)
		{
			Row->AddSlot()
				.AutoHeight()
				.Padding(24.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text(*Error)
					.ColorAndOpacity(FStyleColors::Error)
					.AutoWrapText(true)
				];
		}
		return Row;
	}
}

bool UE::MetaHuman::PromptForUnappliedEditsBeforeEditorExit()
{
	using namespace UE::MetaHuman::Private;

	UMetaHumanCollectionEditingSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMetaHumanCollectionEditingSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return true;
	}

	// Errors from the last Apply or Discard, shown against the assets that are still listed when the dialog reopens.
	TMap<TWeakObjectPtr<UObject>, FText> Errors;

	while (true)
	{
		const TArray<FPendingAsset> PendingAssets = CollectPendingAssets(*Subsystem);
		if (PendingAssets.IsEmpty())
		{
			return true;
		}

		TArray<bool> Selection;
		Selection.Init(true, PendingAssets.Num());
		const auto HasSelection = [&Selection]()
		{
			return Selection.Contains(true);
		};

		TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
		for (int32 Index = 0; Index < PendingAssets.Num(); ++Index)
		{
			Rows->AddSlot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					MakePendingAssetRow(PendingAssets[Index], Selection[Index], Errors.Find(PendingAssets[Index].Asset))
				];
		}

		enum EButton : int32
		{
			ApplySelected,
			ReviewSelected,
			DiscardAllAndQuit,
			Cancel
		};

		TSharedRef<SCustomDialog> Dialog = SNew(SCustomDialog)
			.Title(LOCTEXT("Title", "Unapplied MetaHuman Edits"))
			.Content()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 8.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Message",
						"These assets have edits that haven't been applied. Quitting the editor will discard them.\n\n"
						"Applied assets can then be saved in the save prompt that follows."))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					Rows
				]
			]
			.Buttons({
				SCustomDialog::FButton(LOCTEXT("ApplySelected", "Apply Selected"))
					.SetIsEnabled(TAttribute<bool>::CreateLambda(HasSelection))
					.SetPrimary(true)
					.SetFocus(),
				SCustomDialog::FButton(LOCTEXT("ReviewSelected", "Review Selected"))
					.SetIsEnabled(TAttribute<bool>::CreateLambda(HasSelection))
					.SetToolTipText(LOCTEXT("ReviewSelectedTooltip", "Open the selected assets in their editors and cancel quitting.")),
				SCustomDialog::FButton(LOCTEXT("DiscardAllAndQuit", "Discard All and Quit")),
				SCustomDialog::FButton(LOCTEXT("Cancel", "Cancel"))
					.SetButtonRole(SCustomDialog::EButtonRole::Cancel)
			});

		const int32 Pressed = Dialog->ShowModal();
		if (Pressed == ApplySelected)
		{
			for (int32 Index = 0; Index < PendingAssets.Num(); ++Index)
			{
				if (!Selection[Index])
				{
					continue;
				}

				const TValueOrError<void, FText> Result = ApplyPendingAsset(PendingAssets[Index]);
				if (Result.HasError())
				{
					Errors.Add(PendingAssets[Index].Asset, Result.GetError());
				}
				else
				{
					Errors.Remove(PendingAssets[Index].Asset);
				}
			}
			// Reopen with whatever is still unapplied; quitting continues once nothing is left.
		}
		else if (Pressed == ReviewSelected)
		{
			TArray<UObject*> AssetsToOpen;
			for (int32 Index = 0; Index < PendingAssets.Num(); ++Index)
			{
				if (Selection[Index] && PendingAssets[Index].Asset.IsValid())
				{
					AssetsToOpen.Add(PendingAssets[Index].Asset.Get());
				}
			}
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAssets(AssetsToOpen);
			return false;
		}
		else if (Pressed == DiscardAllAndQuit)
		{
			bool bDiscardedAll = true;
			for (const FPendingAsset& PendingAsset : PendingAssets)
			{
				const TValueOrError<void, FText> Result = DiscardPendingAsset(PendingAsset);
				if (Result.HasError())
				{
					Errors.Add(PendingAsset.Asset, Result.GetError());
					bDiscardedAll = false;
				}
			}
			if (bDiscardedAll)
			{
				return true;
			}
		}
		else
		{
			return false;
		}
	}
}

#undef LOCTEXT_NAMESPACE
