// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SLoreSourceControlBranchExplorer.h"
#include "LoreSourceControlBranchExplorer.h"
#include "LoreSourceControlBranchExplorerHooks.h"
#include "LoreSourceControlModuleMenuBuilder.h"
#include "LoreSourceControlWeb.h"
#include "SLoreSourceControlBranchExplorerRevisionHistory.h"
#include "SLoreSourceControlBranchExplorerRevisionDetails.h"
#include "SLoreSourceControlBranchExplorerSidebar.h"
#include "SWebBrowser.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Navigation/SBreadcrumbTrail.h"
#include "Widgets/Notifications/SErrorText.h"
#include "Dialog/SCustomDialog.h"
#include "Fonts/UnicodeBlockRange.h"
#include "Internationalization/Regex.h"
#include "Styling/StyleColors.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "WebBrowserModule.h"
#include "Misc/CommandLine.h"
#include "Framework/Application/SlateApplication.h"
#include "IWebBrowserWindow.h"

DEFINE_LOG_CATEGORY_STATIC(LogLoreBranchExplorerWindow, Log, All);

#define LOCTEXT_NAMESPACE "SLoreSourceControlBranchExplorer"

namespace BranchExplorerUtil
{

static const FName BranchesColId = "Branches";

/** Bounds of the branch tree panel, the minimum wins when the splitter is too narrow to honour both */
static constexpr float BranchTreeMinWidth = 225.f;
static constexpr float BranchTreeMaxWidthRatio = 1.f / 3.f;

/** Bounds of the revision details panel, the minimum wins when the splitter is too narrow to honour both */
static constexpr float RevisionDetailsMinWidth = 250.f;
static constexpr float RevisionDetailsMaxWidthRatio = 1.f / 2.f;

/** Unicode blocks the editor's font stack has real coverage for, beyond printable ASCII. */
static const EUnicodeBlockRange RenderableBranchNameBlocks[] =
{
	EUnicodeBlockRange::Latin1Supplement,
	EUnicodeBlockRange::LatinExtendedA,
	EUnicodeBlockRange::LatinExtendedB,
	EUnicodeBlockRange::LatinExtendedAdditional,
	EUnicodeBlockRange::GreekAndCoptic,
	EUnicodeBlockRange::Cyrillic,
	EUnicodeBlockRange::CyrillicSupplementary,
	EUnicodeBlockRange::Hiragana,
	EUnicodeBlockRange::Katakana,
	EUnicodeBlockRange::CJKUnifiedIdeographs,
	EUnicodeBlockRange::CJKUnifiedIdeographsExtensionA,
	EUnicodeBlockRange::HangulJamo,
	EUnicodeBlockRange::HangulCompatibilityJamo,
	EUnicodeBlockRange::HangulSyllables,
};

/** Returns whether every character is one the editor can actually draw. */
static bool IsRenderableBranchName(const FString& InString)
{
	for (const TCHAR Char : InString)
	{
		const int32 CharCode = Char;
		if (CharCode >= 0x20 && CharCode <= 0x7E)
		{
			continue;
		}

		bool bIsRenderable = false;
		for (const EUnicodeBlockRange Block : RenderableBranchNameBlocks)
		{
			if (FUnicodeBlockRange::GetUnicodeBlockRange(Block).GetRange().Contains(CharCode))
			{
				bIsRenderable = true;
				break;
			}
		}

		if (!bIsRenderable)
		{
			return false;
		}
	}

	return true;
}

/** Helper to determine the initial URL */
static FString GetInitialURL()
{
#if !UE_BUILD_SHIPPING
	FString InitialURL;
	if (FParse::Value(FCommandLine::Get(), TEXT("-BranchExplorerURL="), InitialURL))
	{
		return InitialURL;
	}
#endif

	return TEXT("lorefs://localhost/index.html");
}

} // namespace BranchExplorerUtil

/** Extra data for the branch crumb; nothing required yet */
struct FBranchCrumb
{
};

enum class EBranchNameValidity
{
	Valid, // The branch name may be used
	Empty, // The branch name is empty
	TooLong, // The branch name is too long
	Invalid // The branch name is using invalid characters
};

/** CreateBranchDialog */
class FLoreBranchExplorerCreateBranchDialog : public TSharedFromThis<FLoreBranchExplorerCreateBranchDialog>
{
public:
	void Initialize(TSharedPtr<ILoreSourceControlBranchExplorerController> InController)
	{
		Controller = InController;
		RepositoryRoots = Controller->GetRepositoryRoots();
		RepositoryRootAutoSelect = Controller->GetRepositoryRoot();

		const FText TextTitle = LOCTEXT("CreateBranch_Title", "Create Branch");
		const FText TextConfirm = LOCTEXT("CreateBranch_Confirm", "Create Branch");
		const FText TextCancel = LOCTEXT("CreateBranch_Cancel", "Cancel");

		// Create and config buttons
		TArray<SCustomDialog::FButton> DialogButtons = TArray<SCustomDialog::FButton>();
		DialogButtons.EmplaceAt(ConfirmButtonIndex,
			SCustomDialog::FButton(TextConfirm, FSimpleDelegate(), SCustomDialog::EButtonRole::Confirm)
			.SetPrimary(true)
			.SetIsEnabled(TAttribute<bool>::CreateSP(this, &FLoreBranchExplorerCreateBranchDialog::IsFormValid)));
		DialogButtons.EmplaceAt(CancelButtonIndex,
			SCustomDialog::FButton(TextCancel, FSimpleDelegate(), SCustomDialog::EButtonRole::Cancel));

		SAssignNew(Dialog, SCustomDialog)
		.Title(TextTitle)
		.Buttons(DialogButtons)
		.GetWidgetToFocusOnActivate(FGetFocusWidget::CreateSPLambda(this, [this]() { return EditBox; }))
		.Content()
		[
			SNew(SBox)
			.MinDesiredWidth(500.f)
			.MaxDesiredWidth(500.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.Padding(8.0f, 0.0f, 8.0f, 0.0f)
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("CreateBranch_Message", "Enter the name of the new branch you want to create."))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.Padding(8.0f)
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					[
						SAssignNew(EditBox, SEditableTextBox)
						.MaximumLength(MaxBranchNameLength)
						.HintText(LOCTEXT("CreateBranch_BranchName_Hint", "Branch name"))
						.OnTextChanged_Lambda([this](const FText& NewText)
							{
								NewBranchName = NewText.ToString();
								OnBranchNameChanged();
							}
						)
					]
				]
				+ SVerticalBox::Slot()
				.Padding(8.0f, 8.0f, 8.0f, 0.0f)
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("CreateBranch_OtherProjects_Heading", "Select one or more projects in which you want to create that branch."))
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.Padding(8.0f, 0.0f, 8.0f, 0.0f)
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("CreateBranch_OtherProjects_Subtitle", "Each selected project creates the branch from its current branch."))
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.Padding(8.0f)
				.AutoHeight()
				[
					SNew(SComboButton)
					.ContentPadding(FMargin(6.0f, 2.0f))
					.IsEnabled_Lambda([this]() { return RepositoryRoots.Num() == RepositoryCanCreate.Num(); })
					.OnGetMenuContent(this, &FLoreBranchExplorerCreateBranchDialog::GenerateModuleListContextMenu)
					.ButtonContent()
					[
						SNew(STextBlock)
						.Text(this, &FLoreBranchExplorerCreateBranchDialog::GetModuleListText)
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
				+ SVerticalBox::Slot()
				.Padding(FMargin(8, 8, 8, 0))
				.AutoHeight()
				[
					SNew(SBorder)
					.Padding(5)
					[
						SAssignNew(Error, SErrorText)
					]
				]
			]
		];

		ValidateBranchName();
	}

public:
	void Show()
	{
		if (Dialog->ShowModal(CancelButtonIndex) == ConfirmButtonIndex)
		{
			OnCreateBranchClicked();
			Dialog.Reset();
		}
	}

private:
	void ValidateBranchName()
	{
		EBranchNameValidity NewValidity = EBranchNameValidity::Valid;
		FText NewValidityReason;

		if (NewBranchName.IsEmpty())
		{
			NewValidity = EBranchNameValidity::Empty;
			NewValidityReason = LOCTEXT("CreateBranchButton_EmptyName", "Enter a name for the new branch.");
		}
		else if (NewBranchName.Len() > MaxBranchNameLength)
		{
			NewValidity = EBranchNameValidity::TooLong;
			NewValidityReason = LOCTEXT("CreateBranchButton_NameTooLong", "Enter a shorter name for the new branch.");
		}
		else if (!BranchExplorerUtil::IsRenderableBranchName(NewBranchName))
		{
			NewValidity = EBranchNameValidity::Invalid;
			NewValidityReason = LOCTEXT("CreateBranchButton_NameNotRenderable", "This branch name contains characters that cannot be displayed. Use letters, numbers and basic punctuation.");
		}
		else
		{
			static const FString InvalidCharacters = TEXT("\t\r\n <>,?;:\"'\\|=*&^%$#@!~`");
			if (!FName::IsValidXName(NewBranchName, InvalidCharacters, &NewValidityReason))
			{
				NewValidity = EBranchNameValidity::Invalid;
			}
		}

		Validity = NewValidity;
		ValidityReason = NewValidityReason;

		OnErrorRefresh();
	}

	bool IsFormValid() const
	{
		return Validity == EBranchNameValidity::Valid
			&& RepositoryRoots.Num() == RepositoryCanCreate.Num()
			&& RepositoryRootsSelected.Num() > 0;
	}

	void OnErrorRefresh()
	{
		Error->SetError(GetErrorText());
	}

	void OnBranchNameChanged()
	{
		++CanCreateRequestId;

		RepositoryCanCreate.Empty();
		RepositoryCanCreateReason.Empty();

		if (CanCreateDelayTimer.IsValid())
		{
			Dialog->UnRegisterActiveTimer(CanCreateDelayTimer.ToSharedRef());
			CanCreateDelayTimer.Reset();
		}
		if (CanCreateProgressTimer.IsValid())
		{
			Dialog->UnRegisterActiveTimer(CanCreateProgressTimer.ToSharedRef());
			CanCreateProgressTimer.Reset();
		}

		ValidateBranchName();
		if (Validity != EBranchNameValidity::Valid)
		{
			return;
		}

		// When the user stops typing, call CanCreateBranchWithNameAsync for each repository root.
		CanCreateDelayTimer = Dialog->RegisterActiveTimer(0.4f,
			FWidgetActiveTimerDelegate::CreateSP(this, &FLoreBranchExplorerCreateBranchDialog::OnQueryBranchValidity)
		);
	}

	EActiveTimerReturnType OnQueryBranchValidity(double InCurrentTime, float InDeltaTime)
	{
		const uint32 RequestId = CanCreateRequestId;
		for (const FString& RepositoryRoot : RepositoryRoots)
		{
			Controller->CanCreateBranchWithNameAsync(RepositoryRoot, NewBranchName, FOnCanCreateBranch::CreateSPLambda(this,
				[this, RepositoryRoot, RequestId](bool bInCanCreateBranch, const FText& InErrorMessage)
				{
					OnQueryBranchValidityCompleted(RepositoryRoot, bInCanCreateBranch, InErrorMessage, RequestId);
				})
			);
		}

		// When the requests are in flight, we need to tick the controller so source control operations progress.
		CanCreateProgressTimer = Dialog->RegisterActiveTimer(0.0f,
			FWidgetActiveTimerDelegate::CreateSP(this, &FLoreBranchExplorerCreateBranchDialog::OnQueryBranchValidityProgress)
		);

		CanCreateDelayTimer.Reset();
		return EActiveTimerReturnType::Stop;
	}

	EActiveTimerReturnType OnQueryBranchValidityProgress(double InCurrentTime, float InDeltaTime)
	{
		if (RepositoryRoots.Num() == RepositoryCanCreate.Num())
		{
			CanCreateProgressTimer.Reset();
			return EActiveTimerReturnType::Stop;
		}
		else
		{
			Controller->TickSourceControl();
			return EActiveTimerReturnType::Continue;
		}
	}

	void OnQueryBranchValidityCompleted(const FString& InRepositoryRoot, bool bInCanCreateBranch, const FText& InErrorMessage, uint32 InRequestId)
	{
		if (InRequestId != CanCreateRequestId)
		{
			return;
		}

		if (!bInCanCreateBranch)
		{
			RepositoryRootsSelected.Remove(InRepositoryRoot);
		}
		else if (InRepositoryRoot == RepositoryRootAutoSelect)
		{
			RepositoryRootsSelected.Add(InRepositoryRoot);
		}

		RepositoryCanCreate.Add(InRepositoryRoot, bInCanCreateBranch);
		RepositoryCanCreateReason.Add(InRepositoryRoot, InErrorMessage);

		OnErrorRefresh();
	}

	void OnCreateBranchClicked()
	{
		for (const FString& RepositoryRoot : RepositoryRootsSelected)
		{
			Controller->CreateBranch(RepositoryRoot, NewBranchName, Controller->GetLocalBranchId(RepositoryRoot));
		}
	}

private:
	TSharedRef<SWidget> GenerateModuleListContextMenu()
	{
		FMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection=*/false, nullptr);

		MenuBuilder.AddSearchWidget();
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("CreateBranch_OtherProjects_SectionHeader", "Projects"));
		for (const FString& RepositoryRoot : RepositoryRoots)
		{
			bool bCanCreate = false;
			if (const bool* Value = RepositoryCanCreate.Find(RepositoryRoot))
			{
				bCanCreate = *Value;
			}
			FText CanCreateReason;
			if (const FText* Value = RepositoryCanCreateReason.Find(RepositoryRoot))
			{
				CanCreateReason = *Value;
			}

			const FText ModuleName = FText::FromString(FPaths::GetCleanFilename(RepositoryRoot));
			const FText ModuleBranchName = GetModuleBranchName(RepositoryRoot);
			const FText ModuleFromBranchLabel = ModuleBranchName.IsEmpty()
				? FText::GetEmpty()
				: FText::Format(LOCTEXT("CreateBranch_OtherProjects_FromBranch", "from {0}"), ModuleBranchName);

			MenuBuilder.AddMenuEntry(
				ModuleName,
				bCanCreate ? FText::FromString(RepositoryRoot) : CanCreateReason,
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateSPLambda(this,
						[this, RepositoryRoot]()
						{
							if (RepositoryRootsSelected.Contains(RepositoryRoot))
							{
								RepositoryRootsSelected.Remove(RepositoryRoot);

								// Once deselected, no longer auto add it.
								if (RepositoryRootAutoSelect == RepositoryRoot)
								{
									RepositoryRootAutoSelect.Empty();
								}
							}
							else
							{
								RepositoryRootsSelected.Add(RepositoryRoot);
							}

							OnErrorRefresh();
						}),
					FCanExecuteAction::CreateSPLambda(this, [bCanCreate]() { return bCanCreate; }),
					FIsActionChecked::CreateSPLambda(this,
						[this, RepositoryRoot]()
						{
							return RepositoryRootsSelected.Contains(RepositoryRoot);
						})
				),
				NAME_None,
				EUserInterfaceActionType::ToggleButton,
				NAME_None,
				ModuleFromBranchLabel);
		}
		MenuBuilder.EndSection();

		return MenuBuilder.MakeWidget();
	}

	FText GetModuleBranchName(const FString& InRepositoryRoot) const
	{
		return Controller->GetBranchDisplayName(InRepositoryRoot, Controller->GetBranchId(InRepositoryRoot));
	}

	FText GetModuleListText() const
	{
		if (RepositoryRootsSelected.Num() == 0)
		{
			return LOCTEXT("CreateBranch_OtherProjects_NoneSelected", "Select projects");
		}
		if (RepositoryRootsSelected.Num() == 1)
		{
			return FText::FromString(FPaths::GetCleanFilename(*RepositoryRootsSelected.FindArbitraryElement()));
		}

		FFormatNamedArguments Args;
		Args.Add(TEXT("Count"), RepositoryRootsSelected.Num());
		return FText::Format(LOCTEXT("CreateBranch_OtherProjects_SelectedCount", "{Count} {Count}|plural(one=project,other=projects) selected"), Args);
	}

	FText GetErrorText() const
	{
		if (Validity != EBranchNameValidity::Valid)
		{
			return ValidityReason;
		}

		if (RepositoryRoots.Num() != RepositoryCanCreate.Num())
		{
			return FText::GetEmpty();
		}

		if (RepositoryRootsSelected.Num() == 0)
		{
			return LOCTEXT("CreateBranch_NoProjectSelected", "Select at least one project to create the branch in.");
		}

		return FText::GetEmpty();
	}

private:
	TSharedPtr<ILoreSourceControlBranchExplorerController> Controller;
	TSharedPtr<SCustomDialog> Dialog;
	TSharedPtr<SErrorText> Error;
	TSharedPtr<SEditableTextBox> EditBox;

	TArray<FString> RepositoryRoots;
	TSet<FString> RepositoryRootsSelected;

	TMap<FString, bool> RepositoryCanCreate;
	TMap<FString, FText> RepositoryCanCreateReason;

	TSharedPtr<FActiveTimerHandle> CanCreateDelayTimer;
	TSharedPtr<FActiveTimerHandle> CanCreateProgressTimer;
	uint32 CanCreateRequestId = 0;

	FString RepositoryRootAutoSelect;
	FString NewBranchName;

	EBranchNameValidity Validity = EBranchNameValidity::Valid;
	FText ValidityReason;

private:
	const int32 ConfirmButtonIndex = 0;
	const int32 CancelButtonIndex = 1;
	const int32 MaxBranchNameLength = 64;
};

/** MergeBranchDialog */
class FLoreBranchExplorerMergeBranchDialog : public TSharedFromThis<FLoreBranchExplorerMergeBranchDialog>
{
public:
	void Initialize(TSharedPtr<ILoreSourceControlBranchExplorerController> InController, TSharedPtr<FLoreBranchExplorerBranchData> InLocalBranch)
	{
		Controller = InController;
		LocalBranch = InLocalBranch;

		BuildSourceBranchLists();

		// Allow only our current branch as merge target
		AvailableTargetBranches = { LocalBranch };

		// Set parent branch as the default selected target
		SelectedSourceBranch = Controller->GetBranchData(LocalBranch->ParentId);

		// Create and config buttons
		TArray<SCustomDialog::FButton> DialogButtons = TArray<SCustomDialog::FButton>();
		DialogButtons.EmplaceAt(ConfirmButtonIndex,
			SCustomDialog::FButton(LOCTEXT("MergeBranch_Confirm", "Merge"), FSimpleDelegate(), SCustomDialog::EButtonRole::Confirm)
			.SetPrimary(true)
			.SetIsEnabled(TAttribute<bool>::CreateSP(this, &FLoreBranchExplorerMergeBranchDialog::IsFormValid)));
		DialogButtons.EmplaceAt(CancelButtonIndex,
			SCustomDialog::FButton(LOCTEXT("MergeBranch_Cancel", "Cancel"), FSimpleDelegate(), SCustomDialog::EButtonRole::Cancel));

		const FText TextTitle = LOCTEXT("MergeBranch_Title", "Merge Branch From");
		const FText TextMessage = FText::Format(LOCTEXT("MergeBranch_Message", "Select the branch to merge into '{0}'.\n\nMerged changes will land on a personal backup first, so you can test them before checking them into the destination branch."), FText::FromString(LocalBranch->Name));

		SAssignNew(Dialog, SCustomDialog)
		.Title(TextTitle)
		.Buttons(DialogButtons)
		.Content()
		[
			SNew(SBox)
			.MinDesiredWidth(500.f)
			.MaxDesiredWidth(500.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.Padding(8.0f)
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text(TextMessage)
					.AutoWrapText(true)
				]
				+ SVerticalBox::Slot()
				.Padding(8.0f, 8.0f, 8.0f, 5.0f)
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("MergeBranch_FromLabel", "Merge from:"))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(2.0f)
					[
						SNew(SComboButton)
						.ButtonContent()
						[
							SNew(STextBlock)
							.Text_Lambda([this]()
								{
									const FString Name = SelectedSourceBranch.IsValid() ? SelectedSourceBranch->Name : "";
									return FText::FromString(Name);
								}
							)
						]
						.MenuContent()
						[
							GenerateDropdownMenu().ToSharedRef()
						]
					]
				]
				+ SVerticalBox::Slot()
				.Padding(8.0f, 0.0f, 8.0f, 8.0f)
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("MergeBranch_ToLabel", "To:"))
					]
					+ SHorizontalBox::Slot()
					.FillWidth(2.0f)
					[
						SNew(SComboBox<TSharedPtr<FLoreBranchExplorerBranchData>>)
						.IsEnabled(false)
						.OptionsSource(&AvailableTargetBranches)
						.OnGenerateWidget_Lambda([](TSharedPtr<FLoreBranchExplorerBranchData> BranchData)
							{
								return SNew(STextBlock).Text(FText::FromString(*BranchData->Name));
							}
						)
						[
							SNew(STextBlock)
							.Text(FText::FromString(LocalBranch->Name))
						]
					]
				]
				+ SVerticalBox::Slot()
				.Padding(8.0f, 8.0f, 8.0f, 8.0f)
				.AutoHeight()
				[
					SNew(SCheckBox)
					.IsChecked_Lambda([this]()
						{
							return (bArchiveSourceAfterMerge && CanArchiveSelectedSource())
								? ECheckBoxState::Checked
								: ECheckBoxState::Unchecked;
						})
					.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
						{
							bArchiveSourceAfterMerge = (NewState == ECheckBoxState::Checked);
						})
					.IsEnabled_Lambda([this]() { return CanArchiveSelectedSource(); })
					.ToolTipText_Lambda([this]()
						{
							FText Reason;
							if (!CanArchiveSelectedSource(&Reason))
							{
								return Reason;
							}
							return FText::Format(
								LOCTEXT("MergeBranch_ArchiveSource_Tooltip", "Archive '{0}' once the merge completes."),
								FText::FromString(SelectedSourceBranch->Name));
						})
					[
						SNew(STextBlock)
						.Text(LOCTEXT("MergeBranch_ArchiveSource", "Archive source branch after merge"))
						.ColorAndOpacity(FStyleColors::Foreground)
					]
				]
			]
		];
	}

public:
	void Show()
	{
		if (Dialog->ShowModal(CancelButtonIndex) == ConfirmButtonIndex)
		{
			OnMergeBranchClicked();
			Dialog.Reset();
		}
	}

private:
	bool IsFormValid() const
	{
		return SelectedSourceBranch.IsValid();
	}

	void OnMergeBranchClicked()
	{
		if (SelectedSourceBranch.IsValid())
		{
			const bool bArchiveSource = bArchiveSourceAfterMerge && CanArchiveSelectedSource();
			Controller->MergeBranch(SelectedSourceBranch.ToSharedRef(), bArchiveSource);
		}
	}

	void OnTargetBranchSelected(TSharedPtr<FLoreBranchExplorerBranchData> SelectedBranch)
	{
		SelectedSourceBranch = SelectedBranch;
	}

	bool CanArchiveSelectedSource(FText* OutReason = nullptr) const
	{
		return SelectedSourceBranch.IsValid()
			&& Controller->CanArchiveBranch(SelectedSourceBranch.ToSharedRef(), OutReason);
	}

	void BuildSourceBranchLists()
	{
		ChildSourceBranches.Empty();
		OtherSourceBranches.Empty();

		const TArray<TSharedPtr<FLoreBranchExplorerBranchData>>& BranchList = Controller->GetBranches();
		for (const TSharedPtr<FLoreBranchExplorerBranchData>& Branch : BranchList)
		{
			// Exclude parent branch too, as it will have its own section in the dropdown
			if (!Branch.IsValid() || Branch->Id == LocalBranch->Id || Branch->Id == LocalBranch->ParentId)
			{
				continue;
			}

			const bool bIsPersonalBranch = Branch->IsPersonal();
			const bool bIsArchivedBranch = Branch->bDeletedRemote;
			if (bIsPersonalBranch || bIsArchivedBranch)
			{
				continue;
			}

			if (Branch->HasParent(LocalBranch->Id))
			{
				ChildSourceBranches.Add(Branch);
			}
			else
			{
				OtherSourceBranches.Add(Branch);
			}
		}
		Algo::SortBy(ChildSourceBranches, [](const TSharedPtr<FLoreBranchExplorerBranchData>& Branch) { return Branch->Name; });
		Algo::SortBy(OtherSourceBranches, [](const TSharedPtr<FLoreBranchExplorerBranchData>& Branch) { return Branch->Name; });
	}

	TSharedPtr<SWidget> GenerateDropdownMenu()
	{
		FMenuBuilder MenuBuilder(true, nullptr);

		MenuBuilder.BeginSection(NAME_None, LOCTEXT("MergeBranch_DropdownParentHeader", "Parent"));
		TSharedPtr<FLoreBranchExplorerBranchData> Parent = Controller->GetBranchData(LocalBranch->ParentId);
		if (Parent.IsValid())
		{
			MenuBuilder.AddMenuEntry(
				FText::FromString(Parent->Name),
				FText(),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateSPLambda(this, [this, Parent]() { OnTargetBranchSelected(Parent); }))
			);
		}
		MenuBuilder.EndSection();

		if (ChildSourceBranches.Num() > 0)
		{
			MenuBuilder.BeginSection(NAME_None, LOCTEXT("MergeBranch_DropdownChildrenHeader", "Children"));
			for (const TSharedPtr<FLoreBranchExplorerBranchData>& Child : ChildSourceBranches)
			{
				MenuBuilder.AddMenuEntry(
					FText::FromString(Child->Name),
					FText(),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateSPLambda(this, [this, Child]() { OnTargetBranchSelected(Child); }))
				);
			}
			MenuBuilder.EndSection();
		}

		if (OtherSourceBranches.Num() > 0)
		{
			MenuBuilder.BeginSection(NAME_None, LOCTEXT("MergeBranch_DropdownOtherHeader", "Other branches"));
			for (const TSharedPtr<FLoreBranchExplorerBranchData>& Other : OtherSourceBranches)
			{
				MenuBuilder.AddMenuEntry(
					FText::FromString(Other->Name),
					FText(),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateSPLambda(this, [this, Other]() { OnTargetBranchSelected(Other); }))
				);
			}
			MenuBuilder.EndSection();
		}

		return MenuBuilder.MakeWidget();
	}

private:
	TSharedPtr<ILoreSourceControlBranchExplorerController> Controller;
	TSharedPtr<FLoreBranchExplorerBranchData> LocalBranch;
	TArray<TSharedPtr<FLoreBranchExplorerBranchData>> ChildSourceBranches;
	TArray<TSharedPtr<FLoreBranchExplorerBranchData>> OtherSourceBranches;
	TArray<TSharedPtr<FLoreBranchExplorerBranchData>> AvailableTargetBranches;

	TSharedPtr<SCustomDialog> Dialog;

	TSharedPtr<FLoreBranchExplorerBranchData> SelectedSourceBranch;

	/** Whether to archive the selected source branch once the merge succeeds */
	bool bArchiveSourceAfterMerge = false;

private:
	const int32 ConfirmButtonIndex = 0;
	const int32 CancelButtonIndex = 1;
};

/** Widget: BranchExplorer */
class SLoreSourceControlBranchExplorerWidget
	: public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLoreSourceControlBranchExplorerWidget) {}

		SLATE_ARGUMENT(TSharedPtr<ILoreSourceControlBranchExplorerController>, Controller);
		SLATE_ARGUMENT(bool, bIsDrawer);

	SLATE_END_ARGS()

public:
	/**
	 * Constructs the Branch Explorer View.
	 *
	 * @param InArgs - Construction arguments.
	 */
	void Construct(const FArguments& InArgs)
	{
		Controller = InArgs._Controller;
		// Decide the Revision Details expanded state based on current view
		bIsRevisionDetailsExpanded = Controller->GetCurrentView() == ELoreBranchExplorerView::RevisionHistory;
		Controller->OnProviderAvailable().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlAvailable);
		Controller->OnProviderUnavailable().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlUnavailable);
		Controller->OnModuleChanged().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlModuleChanged);
		Controller->OnBranchListChanged().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchListChanged);
		Controller->OnBranchHighlighted().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchHighlighted);
		Controller->OnBranchSwitched().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchSwitched);
		Controller->OnBranchSynced().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchSynced);
		Controller->OnBranchCreated().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchCreated);
		Controller->OnBranchDeleted().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchDeleted);
		Controller->OnBranchCommitted().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchCommitted);
		Controller->OnBranchPushed().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlBranchPushed);
		Controller->OnCultureChanged().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlCultureChanged);
		Controller->OnRewoundStateChanged().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnSourceControlRewoundStateChanged);
		Controller->OnViewSwitched().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnViewSwitched);
		Controller->OnViewRevisionChanged().AddSP(this, &SLoreSourceControlBranchExplorerWidget::OnViewRevisionChanged);

		bIsDrawer = InArgs._bIsDrawer;

		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeBranchExplorerView()
			]
			+ SVerticalBox::Slot()
			.Padding(0.f)
			[
				MakeNoRevisionControlView()
			]
		];

		RefreshBranchTree();
	}

	/** Destructor */
	virtual ~SLoreSourceControlBranchExplorerWidget()
	{
		if (!IsEngineExitRequested())
		{
			DestroyWebBrowser();

			Controller->OnProviderAvailable().RemoveAll(this);
			Controller->OnProviderUnavailable().RemoveAll(this);
			Controller->OnModuleChanged().RemoveAll(this);
			Controller->OnBranchListChanged().RemoveAll(this);
			Controller->OnBranchHighlighted().RemoveAll(this);
			Controller->OnBranchSwitched().RemoveAll(this);
			Controller->OnBranchSynced().RemoveAll(this);
			Controller->OnBranchCreated().RemoveAll(this);
			Controller->OnBranchDeleted().RemoveAll(this);
			Controller->OnBranchCommitted().RemoveAll(this);
			Controller->OnBranchPushed().RemoveAll(this);
			Controller->OnCultureChanged().RemoveAll(this);
			Controller->OnRewoundStateChanged().RemoveAll(this);
			Controller->OnViewSwitched().RemoveAll(this);
			Controller->OnViewRevisionChanged().RemoveAll(this);
		}
	}

	/** SWidget overrides */
	virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		FReply Reply = SCompoundWidget::OnKeyUp(MyGeometry, InKeyEvent);

		// F will focus on current revision
		if (IsAvailableLoreSourceControl() && !IsRevisionHistoryShown() && (InKeyEvent.GetKey() == EKeys::F))
		{
			OnFocusRequested();
			Reply = FReply::Handled();
		}

		return Reply;
	}

private:
	void CreateWebBrowser()
	{
		if (!LoreSourceControlWeb::RegisterUrcFileSystemCustomScheme())
		{
			UE_LOGF(LogLoreBranchExplorerWindow, Error, "Failed to register file system scheme.");
			return;
		}

		IWebBrowserModule& WebBrowserModule = IWebBrowserModule::Get();
		if (!IWebBrowserModule::IsAvailable() || !WebBrowserModule.IsWebModuleAvailable())
		{
			UE_LOGF(LogLoreBranchExplorerWindow, Error, "WebBrowserModule is unavailable.");
			return;
		}

		TSharedPtr<IWebBrowserWindow> WebBrowserWindow = WebBrowserModule.GetSingleton()->CreateBrowserWindow(FCreateBrowserWindowSettings());
		if (!WebBrowserWindow.IsValid())
		{
			UE_LOGF(LogLoreBranchExplorerWindow, Error, "Failed to create WebBrowser window.");
			return;
		}

#if UE_BUILD_SHIPPING
		WebBrowser = SNew(SWebBrowser, WebBrowserWindow)
			.OnConsoleMessage_Raw(this, &SLoreSourceControlBranchExplorerWidget::HandleConsoleMessage)
			.ShowControls(false);
#else
		WebBrowser = SNew(SWebBrowser, WebBrowserWindow)
			.OnConsoleMessage_Raw(this, &SLoreSourceControlBranchExplorerWidget::HandleConsoleMessage)
			.OnCreateWindow_Raw(this, &SLoreSourceControlBranchExplorerWidget::HandleCreateWindow)
			.ShowControls(false);

		// Debug mode allows Ctrl+Shift+I to be used to open the DevTools.
		WebBrowserModule.GetSingleton()->SetDevToolsShortcutEnabled(true);
#endif // #if UE_BUILD_SHIPPING

		Hooks = NewObject<ULoreSourceControlBranchExplorerHooks>();
		Hooks->AddToRoot();
		WebBrowser->BindUObject("ucs", Hooks, true);
		Hooks->Controller = Controller;
		Hooks->WebBrowser = WebBrowser;
		Hooks->WebBrowser->LoadURL(BranchExplorerUtil::GetInitialURL());

		WebBrowserContainer->SetContent(WebBrowser.ToSharedRef());
	}

	void DestroyWebBrowser()
	{
		if (Hooks != nullptr)
		{
			Hooks->WebBrowser = nullptr;
			Hooks->Controller = nullptr;
		}

		if (WebBrowser.IsValid() && Hooks != nullptr)
		{
			WebBrowser->UnbindUObject("ucs", Hooks, true);
		}

		if (WebBrowser.IsValid())
		{
			WebBrowser.Reset();
		}

		if (Hooks != nullptr)
		{
			Hooks->RemoveFromRoot();
			Hooks = nullptr;
		}

		WebBrowserContainer->SetContent(SNullWidget::NullWidget);
	}

	/** Keeps the tree between its minimum width and its share of the splitter */
	float ClampBranchTreeWidth(float InWidth) const
	{
		const float SplitterWidth = Splitter.IsValid() ? Splitter->GetCachedGeometry().GetLocalSize().X : 0.f;
		const float MaxWidth = FMath::Max(SplitterWidth * BranchExplorerUtil::BranchTreeMaxWidthRatio, BranchExplorerUtil::BranchTreeMinWidth);

		return FMath::Clamp(InWidth, BranchExplorerUtil::BranchTreeMinWidth, MaxWidth);
	}

	FOptionalSize GetBranchTreeWidth() const
	{
		return FOptionalSize(ClampBranchTreeWidth(BranchTreeWidth));
	}

	void OnBranchTreeResized(float NewWidth)
	{
		BranchTreeWidth = ClampBranchTreeWidth(NewWidth);
	}

	/** Keeps the revision details between their minimum width and their share of the splitter */
	float ClampRevisionDetailsWidth(float InWidth) const
	{
		const float SplitterWidth = Splitter.IsValid() ? Splitter->GetCachedGeometry().GetLocalSize().X : 0.f;
		const float MaxWidth = FMath::Max(SplitterWidth * BranchExplorerUtil::RevisionDetailsMaxWidthRatio, BranchExplorerUtil::RevisionDetailsMinWidth);

		return FMath::Clamp(InWidth, BranchExplorerUtil::RevisionDetailsMinWidth, MaxWidth);
	}

	/** The consolidated view lets the tree and the revision details collapse behind sidebars */
	bool AreSidebarsShown() const
	{
		return Controller->IsConsolidatedView();
	}

	bool IsBranchTreeShown() const
	{
		return !AreSidebarsShown() || bIsBranchTreeExpanded;
	}

	bool IsRevisionHistoryShown() const
	{
		return Controller->IsConsolidatedView()
			&& Controller->GetCurrentView() == ELoreBranchExplorerView::RevisionHistory;
	}

	bool IsRevisionDetailsShown() const
	{
		return AreSidebarsShown() && bIsRevisionDetailsExpanded;
	}

	FReply OnRevisionDetailsSidebarClicked()
	{
		bIsRevisionDetailsExpanded = !bIsRevisionDetailsExpanded;
		if (bIsRevisionDetailsExpanded)
		{
			// Along the history its list owns the selection
			if (Controller->GetCurrentView() == ELoreBranchExplorerView::BranchGraph && Controller->GetSelectedRevisionId().IsEmpty())
			{
				const FString RepositoryRoot = Controller->GetRepositoryRoot();
				Controller->SelectRevision(Controller->GetLocalBranchId(RepositoryRoot), Controller->GetCurrentLocalRevisionId(RepositoryRoot));
			}
			RevisionDetails->RefreshDetails();
		}
		return FReply::Handled();
	}

	/** Viewport width of the tree, so short content still fills the panel instead of the scroll box shrinking it */
	FOptionalSize GetBranchTreeViewportWidth() const
	{
		if (!BranchTreeScrollBox.IsValid())
		{
			return FOptionalSize(0.f);
		}

		// The scroll box insets its content, so matching its full width would leave the scrollbar permanently active
		const FScrollBoxStyle& ScrollBoxStyle = FAppStyle::Get().GetWidgetStyle<FScrollBoxStyle>("ScrollBox");
		const float ContentInset = ScrollBoxStyle.HorizontalScrolledContentPadding.GetTotalSpaceAlong<Orient_Horizontal>();

		return FOptionalSize(FMath::Max(BranchTreeScrollBox->GetCachedGeometry().GetLocalSize().X - ContentInset, 0.f));
	}

	/** The tree cannot scroll itself here, so keyboard navigation has to move the scroll box instead */
	void OnBranchTreeSelectionChanged(TSharedPtr<FLoreBranchExplorerBranchData> InBranchData, ESelectInfo::Type InSelectInfo)
	{
		if (!InBranchData.IsValid() || !BranchTreeVerticalScrollBox.IsValid())
		{
			return;
		}

		if (const TSharedPtr<ITableRow> BranchRow = BranchTreeView->WidgetFromItem(InBranchData))
		{
			BranchTreeVerticalScrollBox->ScrollDescendantIntoView(BranchRow->AsWidget(), false);
		}
	}

	/** Widgets */
	TSharedRef<SWidget> MakeBranchTree()
	{
		TSharedRef<SScrollBar> HorizontalScrollBar = SNew(SScrollBar)
			.Orientation(Orient_Horizontal);

		TSharedRef<SScrollBar> VerticalScrollBar = SNew(SScrollBar)
			.Orientation(Orient_Vertical);

		TSharedRef<SWidget> Result = SNew(SBox)
		.Visibility_Lambda([this]() { return IsBranchTreeShown() ? EVisibility::Visible : EVisibility::Collapsed; })
		.Padding(0.0f)
		.WidthOverride(this, &SLoreSourceControlBranchExplorerWidget::GetBranchTreeWidth)
		[
			SNew(SBorder)
			.Padding(2.0f)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FStyleColors::Panel)
			[
				SNew(SGridPanel)
				.FillColumn(0, 1.f)
				.FillRow(1, 1.f)
				+ SGridPanel::Slot(0, 0)
				[
					// Kept out of the tree so it stays put while the rows scroll
					SNew(SHeaderRow)
					+ SHeaderRow::Column(BranchExplorerUtil::BranchesColId)
					.DefaultLabel(LOCTEXT("BranchList_Header", "Branches"))
				]
				+ SGridPanel::Slot(0, 1)
				[
					SAssignNew(BranchTreeScrollBox, SScrollBox)
					.Orientation(Orient_Horizontal)
					.ExternalScrollbar(HorizontalScrollBar)
					.ConsumeMouseWheel(EConsumeMouseWheel::Never)
					+ SScrollBox::Slot()
					.AutoSize()
					[
						// Scrolling the tree through this box measures every row, keeping the horizontal extent steady
						SAssignNew(BranchTreeVerticalScrollBox, SScrollBox)
						.Orientation(Orient_Vertical)
						.ExternalScrollbar(VerticalScrollBar)
						+ SScrollBox::Slot()
						.AutoSize()
						[
							SNew(SBox)
							.MinDesiredWidth(this, &SLoreSourceControlBranchExplorerWidget::GetBranchTreeViewportWidth)
							[
								SAssignNew(BranchTreeView, STreeView<TSharedPtr<FLoreBranchExplorerBranchData>>)
								.TreeItemsSource(&ParentBranchListItems)
								.OnGenerateRow(this, &SLoreSourceControlBranchExplorerWidget::GenerateBranchListRow)
								.OnGetChildren(this, &SLoreSourceControlBranchExplorerWidget::GenerateChildItems)
								.OnMouseButtonClick(this, &SLoreSourceControlBranchExplorerWidget::OnBranchTreeClick)
								.OnMouseButtonDoubleClick(this, &SLoreSourceControlBranchExplorerWidget::OnBranchTreeDoubleClick)
								.OnContextMenuOpening(this, &SLoreSourceControlBranchExplorerWidget::GenerateBranchListContextMenu)
								.OnExpansionChanged(this, &SLoreSourceControlBranchExplorerWidget::OnBranchTreeExpansionChanged)
								.OnSelectionChanged(this, &SLoreSourceControlBranchExplorerWidget::OnBranchTreeSelectionChanged)
								.SelectionMode(ESelectionMode::Single)
								.AllowInvisibleItemSelection(false)
								.ClearSelectionOnClick(false)
							]
						]
					]
				]
				+ SGridPanel::Slot(1, 1)
				[
					VerticalScrollBar
				]
				+ SGridPanel::Slot(0, 2)
				[
					HorizontalScrollBar
				]
			]
		];

		RestoreExpandedBranches();

		return Result;
	}

	TSharedRef<SWidget> MakeTopPanel()
	{
		const auto AddSeparator = [](TSharedRef<SHorizontalBox> HorizontalBox)
			{
				HorizontalBox->AddSlot()
				.AutoWidth()
				.Padding(5.0f, 0.0f)
				.VAlign(VAlign_Center)
				[
					SNew(SSeparator)
					.Thickness(1.0)
					.Orientation(EOrientation::Orient_Vertical)
				];
			};

		TSharedRef<SHorizontalBox> HorizontalBox = SNew(SHorizontalBox);
		HorizontalBox->AddSlot().AutoWidth()[MakeModuleSwitcher()];
		HorizontalBox->AddSlot()[MakeBreadcrumbs()];
		AddSeparator(HorizontalBox);
		HorizontalBox->AddSlot().AutoWidth()[MakeViewSwitcher()];
		HorizontalBox->AddSlot().FillWidth(1.f)[SNew(SSpacer)];
		HorizontalBox->AddSlot().AutoWidth()[MakeFilterDropDown()];
		AddSeparator(HorizontalBox);
		HorizontalBox->AddSlot().AutoWidth()[MakeNewBranchButton()];
		HorizontalBox->AddSlot().AutoWidth()[MakeMergeBranchButton()];
		AddSeparator(HorizontalBox);
		HorizontalBox->AddSlot().AutoWidth()[MakeRefreshViewButton()];
		AddSeparator(HorizontalBox);

		// Not included for now
		//AddSeparator(HorizontalBox);
		//HorizontalBox->AddSlot()[MakeSearchField()];
		if (bIsDrawer)
		{
			HorizontalBox->AddSlot().AutoWidth().HAlign(HAlign_Right)[MakeDockInLayoutButton()];
		}
		return HorizontalBox;
	}

	TSharedRef<SWidget> MakeModuleSwitcher()
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SComboButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.HasDownArrow(false)
				.OnGetMenuContent(this, &SLoreSourceControlBranchExplorerWidget::GenerateModuleListDropdownMenu)
				.ButtonContent()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.HAlign(HAlign_Center)
					[
						SNew(SImage)
						.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.Main"))
						.Visibility(this, &SLoreSourceControlBranchExplorerWidget::GetModuleSwitcherIconVisibility)
						.ColorAndOpacity(FStyleColors::AccentBlue)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(5, 0, 0, 0))
					[
						SNew(STextBlock)
						.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
						.Text(this, &SLoreSourceControlBranchExplorerWidget::GetModuleSwitcherText)
						.ToolTipText(this, &SLoreSourceControlBranchExplorerWidget::GetModuleSwitcherToolTip)
						.ColorAndOpacity(FStyleColors::AccentBlue)
					]
				]
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(3, 0))
				[
					SNew(SBox)
					.WidthOverride(10.f)
					.HeightOverride(10.f)
					[
						SNew(SImage)
						.Image(FCoreStyle::Get().GetBrush("BreadcrumbTrail.Delimiter"))
						.ColorAndOpacity(FSlateColor::UseForeground())
					]
				]
			];
	}

	TSharedRef<SWidget> MakeBreadcrumbs()
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.FillWidth(1.0f)
			[
				SAssignNew(BreadcrumbsWidget, SBreadcrumbTrail<FBranchCrumb>)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.DelimiterImage(FAppStyle::Get().GetBrush("Icons.ChevronRight"))
				.TextStyle(FAppStyle::Get(), "NormalText")
				.Visibility(EVisibility::HitTestInvisible)
			];
	}

	TSharedRef<SWidget> MakeViewSwitcher()
	{
		return SNew(SBox)
			.VAlign(VAlign_Center)
			.Visibility_Lambda(
				[this]()
				{
					return Controller->IsConsolidatedView() ? EVisibility::Visible : EVisibility::Collapsed;
				})
			[
				SNew(SSegmentedControl<ELoreBranchExplorerView>)
				.Value_Lambda(
					[this]()
					{
						return Controller->GetCurrentView();
					})
				.OnValueChanged_Lambda(
					[this](ELoreBranchExplorerView InView)
					{
						Controller->SwitchView(InView);
					})
				+ SSegmentedControl<ELoreBranchExplorerView>::Slot(ELoreBranchExplorerView::RevisionHistory)
				.Text(LOCTEXT("RevisionHistoryView", "Revision History"))
				+ SSegmentedControl<ELoreBranchExplorerView>::Slot(ELoreBranchExplorerView::BranchGraph)
				.Text(LOCTEXT("BranchGraphView", "Branch Graph"))
			];
	}

	void OnShowRevisionInOtherView(const FString& InBranchId, const FString& InRevisionId)
	{
		const ELoreBranchExplorerView OtherView = Controller->GetCurrentView() == ELoreBranchExplorerView::BranchGraph
			? ELoreBranchExplorerView::RevisionHistory
			: ELoreBranchExplorerView::BranchGraph;
		Controller->ShowRevisionInView(OtherView, InBranchId, InRevisionId);
	}

	TSharedRef<SWidget> MakeNewBranchButton()
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.IsEnabled_Lambda(
				[this]()
				{
					for (const FString& RepositoryRoot : Controller->GetRepositoryRoots())
					{
						if (Controller->CanCreateBranch(RepositoryRoot))
						{
							return true;
						}
					}
					return false;
				})
			.ToolTipText_Lambda(
				[this]()
				{
					FText DisabledReason;
					for (const FString& RepositoryRoot : Controller->GetRepositoryRoots())
					{
						if (Controller->CanCreateBranch(RepositoryRoot, &DisabledReason))
						{
							return LOCTEXT("NewBranchButton_Tooltip", "Create a new branch.");
						}
					}
					return DisabledReason;
					
				})
			.OnClicked(this, &SLoreSourceControlBranchExplorerWidget::OnCreateBranchClicked)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Center)
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.NewBranch"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(5, 0, 0, 0))
				[
					SNew(STextBlock)
					.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
					.Text(LOCTEXT("NewBranchButton", "New Branch"))
				]
			];
	}

	TSharedRef<SWidget> MakeMergeBranchButton()
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.OnClicked(this, &SLoreSourceControlBranchExplorerWidget::OnMergeBranchClicked)
			.IsEnabled_Lambda([this]() { return Controller->CanMergeBranch(nullptr); })
			.ToolTipText_Lambda([this]() 
				{
					FText NewTooltip;
					if (Controller->CanMergeBranch(nullptr, &NewTooltip))
					{
						NewTooltip = LOCTEXT("MergeBranchButton_Tooltip", "Merge changes from another branch into current branch.");
					}
					return NewTooltip;
				})
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Center)
				[
					SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.Merge"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(5, 0, 0, 0))
				[
					SNew(STextBlock)
					.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
					.Text(LOCTEXT("MergeBranchButton", "Merge From"))
				]
			];
	}

	TSharedRef<SWidget> MakeRefreshViewButton()
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.OnClicked(this, &SLoreSourceControlBranchExplorerWidget::OnRefreshViewClicked)
			.ToolTipText(LOCTEXT("RefreshViewButton_Tooltip", "Refresh the graph view."))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.HAlign(HAlign_Center)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.Refresh"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(FMargin(5, 0, 0, 0))
				[
					SNew(STextBlock)
					.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText"))
					.Text(LOCTEXT("RefreshViewButton", "Refresh View"))
				]
			];
	}

	TSharedRef<SWidget> MakeFilterDropDown()
	{
		return SNew(SComboButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ButtonContent()
			[
				SNew(SImage)
				.Image(FAppStyle::Get().GetBrush("Icons.filter"))
			]
			.MenuContent()
			[
				GenerateFilterMenuContent()
			];
	}

	TSharedRef<SWidget> MakeSearchField()
	{
		return SNew(SSearchBox);
	}

	TSharedRef<SWidget> MakeDockInLayoutButton()
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ToolTipText(LOCTEXT("DockButton_Tooltip", "Docks this branch explorer in the current layout."))
			.ContentPadding(FMargin(1.f, 0.f))
			.OnClicked(this, &SLoreSourceControlBranchExplorerWidget::OnDockInLayoutButtonClicked)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(SImage)
					.ColorAndOpacity(FSlateColor::UseForeground())
					.Image(FAppStyle::Get().GetBrush("Icons.Layout"))
				]
				+ SHorizontalBox::Slot()
				.VAlign(VAlign_Center)
				.Padding(4.0f, 0.0f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("DockButton", "Dock in Layout"))
					.ColorAndOpacity(FSlateColor::UseForeground())
				]
			];
	}

	TSharedRef<SWidget> MakeBranchExplorerView()
	{
		constexpr float SplitterHandleSize = 4.0f;
		constexpr float SplitterGrabSize = 8.0f;

		TSharedRef<SWidget> Result = SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlBranchExplorerWidget::GetBranchExplorerViewVisibility)
			+ SVerticalBox::Slot()
			.Padding(15.0f)
			.VAlign(VAlign_Center)
			.AutoHeight()
			[
				MakeTopPanel()
			]
			+ SVerticalBox::Slot()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SLoreSourceControlBranchExplorerSidebar)
					.Visibility_Lambda([this]() { return AreSidebarsShown() ? EVisibility::Visible : EVisibility::Collapsed; })
					.Label(LOCTEXT("BranchTreeSidebar", "Branch List"))
					.Edge(HAlign_Left)
					.IsPanelExpanded_Lambda([this]() { return bIsBranchTreeExpanded; })
					.OnClicked_Lambda([this]()
					{
						bIsBranchTreeExpanded = !bIsBranchTreeExpanded;
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				[
					SAssignNew(Splitter, SSplitter)
					.Orientation(EOrientation::Orient_Horizontal)
					.PhysicalSplitterHandleSize(SplitterHandleSize)
					.HitDetectionSplitterHandleSize(SplitterGrabSize)
					+ SSplitter::Slot()
					.SizeRule(SSplitter::ESizeRule::SizeToContent)
					.MinSize(BranchExplorerUtil::BranchTreeMinWidth)
					.Resizable(true)
					.OnSlotResized(this, &SLoreSourceControlBranchExplorerWidget::OnBranchTreeResized)
					[
						MakeBranchTree()
					]
					+ SSplitter::Slot()
					[
						// The graph stays laid out under the history, so the CEF loads and fits at its real size
						SNew(SOverlay)
						+ SOverlay::Slot()
						[
							SAssignNew(WebBrowserContainer, SBox)
							.Visibility_Lambda([this]() { return IsRevisionHistoryShown() ? EVisibility::HitTestInvisible : EVisibility::Visible; })
						]
						+ SOverlay::Slot()
						[
							SAssignNew(RevisionHistory, SLoreSourceControlBranchExplorerRevisionHistory)
							.Controller(Controller)
							.Visibility_Lambda([this]() { return IsRevisionHistoryShown() ? EVisibility::Visible : EVisibility::Collapsed; })
						]
					]
					+ SSplitter::Slot()
					.SizeRule(SSplitter::ESizeRule::SizeToContent)
					.MinSize(BranchExplorerUtil::RevisionDetailsMinWidth)
					.Resizable(true)
					.OnSlotResized_Lambda([this](float InWidth) { RevisionDetailsWidth = ClampRevisionDetailsWidth(InWidth); })
					[
						SNew(SBox)
						.Visibility_Lambda([this]() { return IsRevisionDetailsShown() ? EVisibility::Visible : EVisibility::Collapsed; })
						.WidthOverride_Lambda([this]() { return FOptionalSize(ClampRevisionDetailsWidth(RevisionDetailsWidth)); })
						[
							SAssignNew(RevisionDetails, SLoreSourceControlBranchExplorerRevisionDetails)
							.Controller(Controller)
							.OnShowRevisionInOtherView(this, &SLoreSourceControlBranchExplorerWidget::OnShowRevisionInOtherView)
						]
					]
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SLoreSourceControlBranchExplorerSidebar)
					.Visibility_Lambda([this]() { return AreSidebarsShown() ? EVisibility::Visible : EVisibility::Collapsed; })
					.Label(LOCTEXT("RevisionDetailsSidebar", "Revision Details"))
					.IsPanelExpanded_Lambda([this]() { return bIsRevisionDetailsExpanded; })
					.OnClicked(this, &SLoreSourceControlBranchExplorerWidget::OnRevisionDetailsSidebarClicked)
				]
			];

		if (IsAvailableLoreSourceControl())
		{
			CreateWebBrowser();
		}

		return Result;
	}

	/** Constructs the empty view, visible when there is no revision control */
	TSharedRef<SWidget> MakeNoRevisionControlView()
	{
		return SNew(SVerticalBox)
			.Visibility(this, &SLoreSourceControlBranchExplorerWidget::GetNoRevisionControlViewVisibility)
			+ SVerticalBox::Slot()
			.FillHeight(1.f)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("NoRevisionControl", "Connect to Lore."))
				]
			];
	}

	TSharedRef<SWidget> GenerateFilterMenuContent()
	{
		FMenuBuilder MenuBuilder(true, nullptr);
		TSharedRef<FLoreBranchExplorerFilter> ViewFilter = Controller->GetViewFilter();
		const TArray<FLoreBranchExplorerUserData> PersonalBranchOwners = Controller->GetPersonalBranchOwners();

		MenuBuilder.BeginSection(NAME_None, LOCTEXT("FilterBranches_SectionHeader", "Automatic personal branches"));

		MenuBuilder.AddMenuEntry(
			LOCTEXT("ResetFilters_Label", "Reset filters"),
			LOCTEXT("ResetFilters_Tooltip", "Reset filters to default values"),
			FSlateIcon(FRevisionControlStyleManager::Get().GetStyleSetName(), "RevisionControl.Filter.ResetToDefault"),
			FUIAction(
				FExecuteAction::CreateSPLambda(this, [this, ViewFilter]()
					{
						ViewFilter->bShowAllPersonalBranches = false;
						ViewFilter->ShownPersonalBranchOwners.Empty();
						OnViewFilterChanged();
					}
				)
			),
			NAME_None,
			EUserInterfaceActionType::CollapsedButton);

		MenuBuilder.AddSubMenu(
			LOCTEXT("PersonalBranchShowAll_Label", "Show Personal Branches"),
			LOCTEXT("PersonalBranchShowAll_Tooltip", "Show other team member's personal branches"),
			FNewMenuDelegate::CreateSP(this, &SLoreSourceControlBranchExplorerWidget::GenerateUsersFilterSubmenu),
			FUIAction(
				FExecuteAction::CreateSPLambda(this, [this, ViewFilter, PersonalBranchOwners]()
					{
						ViewFilter->bShowAllPersonalBranches = !ViewFilter->bShowAllPersonalBranches;
						ViewFilter->ShownPersonalBranchOwners.Empty();
						OnViewFilterChanged();
					}),
				FCanExecuteAction(),
				FGetActionCheckState::CreateSPLambda(this, [ViewFilter, PersonalBranchOwners]()
					{ 
						if (ViewFilter->bShowAllPersonalBranches)
						{
							return ECheckBoxState::Checked;
						}
						else if (ViewFilter->ShownPersonalBranchOwners.Num() > 0)
						{
							return ECheckBoxState::Undetermined;
						}
						return ECheckBoxState::Unchecked;
					})
			),
			NAME_None,
			EUserInterfaceActionType::ToggleButton);

		MenuBuilder.EndSection();

		return MenuBuilder.MakeWidget();
	}

	void GenerateUsersFilterSubmenu(FMenuBuilder& MenuBuilder)
	{
		TSharedRef<FLoreBranchExplorerFilter> ViewFilter = Controller->GetViewFilter();
		const TArray<FLoreBranchExplorerUserData> PersonalBranchOwners = Controller->GetPersonalBranchOwners();

		MenuBuilder.BeginSection(TEXT("PersonalBranchFilterByUser"), LOCTEXT("PersonalBranchFilterByUser_Section", "Personal branches"));
		MenuBuilder.AddSearchWidget();

		if (PersonalBranchOwners.Num() > 0)
		{
			for (const FLoreBranchExplorerUserData& Owner : PersonalBranchOwners)
			{
				MenuBuilder.AddMenuEntry(
					FText::FromString(Owner.DisplayName),
					FText::FromString(Owner.Id),
					FSlateIcon(),
					FUIAction(
						FExecuteAction::CreateSPLambda(this, [this, PersonalBranchOwners, Owner, ViewFilter]()
							{
								if (ViewFilter->bShowAllPersonalBranches)
								{
									// "Show All" option was enabled and now a single user has been disabled.
									// Set "Show All" to false and build the detailed list.
									ViewFilter->ShownPersonalBranchOwners = PersonalBranchOwners;
									ViewFilter->bShowAllPersonalBranches = false;
								}

								if (ViewFilter->ShownPersonalBranchOwners.Contains(Owner))
								{
									ViewFilter->ShownPersonalBranchOwners.Remove(Owner);
								}
								else
								{
									ViewFilter->ShownPersonalBranchOwners.Add(Owner);

									// In case we just enabled the last missing element to enable all, set "Show All" to true
									if (ViewFilter->ShownPersonalBranchOwners.Num() == PersonalBranchOwners.Num())
									{
										ViewFilter->bShowAllPersonalBranches = true;
										ViewFilter->ShownPersonalBranchOwners.Empty();
									}
								}
								OnViewFilterChanged();
							}),
						FCanExecuteAction(),
						FIsActionChecked::CreateSPLambda(this, [Owner, ViewFilter]()
							{
								return ViewFilter->bShowAllPersonalBranches || ViewFilter->ShownPersonalBranchOwners.Contains(Owner);
							})
					),
					NAME_None,
					EUserInterfaceActionType::ToggleButton);
			}
		}
		else
		{
			MenuBuilder.AddMenuEntry(
				LOCTEXT("PersonalBranchFilterByUser_Empty", "No user available"),
				FText(),
				FSlateIcon(),
				FUIAction(
					FExecuteAction(),
					FCanExecuteAction::CreateLambda([]() { return false; })
				),
				NAME_None,
				EUserInterfaceActionType::CollapsedButton);
		}

		MenuBuilder.EndSection();
	}

	TSharedRef<SWidget> GenerateModuleListDropdownMenu()
	{
		const TArray<FString> RepositoryRoots = Controller->GetRepositoryRoots();

		FLoreModuleMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection=*/true, nullptr);
		for (const FString& RepositoryRoot : RepositoryRoots)
		{
			MenuBuilder.AddModuleEntry(
				RepositoryRoot,
				GetModuleInspectionStatusIcon(RepositoryRoot),
				FUIAction(
					FExecuteAction::CreateSPLambda(this, [this, RepositoryRoot]() { Controller->SwitchRepository(RepositoryRoot); }),
					FCanExecuteAction::CreateSPLambda(this, [this, RepositoryRoot]() { return Controller->CanSwitchRepository(RepositoryRoot); })
				),
				TAttribute<bool>::CreateSPLambda(this, [this, RepositoryRoot]() { return Controller->IsRepositoryModified(RepositoryRoot); }),
				TAttribute<bool>::CreateSPLambda(this, [this, RepositoryRoot]() { return Controller->IsRepositoryRewound(RepositoryRoot); })
			);
		}
		return MenuBuilder.MakeWidget();
	}

	TSharedPtr<SWidget> GenerateBranchListContextMenu()
	{
		if (BranchTreeView->GetNumItemsSelected() > 0)
		{
			if (TSharedPtr<FLoreBranchExplorerBranchData> TargetBranch = BranchTreeView->GetSelectedItems()[0])
			{
				FMenuBuilder MenuBuilder(true, nullptr);

				// Switch to branch
				{
					FText ErrorMessage;
					const bool bCanSwitchBranch = Controller->CanSwitchBranch(TargetBranch.ToSharedRef(), &ErrorMessage);

					const FText Tooltip = bCanSwitchBranch ? LOCTEXT("ContextMenuBranchSwitchToolTip", "Switch to Branch") : ErrorMessage;

					MenuBuilder.AddMenuEntry(
						LOCTEXT("ContextMenuBranchSwitch", "Switch to Branch"),
						Tooltip,
						FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.BranchExplorer.BranchList.Branch"),
						FUIAction(
							FExecuteAction::CreateSPLambda(this, [this, TargetBranch]()
								{
									SwitchToBranch(TargetBranch);
								}
							),
							FCanExecuteAction::CreateSPLambda(this, [bCanSwitchBranch]()
								{
									return bCanSwitchBranch;
								}
							)
						)
					);
				}

				// Merge from branch
				{
					FText ErrorMessage;
					const bool bCanMergeFromBranch = Controller->CanMergeFromBranch(TargetBranch.ToSharedRef(), &ErrorMessage);
					const FText Tooltip = bCanMergeFromBranch ? LOCTEXT("ContextMenuBranchMergeFromToolTip", "Merge from Branch") : ErrorMessage;
					
					MenuBuilder.AddMenuEntry(
						LOCTEXT("ContextMenuBranchMergeFrom", "Merge from Branch"),
						Tooltip,
						FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.BranchExplorer.Merge"),
						FUIAction(
							FExecuteAction::CreateSPLambda(this, [this, TargetBranch]()
								{
									MergeFromBranch(TargetBranch);
								}
							),
							FCanExecuteAction::CreateSPLambda(this, [bCanMergeFromBranch]()
								{
									return bCanMergeFromBranch;
								}
							)
						)
					);
				}

				// Archive or Restore branch, mutually exclusive based on archived state
				if (TargetBranch->bDeletedRemote)
				{
					// Restore branch
					FText ErrorMessage;
					const bool bCanUnarchiveBranch = Controller->CanUnarchiveBranch(TargetBranch.ToSharedRef(), &ErrorMessage);

					const FText Tooltip = bCanUnarchiveBranch ? LOCTEXT("ContextMenuBranchRestoreToolTip", "Restore Branch") : ErrorMessage;

					MenuBuilder.AddMenuEntry(
						LOCTEXT("ContextMenuBranchRestore", "Restore Branch"),
						Tooltip,
						FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.BranchExplorer.Archive"),
						FUIAction(
							FExecuteAction::CreateSPLambda(this, [this, TargetBranch]()
								{
									UnarchiveBranch(TargetBranch);
								}
							),
							FCanExecuteAction::CreateSPLambda(this, [bCanUnarchiveBranch]()
								{
									return bCanUnarchiveBranch;
								}
							)
						)
					);
				}
				else
				{
					// Archive branch
					FText ErrorMessage;
					const bool bCanArchiveBranch = Controller->CanArchiveBranch(TargetBranch.ToSharedRef(), &ErrorMessage);
					const FText Tooltip = bCanArchiveBranch ? LOCTEXT("ContextMenuBranchArchiveToolTip", "Archives the selected branch, hiding it from the active view without deleting it. You can restore it later.") : ErrorMessage;

					MenuBuilder.AddMenuEntry(
						LOCTEXT("ContextMenuBranchArchive", "Archive Branch"),
						Tooltip,
						FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.BranchExplorer.Archive"),
						FUIAction(
							FExecuteAction::CreateSPLambda(this, [this, TargetBranch]()
								{
									ArchiveBranch(TargetBranch);
								}
							),
							FCanExecuteAction::CreateSPLambda(this, [bCanArchiveBranch]()
								{
									return bCanArchiveBranch;
								}
							)
						)
					);
				}

				return MenuBuilder.MakeWidget();
			}
		}

		return nullptr;
	}

private:
	TSharedRef<ITableRow> GenerateBranchListRow(TSharedPtr<FLoreBranchExplorerBranchData> BranchData, const TSharedRef<STableViewBase>& OwningWidget)
	{
		return SNew(STableRow<TSharedPtr<FLoreBranchExplorerBranchData>>, OwningWidget)
		.IsEnabled(BranchData.IsValid() && (BranchData->WasCreatedBy(Controller->GetUserId()) || !BranchData->IsPersonal()))
		.ToolTipText_Lambda([BranchData]()
		{
			if (BranchData.IsValid())
			{
				if (BranchData->IsPersonal())
				{
					return FText::Format(LOCTEXT("BranchBackup", "{0}\nA personal backup containing changes that have not been checked in."), FText::FromString(BranchData->Name));
				}
				else
				{
					return FText::FromString(BranchData->Name);
				}
			}

			return FText::GetEmpty();
		})
		[
			SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(4.0f, 0.0f)
				[
					GetBranchIcon(BranchData)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text(BranchData.IsValid() && BranchData->bDeletedRemote 
						? FText::Format(LOCTEXT("ArchivedBranchLabel", "[Archived] {0}"), GetBranchDisplayName(BranchData))
						: GetBranchDisplayName(BranchData))
					.ColorAndOpacity(GetBranchNameColor(BranchData))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(2.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("Icons.Check"))
					.DesiredSizeOverride(CoreStyleConstants::Icon16x16)
					.Visibility_Lambda([this, BranchData]()
						{
							if (IsCurrentLocalBranch(BranchData))
							{
								return EVisibility::Visible;
							}
							else
							{
								return EVisibility::Collapsed;
							}
						}
					)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(1.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("Icons.BulletPoint16"))
					.DesiredSizeOverride(CoreStyleConstants::Icon16x16)
					.ColorAndOpacity(FStyleColors::AccentOrange)
					.ToolTipText(LOCTEXT("BranchPending", "You have changes on personal backups here that are not yet checked in."))
					.Visibility_Lambda([this, BranchData]()
						{
							if (HasPersonalBranch(BranchData))
							{
								return EVisibility::Visible;
							}
							else
							{
								return EVisibility::Collapsed;
							}
						}
					)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.Padding(1.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::Get().GetBrush("Icons.BulletPoint16"))
					.DesiredSizeOverride(CoreStyleConstants::Icon16x16)
					.ColorAndOpacity(FStyleColors::AccentGreen)
					.ToolTipText_Lambda([this, BranchData]()
						{
							if (IsCurrentPersonalBranch(BranchData))
							{
								return LOCTEXT("BranchCurrentBackup", "You are currently working on the changes in this personal backup.");
							}
							if (IsCurrentLocalBranch(BranchData) && !HasPersonalBranch(BranchData))
							{
								return LOCTEXT("BranchCurrent", "You are currently working on this branch.");
							}
							return FText::GetEmpty();
						})
					.Visibility_Lambda([this, BranchData]()
						{
							if (IsCurrentPersonalBranch(BranchData) || (IsCurrentLocalBranch(BranchData) && !HasPersonalBranch(BranchData)))
							{
								return EVisibility::Visible;
							}
							else
							{
								return EVisibility::Collapsed;
							}
						}
					)
				]
		];
	}

	bool HasPersonalBranch(const TSharedPtr<FLoreBranchExplorerBranchData>& BranchData)
	{
		if (BranchData.IsValid())
		{
			const FString& UserId = Controller->GetUserId();
			if (TArray<TSharedPtr<FLoreBranchExplorerBranchData>>* FoundChildren = BranchParentToChildrenMap.Find(BranchData->Id))
			{
				for (const TSharedPtr<FLoreBranchExplorerBranchData>& CurrentBranch : *FoundChildren)
				{
					if (CurrentBranch.IsValid() && CurrentBranch->IsPersonal() && CurrentBranch->WasCreatedBy(UserId))
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	bool HasNonPersonalBranch(const TSharedPtr<FLoreBranchExplorerBranchData>& BranchData)
	{
		if (BranchData.IsValid())
		{
			if (TArray<TSharedPtr<FLoreBranchExplorerBranchData>>* FoundChildren = BranchParentToChildrenMap.Find(BranchData->Id))
			{
				for (const TSharedPtr<FLoreBranchExplorerBranchData>& CurrentBranch : *FoundChildren)
				{
					if (CurrentBranch.IsValid() && !CurrentBranch->IsPersonal())
					{
						return true;
					}
				}
			}
		}
		return false;
	}

	bool IsCurrentLocalBranch(const TSharedPtr<FLoreBranchExplorerBranchData>& BranchData)
	{
		if (BranchData.IsValid() && BranchData->Id == Controller->GetLocalBranchId(Controller->GetRepositoryRoot()))
		{
			return true;
		}
		return false;
	}

	bool IsCurrentPersonalBranch(const TSharedPtr<FLoreBranchExplorerBranchData>& InBranchData)
	{
		if (InBranchData.IsValid() && InBranchData->IsPersonal())
		{
			return InBranchData->Id == Controller->GetBranchId(Controller->GetRepositoryRoot());
		}
		return false;
	}

	bool ShouldShowPersonalBranch(const TSharedPtr<FLoreBranchExplorerBranchData>& InBranchData) const
	{
		if (!InBranchData.IsValid())
		{
			return false;
		}
		if (!InBranchData->IsPersonal())
		{
			return false;
		}

		const TSharedRef<FLoreBranchExplorerFilter> ViewFilter = Controller->GetViewFilter();
		return InBranchData->CreatedBy.Id == Controller->GetUserId()
			|| ViewFilter->bShowAllPersonalBranches
			|| ViewFilter->ShownPersonalBranchOwners.Contains(InBranchData->CreatedBy);
	}

	bool ShouldShowBranch(const TSharedPtr<FLoreBranchExplorerBranchData>& InBranchData) const
	{
		if (!InBranchData.IsValid())
		{
			return false;
		}

		// If a branch is archived, it should not be shown, unless there is an unarchived child branch in its hierarchy that should be shown.
		if (InBranchData->bDeletedRemote)
		{
			const FString& CurrentBranchId = Controller->GetBranchId(Controller->GetRepositoryRoot());
			const FString& CurrentLocalBranchId = Controller->GetLocalBranchId(Controller->GetRepositoryRoot());
			const TSharedPtr<FLoreBranchExplorerBranchData> CurrentBranchData = Controller->GetBranchData(CurrentBranchId);
			const bool bIsInCurrentStack = CurrentBranchData.IsValid() && CurrentBranchData->HasParentRecursive(InBranchData->Id);
			const bool bIsExplicitlyVisible = Controller->GetVisibleArchivedBranchIds().Contains(InBranchData->Id)
				|| InBranchData->Id == Controller->GetSelectedBranchId();
			if (InBranchData->Id != CurrentBranchId && InBranchData->Id != CurrentLocalBranchId && !bIsInCurrentStack && !bIsExplicitlyVisible)
			{
				bool bFoundVisibleChildBranch = false;
				for (const TSharedPtr<FLoreBranchExplorerBranchData>& BranchData : Branches)
				{
					const bool bIsHidden = BranchData->IsPersonal() ? !ShouldShowPersonalBranch(BranchData) : false;
					const bool bIsArchived = BranchData->bDeletedRemote;
					const bool bIsChildInHierarchy = BranchData->HasParentRecursive(InBranchData->Id);
					if (!bIsHidden && !bIsArchived && bIsChildInHierarchy)
					{
						bFoundVisibleChildBranch = true;
						break;
					}
				}

				if (!bFoundVisibleChildBranch)
				{
					return false;
				}
			}
		}

		if (InBranchData->IsPersonal())
		{
			if (!ShouldShowPersonalBranch(InBranchData))
			{
				return false;
			}
		}

		return true;
	}

	void GenerateChildItems(TSharedPtr<FLoreBranchExplorerBranchData> BranchData, TArray<TSharedPtr<FLoreBranchExplorerBranchData>>& BranchChildren)
	{
		if (!BranchData.IsValid())
		{
			return;
		}

		TArray<TSharedPtr<FLoreBranchExplorerBranchData>>* FoundChildren = BranchParentToChildrenMap.Find(BranchData->Id);
		if (!FoundChildren)
		{
			return;
		}

		BranchChildren = *FoundChildren;
	}

	void SortChildItems(TArray<TSharedPtr<FLoreBranchExplorerBranchData>>& UnorderedChildren)
	{
		// Sort children:
		// My personal branches > Other personal branches > Other non-personal branch
		auto Priority = [UserId = Controller->GetUserId()](const TSharedPtr<FLoreBranchExplorerBranchData> BranchData) -> int32
			{
				// My personal branches
				if (BranchData->IsPersonal() && BranchData->WasCreatedBy(UserId)) return 0;
				// Others personal branches
				if (BranchData->IsPersonal()) return 1;
				// Non personal branches
				return 2;
			};
		Algo::Sort(UnorderedChildren, 
			[this, Priority](TSharedPtr<FLoreBranchExplorerBranchData> A, TSharedPtr<FLoreBranchExplorerBranchData> B)
			{
				const int32 PriorityA = Priority(A);
				const int32 PriorityB = Priority(B);

				if (PriorityA != PriorityB)
				{
					return PriorityA < PriorityB;
				}

				// Ultimately, sort by display name
				return GetBranchDisplayName(A).ToString() < GetBranchDisplayName(B).ToString();
			});
	}

	FReply OnCreateBranchClicked()
	{
		TSharedRef<FLoreBranchExplorerCreateBranchDialog> Dialog = MakeShared<FLoreBranchExplorerCreateBranchDialog>();
		Dialog->Initialize(Controller);
		Dialog->Show();
		return FReply::Handled();
	}

	FReply OnMergeBranchClicked()
	{
		if (TSharedPtr<FLoreBranchExplorerBranchData> LocalBranch = Controller->GetBranchData(Controller->GetLocalBranchId(Controller->GetRepositoryRoot())))
		{
			TSharedRef<FLoreBranchExplorerMergeBranchDialog> Dialog = MakeShared<FLoreBranchExplorerMergeBranchDialog>();
			Dialog->Initialize(Controller, LocalBranch);
			Dialog->Show();
		}
		return FReply::Handled();
	}

	FReply OnRefreshViewClicked()
	{
		RefreshGraphView();
		return FReply::Handled();
	}

	void OnFocusRequested()
	{
		if (Hooks != nullptr)
		{
			FBranchExplorerFocusRevisionEventData EventData = {
				Controller->GetBranchId(Controller->GetRepositoryRoot()),
				Controller->GetRevisionId(Controller->GetRepositoryRoot())
			};
			Hooks->SendEvent("", TEXT("editor:event"), TEXT("focusRevision"), EventData);
		}
	}

	void OnBranchTreeClick(TSharedPtr<FLoreBranchExplorerBranchData> SelectedBranch)
	{
		if (SelectedBranch.IsValid())
		{
			Controller->HighlightBranch(SelectedBranch.ToSharedRef());
		}
	}

	void OnBranchTreeExpansionChanged(TSharedPtr<FLoreBranchExplorerBranchData> InItem, bool bInExpanded)
	{
		if (!bIsUpdatingTreeView)
		{
			SaveExpandedBranches();
		}
	}

	void OnBranchTreeDoubleClick(TSharedPtr<FLoreBranchExplorerBranchData> SelectedBranch)
	{
		SwitchToBranch(SelectedBranch);
	}

	void OnViewFilterChanged()
	{
		SaveExpandedBranches();
		RefreshBranchTree();

		if (Hooks != nullptr)
		{
			const TSharedRef<FLoreBranchExplorerFilter> ViewFilter = Controller->GetViewFilter();
			TArray<FString> FilteredUserIds;
			FilteredUserIds.Reserve(ViewFilter->ShownPersonalBranchOwners.Num());

			Algo::Transform(ViewFilter->ShownPersonalBranchOwners, FilteredUserIds, 
				[](const FLoreBranchExplorerUserData& User) { return User.Id; }
			);

			FBranchExplorerFilterEventData EventData = {
				ViewFilter->bShowAllPersonalBranches,
				FilteredUserIds
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("filter"), EventData);
		}

	}

	void SwitchToBranch(TSharedPtr<FLoreBranchExplorerBranchData> InBranch)
	{
		if (InBranch.IsValid())
		{
			Controller->SwitchBranch(InBranch.ToSharedRef());
		}
	}

	void MergeFromBranch(TSharedPtr<FLoreBranchExplorerBranchData> InBranch)
	{
		if (InBranch.IsValid())
		{
			Controller->MergeBranch(InBranch.ToSharedRef());
		}
	}

	void ArchiveBranch(TSharedPtr<FLoreBranchExplorerBranchData> InBranch)
	{
		if (InBranch.IsValid())
		{
			Controller->ArchiveBranch(InBranch.ToSharedRef());
		}
	}

	void UnarchiveBranch(TSharedPtr<FLoreBranchExplorerBranchData> InBranch)
	{
		if (InBranch.IsValid())
		{
			Controller->UnarchiveBranch(InBranch.ToSharedRef());
		}
	}

	FReply OnDockInLayoutButtonClicked()
	{
		Controller->DockTabInLayout();
		return FReply::Handled();
	}

	void RefreshBranchItems()
	{
		const FString RepositoryRoot = Controller->GetRepositoryRoot();

		Branches.Empty();
		Branches = Controller.Get()->GetBranches();
		// Get only first level branches, should be only main
		ParentBranchListItems.Empty(Branches.Num());
		ParentBranchListItems.Append(
			Branches.FilterByPredicate([](const TSharedPtr<FLoreBranchExplorerBranchData>& BranchData)
				{
					return BranchData.IsValid() && !BranchData->HasParent();
				}
			)
		);

		// Refresh parent-to-children map
		BranchParentToChildrenMap.Empty();
		for (const TSharedPtr<FLoreBranchExplorerBranchData>& Branch : Branches)
		{
			if (Branch.IsValid() && Branch->HasParent() && ShouldShowBranch(Branch))
			{
				TArray<TSharedPtr<FLoreBranchExplorerBranchData>>& Children = BranchParentToChildrenMap.FindOrAdd(Branch->ParentId);
				Children.Add(Branch);
			}
		}
		for (TPair<FString, TArray<TSharedPtr<FLoreBranchExplorerBranchData>>>& Pair : BranchParentToChildrenMap)
		{
			SortChildItems(Pair.Value);
		}

		// Refresh breadcrumbs pointing to current branch
		RefreshBreadcrumbsWidget(Controller->GetBranchData(Controller->GetLocalBranchId(RepositoryRoot)));
	}

	void RefreshBreadcrumbsWidget(TSharedPtr<FLoreBranchExplorerBranchData> DeepestBranch)
	{
		TArray<TSharedPtr<FLoreBranchExplorerBranchData>> BranchChain;
		TSharedPtr<FLoreBranchExplorerBranchData> WorkingBranchData = DeepestBranch;
		TOptional<FString> NextBranchId;

		if (!BreadcrumbsWidget.IsValid())
		{
			return;
		}

		BreadcrumbsWidget->ClearCrumbs();

		if (WorkingBranchData.IsValid())
		{
			if (WorkingBranchData->HasParent())
			{
				NextBranchId = WorkingBranchData->Id;
			}
			else
			{
				// We have no parent, working branch is the root
				NextBranchId.Reset();
				BranchChain.Add(WorkingBranchData);
			}
		}

		// Build a chain of inheritance from current branch to the root
		while (NextBranchId.IsSet())
		{
			TSharedPtr<FLoreBranchExplorerBranchData> CurrentBranchData = Controller->GetBranchData(NextBranchId.GetValue());
			NextBranchId.Reset();
			if (CurrentBranchData.IsValid())
			{
				BranchChain.Add(CurrentBranchData);
				if (CurrentBranchData->HasParent())
				{
					NextBranchId = CurrentBranchData->ParentId;
				}
			}
		}

		// We collected all elements, now let's show them in reverse order
		for (int32 Index = BranchChain.Num() - 1; Index >= 0; Index--)
		{
			TSharedPtr<FLoreBranchExplorerBranchData> BranchData = BranchChain[Index];
			BreadcrumbsWidget->PushCrumb(GetBranchDisplayName(BranchData), FBranchCrumb());
		}
	}

	void CollapseAllBranches()
	{
		TGuardValue<bool> Guard(bIsUpdatingTreeView, true);

		const TArray<TSharedPtr<FLoreBranchExplorerBranchData>>& BranchList = Controller->GetBranches();
		for (const TSharedPtr<FLoreBranchExplorerBranchData>& Branch : BranchList)
		{
			BranchTreeView->SetItemExpansion(Branch, false);
		}
	}

	void ExpandBranch(const FString& InBranchId)
	{
		TGuardValue<bool> Guard(bIsUpdatingTreeView, true);

		TSharedPtr<FLoreBranchExplorerBranchData> Item = Controller->GetBranchData(InBranchId);
		if (Item.IsValid())
		{
			Item = Controller->GetBranchData(Item->ParentId);
			while (Item.IsValid())
			{
				BranchTreeView->SetItemExpansion(Item, true);
				Item = Controller->GetBranchData(Item->ParentId);
			}
		}
	}

	TArray<FString> GetExpandedBranchIds() const
	{
		TSet<TSharedPtr<FLoreBranchExplorerBranchData>> ExpandedItems;
		BranchTreeView->GetExpandedItems(ExpandedItems);

		TArray<FString> ExpandedBranches;
		for (TSharedPtr<FLoreBranchExplorerBranchData> ExpandedItem : ExpandedItems)
		{
			ExpandedBranches.Add(ExpandedItem->Id);
		}
		return ExpandedBranches;
	}

	void ExpandBranches(const TArray<FString>& BranchIds)
	{
		TGuardValue<bool> Guard(bIsUpdatingTreeView, true);

		for (const FString& BranchId : BranchIds)
		{
			TSharedPtr<FLoreBranchExplorerBranchData> Item = Controller->GetBranchData(BranchId);
			if (Item.IsValid())
			{
				BranchTreeView->SetItemExpansion(Item, true);
			}
		}
	}

	void SaveExpandedBranches()
	{
		const TArray<FString> ExpandedBranchIds = GetExpandedBranchIds();
		Controller->SetPersistentExpandedBranchIds(ExpandedBranchIds);
	}

	void RestoreExpandedBranches()
	{
		CollapseAllBranches();

		TArray<FString> BranchIds;
		if (Controller->GetPersistentExpandedBranchIds(BranchIds))
		{
			ExpandBranches(BranchIds);
		}

		const FString& BranchId = Controller->GetBranchId(Controller->GetRepositoryRoot());
		if (!BranchId.IsEmpty())
		{
			ExpandBranch(BranchId);
		}
	}

private:

	void HandleConsoleMessage(const FString& InMessage, const FString& InSource, int32 InLine, EWebBrowserConsoleLogSeverity InSeverity)
	{
		switch (InSeverity)
		{
			case EWebBrowserConsoleLogSeverity::Error:
			case EWebBrowserConsoleLogSeverity::Fatal:
			{
				UE_LOGF(LogLoreBranchExplorerWindow, Error, "ConsoleMessage: %ls, %ls, %d, %d", *InMessage, *InSource, InLine, EnumToUnderlyingType(InSeverity));
			}
			break;
			case EWebBrowserConsoleLogSeverity::Warning:
			{
				UE_LOGF(LogLoreBranchExplorerWindow, Warning, "ConsoleMessage: %ls, %ls, %d, %d", *InMessage, *InSource, InLine, EnumToUnderlyingType(InSeverity));
			}
			break;
			default:
			{
				UE_LOGF(LogLoreBranchExplorerWindow, Verbose, "ConsoleMessage: %ls, %ls, %d, %d", *InMessage, *InSource, InLine, EnumToUnderlyingType(InSeverity));
			}
			break;
		}
	}

#if !UE_BUILD_SHIPPING

	bool HandleCreateWindow(const TWeakPtr<IWebBrowserWindow>& InNewBrowserWindow, const TWeakPtr<IWebBrowserPopupFeatures>& InPopupFeatures)
	{
		DevToolsWindow = InNewBrowserWindow;
		TSharedPtr<IWebBrowserWindow> NewBrowserWindowSP = InNewBrowserWindow.Pin();
		check(NewBrowserWindowSP.IsValid());

		// All allowed popups, with the exception of the dev tools, are spawned as an overlay on top of the login flow browser.
		const FVector2D BrowserWindowPosition(100, 100);
		const FVector2D BrowserWindowSize(1024, 768);
		const ESizingRule SizeingRule = ESizingRule::UserSized;

		TSharedRef<SWindow> BrowserWindowWidget =
			SNew(SWindow)
			.Title(FText::GetEmpty())
			.ClientSize(BrowserWindowSize)
			.ScreenPosition(BrowserWindowPosition)
			.AutoCenter(EAutoCenter::None)
			.SizingRule(SizeingRule)
			.SupportsMaximize(SizeingRule != ESizingRule::FixedSize)
			.SupportsMinimize(SizeingRule != ESizingRule::FixedSize)
			.HasCloseButton(true)
			.CreateTitleBar(true)
			.IsInitiallyMaximized(false)
			.LayoutBorder(FMargin(0));

		// Setup browser widget.
		TSharedPtr<SWebBrowser> BrowserWidgetDebug;
		BrowserWindowWidget->SetContent(
			SNew(SBorder)
			.VAlign(VAlign_Fill)
			.HAlign(HAlign_Fill)
			.Padding(0)
			[
				SAssignNew(BrowserWidgetDebug, SWebBrowser, NewBrowserWindowSP)
					.ShowControls(true)
					.ShowAddressBar(true)
			]);

		// Setup some OnClose stuff.
		BrowserWindowWidget->SetRequestDestroyWindowOverride(FRequestDestroyWindowOverride::CreateRaw(this, &SLoreSourceControlBranchExplorerWidget::HandleRequestDestroyWindowOverride));

		FSlateApplication::Get().AddWindow(BrowserWindowWidget);
		BrowserWindowWidget->BringToFront();
		FSlateApplication::Get().SetKeyboardFocus(BrowserWidgetDebug, EFocusCause::SetDirectly);
		return true;
	}

	void HandleRequestDestroyWindowOverride(const TSharedRef<SWindow>& InWindow)
	{
		TSharedPtr<IWebBrowserWindow> BrowserWindow = DevToolsWindow.Pin();
		check(BrowserWindow.IsValid());
		FSlateApplicationBase::Get().RequestDestroyWindow(InWindow);
	}

#endif // #if !UE_BUILD_SHIPPING

private:
	/** Event handlers */
	void OnSourceControlAvailable()
	{
		CreateWebBrowser();
		RestoreExpandedBranches();
	}

	void OnSourceControlUnavailable()
	{
		DestroyWebBrowser();
		SaveExpandedBranches();
	}

	void OnSourceControlModuleChanged()
	{
		RefreshBranchTree();
		RefreshGraphView();
	}

	/** Rebuild the branch tree, preserving the expansion state. Also driven by local UI changes that have no source control event behind them. */
	void RefreshBranchTree()
	{
		check(IsInGameThread());

		RefreshBranchItems();
		BranchTreeView->RequestTreeRefresh();
		RestoreExpandedBranches();

		// The items are new on each refresh, so the tree would drop its selection otherwise
		if (Controller->IsConsolidatedView())
		{
			if (const TSharedPtr<FLoreBranchExplorerBranchData> SelectedBranch = Controller->GetBranchData(Controller->GetSelectedBranchId()))
			{
				BranchTreeView->SetSelection(SelectedBranch, ESelectInfo::Direct);
			}
		}
	}

	void RefreshGraphView()
	{
		if (WebBrowser.IsValid())
		{
			DestroyWebBrowser();
			CreateWebBrowser();
		}
	}

	void OnSourceControlBranchListChanged(const FString& InRepositoryRoot)
	{
		RefreshBranchTree();
	}

	void OnSourceControlBranchHighlighted(const FString& InRepositoryRoot, const FString& InBranchId)
	{
		if (Hooks != nullptr)
		{
			// Focus head of highlighted branch.
			FString RevisionId;
			TSharedPtr<FLoreBranchExplorerBranchData> BranchData = Controller->GetBranchData(InBranchId);
			if (BranchData.IsValid())
			{
				RevisionId = BranchData->HeadLocal.IsEmpty()
					? BranchData->HeadRemote
					: BranchData->HeadLocal;
			}

			FBranchExplorerFocusRevisionEventData EventData = {
				InBranchId,
				RevisionId
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("focusRevision"), EventData);
		}
	}

	void OnSourceControlBranchSwitched(const FString& InRepositoryRoot, const FString& NewBranchId, const FString& InRevisionId)
	{
		RefreshBranchTree();

		if (Hooks != nullptr)
		{
			FBranchExplorerBranchSwitchedEventData EventData = {
				NewBranchId,
				InRevisionId
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("branchSwitched"), EventData);
		}
	}

	void OnSourceControlBranchSynced(const FString& InRepositoryRoot, const FString& InRevisionId)
	{
		if (Hooks != nullptr)
		{
			FBranchExplorerBranchSyncedEventData EventData = {
				InRevisionId,
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("branchSynced"), EventData);
		}
	}

	void OnSourceControlBranchCreated(const FString& InRepositoryRoot, const FString& InBranchId)
	{
		RefreshBranchTree();

		if (Hooks != nullptr)
		{
			FBranchExplorerBranchCreatedEventData EventData = {
				InBranchId
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("branchCreated"), EventData);
		}

		// Expand the newly created item in the branch tree.
		ExpandBranch(InBranchId);

		// Save the expansion in the state.
		SaveExpandedBranches();
	}

	void OnSourceControlBranchDeleted(const FString& InRepositoryRoot, const FString& InBranchId)
	{
		RefreshBranchTree();

		if (Hooks != nullptr)
		{
			FBranchExplorerBranchDeletedEventData EventData = {
				InBranchId
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("branchDeleted"), EventData);
		}
	}

	void OnSourceControlBranchCommitted(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId)
	{
		if (Hooks != nullptr)
		{
			FBranchExplorerRevisionCommittedEventData EventData = {
				InBranchId,
				InRevisionId
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("branchCommitted"), EventData);
		}
	}

	void OnSourceControlBranchPushed(const FString& InRepositoryRoot, const FString& InBranchId, const FString& InRevisionId, const FString& InUserId)
	{
		RefreshBranchTree();

		if (Hooks != nullptr)
		{
			FBranchExplorerBranchPushedEventData EventData = {
				InBranchId,
				InRevisionId,
				InUserId
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("branchPushed"), EventData);
		}
	}

	void OnSourceControlCultureChanged(const FString& InLanguage, const FString& InLocale)
	{
		if (Hooks != nullptr)
		{
			FBranchExplorerCultureEventData EventData = {
				InLanguage,
				InLocale
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("culture"), EventData);
		}
	}

	void OnSourceControlRewoundStateChanged(const FString& InRepositoryRoot, bool bNewIsRewound)
	{
		if (Hooks != nullptr)
		{
			FBranchExplorerRewoundStateChangedEventData EventData = { bNewIsRewound };
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("rewoundStateChanged"), EventData);
		}
	}

	void OnViewSwitched(ELoreBranchExplorerView InView)
	{
		// Each view opens the revision details its own way, expanded only along the history
		bIsRevisionDetailsExpanded = InView == ELoreBranchExplorerView::RevisionHistory;
		UE_LOGF(LogLoreBranchExplorerWindow, Verbose, "View switched to %ls.", InView == ELoreBranchExplorerView::BranchGraph ? TEXT("Branch Graph") : TEXT("Revision History"));
	}

	void OnViewRevisionChanged(ELoreBranchExplorerView InView, const FString& InBranchId, const FString& InRevisionId)
	{
		// Unlike a plain view switch, the revision details stay open
		bIsRevisionDetailsExpanded = true;

		if (InView == ELoreBranchExplorerView::RevisionHistory)
		{
			if (const TSharedPtr<FLoreBranchExplorerBranchData> Branch = Controller->GetBranchData(InBranchId))
			{
				BranchTreeView->SetSelection(Branch, ESelectInfo::Direct);
			}
			RevisionHistory->ShowRevision(InBranchId, InRevisionId);
			return;
		}

		if (Hooks != nullptr)
		{
			FBranchExplorerFocusRevisionEventData EventData = {
				InBranchId,
				InRevisionId
			};
			Hooks->SendEvent(TEXT(""), TEXT("editor:event"), TEXT("focusRevision"), EventData);
		}
	}

	FSlateIcon GetModuleInspectionStatusIcon(const FString& InRepositoryRoot)
	{
		if (InRepositoryRoot == Controller->GetLocalRepositoryRoot())
		{
			return FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.BranchHistory.Main");
		}

		return FSlateIcon(FAppStyle::GetAppStyleSetName(), "Level.EmptyIcon16x");
	}

	FText GetModuleSwitcherText() const
	{
		return FText::FromString(FPaths::GetCleanFilename(Controller->GetRepositoryRoot()));
	}

	FText GetModuleSwitcherToolTip() const
	{
		return FText::FromString(Controller->GetRepositoryRoot());
	}

	EVisibility GetModuleSwitcherIconVisibility() const
	{
		return (Controller->GetLocalRepositoryRoot() == Controller->GetRepositoryRoot())
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetBranchExplorerViewVisibility() const
	{
		return IsAvailableLoreSourceControl()
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetNoRevisionControlViewVisibility() const
	{
		return IsAvailableLoreSourceControl()
			? EVisibility::Collapsed
			: EVisibility::Visible;
	}

	/** Availability */

	bool IsAvailableLoreSourceControl() const
	{
#if WITH_EDITOR
		return Controller->IsAvailableLore();
#else
		return true;
#endif
	}

	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& KeyEvent) override
	{
		if (KeyEvent.GetKey() == EKeys::F5)
		{
			if (WebBrowser.IsValid())
			{
				DestroyWebBrowser();
				CreateWebBrowser();
			}
			return FReply::Handled();
		}
		else
		{
			return SCompoundWidget::OnKeyDown(MyGeometry, KeyEvent);
		}
	}

	/** Style and icons */
	TSharedRef<SImage> GetBranchIcon(const TSharedPtr<FLoreBranchExplorerBranchData>& InBranchData)
	{
		if (InBranchData.IsValid())
		{
			if (InBranchData->bDeletedRemote)
			{
				return SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.Archive"))
					.ColorAndOpacity(FStyleColors::Hover)
					.DesiredSizeOverride(CoreStyleConstants::Icon16x16)
					.ToolTipText(LOCTEXT("BranchArchived", "This branch has been archived on the server."));
			}
			if (InBranchData->IsPersonal())
			{
				return SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.BranchList.PersonalBranch"))
					.ColorAndOpacity(FStyleColors::Foreground);
			}
			else if (HasNonPersonalBranch(InBranchData))
			{
				return SNew(SImage)
					.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.BranchList.Branch"))
					.ColorAndOpacity(FStyleColors::AccentBlue);
			}
		}
		
		return SNew(SImage)
			.Image(FRevisionControlStyleManager::Get().GetBrush("RevisionControl.BranchExplorer.BranchList.Branch"))
			.ColorAndOpacity(FStyleColors::Foreground);
	}

	FText GetBranchDisplayName(const TSharedPtr<FLoreBranchExplorerBranchData>& InBranchData)
	{
		if (InBranchData.IsValid())
		{
			return Controller->GetBranchDisplayName(Controller->GetRepositoryRoot(), InBranchData->Id);
		}
		else
		{
			return LOCTEXT("UnknownBranchName", "[Unknown]");
		}
	}

	FSlateColor GetBranchNameColor(const TSharedPtr<FLoreBranchExplorerBranchData>& InBranchData)
	{
		if (InBranchData.IsValid())
		{
			if (InBranchData->bDeletedRemote)
			{
				return FStyleColors::Hover;
			}
			// Dim personal branches unless they are mine
			const FString& CurrentUserId = Controller->GetUserId();
			if (InBranchData->WasCreatedBy(CurrentUserId) || !InBranchData->IsPersonal())
			{
				return FSlateColor::UseForeground();
			}
		}
		return FSlateColor::UseSubduedForeground();
	}

private:

	/** The input/output controller */
	TSharedPtr<ILoreSourceControlBranchExplorerController> Controller;
	/** If true it will draw the Dock In Layout button */
	bool bIsDrawer = false;
	/** If true it is currently updating the tree view */
	bool bIsUpdatingTreeView = false;

	/** We hold the STreeView reference to update it when refresh is needed */
	TSharedPtr<STreeView<TSharedPtr<FLoreBranchExplorerBranchData>>> BranchTreeView;
	/** Scrolls the tree horizontally when a deep hierarchy grows wider than the panel */
	TSharedPtr<SScrollBox> BranchTreeScrollBox;
	/** Scrolls the tree vertically, which the tree no longer does on its own */
	TSharedPtr<SScrollBox> BranchTreeVerticalScrollBox;
	/** Breadcrumbs widget handler to refresh it */
	TSharedPtr<SBreadcrumbTrail<FBranchCrumb>> BreadcrumbsWidget;

	/** The main splitter which separates the branch tree from the branch graph visualizer */
	TSharedPtr<SSplitter> Splitter;
	/** Width of the branch tree panel, updated as the splitter handle is dragged */
	float BranchTreeWidth = BranchExplorerUtil::BranchTreeMinWidth;
	/** Whether the tree is shown next to its sidebar, kept across view switches */
	bool bIsBranchTreeExpanded = true;
	float RevisionDetailsWidth = 350.f;
	TSharedPtr<SLoreSourceControlBranchExplorerRevisionHistory> RevisionHistory;
	TSharedPtr<SLoreSourceControlBranchExplorerRevisionDetails> RevisionDetails;
	/** Whether the revision details are shown next to their sidebar, reset on every view switch */
	bool bIsRevisionDetailsExpanded = false;
	/** The web browser which shows the branch graph visualizer frontend */
	TSharedPtr<SWebBrowser> WebBrowser;
	/** Holds the web browser in the graph area, empty while there is none */
	TSharedPtr<SBox> WebBrowserContainer;

	/** The hooks into the CEF */
	ULoreSourceControlBranchExplorerHooks* Hooks = nullptr;
	/** List of all branches */
	TArray<TSharedPtr<FLoreBranchExplorerBranchData>> Branches;
	/** List of parent branches only, must be kept alive for STreeView */
	TArray<TSharedPtr<FLoreBranchExplorerBranchData>> ParentBranchListItems;
	/** Parent-to-children relationship map */
	TMap<FString, TArray<TSharedPtr<FLoreBranchExplorerBranchData>>> BranchParentToChildrenMap;
	/** Currently selected branch from breadcrumbs dropdown */
	TWeakPtr<FLoreBranchExplorerBranchData> BreadcrumbsSelectedBranch;
	/** Branches available from where the breadcrumbs is currently pointing */
	TArray<TSharedPtr<FLoreBranchExplorerBranchData>> AvailableBreadcrumbBranches;

#if !UE_BUILD_SHIPPING
	TWeakPtr<IWebBrowserWindow> DevToolsWindow;
#endif // #if !UE_BUILD_SHIPPING
}; // class SLoreSourceControlBranchExplorerWidget

/** Factory method */
TSharedRef<SWidget> MakeLoreSourceControlBranchExplorer(const TSharedPtr<ILoreSourceControlBranchExplorerController>& Controller, bool bIsDrawer)
{
	return SNew(SLoreSourceControlBranchExplorerWidget)
		.Controller(Controller)
		.bIsDrawer(bIsDrawer);
}

#undef LOCTEXT_NAMESPACE
