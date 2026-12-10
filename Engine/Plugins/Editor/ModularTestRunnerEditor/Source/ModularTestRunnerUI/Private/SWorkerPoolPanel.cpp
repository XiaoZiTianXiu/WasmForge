// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SWorkerPoolPanel.h"

#if WITH_MODULAR_TEST_RUNNER

#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Misc/MessageDialog.h"
#include "ModularTest.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "SWorkerPoolPanel"

namespace WorkerPoolPanel::Private
{
	FText DescribeState(UE::MTF::E2E::EWarmPoolSlotState State)
	{
		switch (State)
		{
		case UE::MTF::E2E::EWarmPoolSlotState::Spawning:
			return LOCTEXT("StateSpawning", "Spawning");
		case UE::MTF::E2E::EWarmPoolSlotState::Idle:
			return LOCTEXT("StateIdle", "Idle");
		case UE::MTF::E2E::EWarmPoolSlotState::Disconnecting:
			return LOCTEXT("StateDisconnecting", "Disconnecting");
		case UE::MTF::E2E::EWarmPoolSlotState::Resetting:
			return LOCTEXT("StateResetting", "Resetting");
		case UE::MTF::E2E::EWarmPoolSlotState::Failed:
			return LOCTEXT("StateFailed", "Failed");
		}

		return FText::GetEmpty();
	}

	FSlateColor DescribeStateColor(UE::MTF::E2E::EWarmPoolSlotState State)
	{
		switch (State)
		{
		case UE::MTF::E2E::EWarmPoolSlotState::Idle:
			return FStyleColors::AccentGreen;
		case UE::MTF::E2E::EWarmPoolSlotState::Spawning:
			return FStyleColors::AccentYellow;
		case UE::MTF::E2E::EWarmPoolSlotState::Disconnecting:
		case UE::MTF::E2E::EWarmPoolSlotState::Resetting:
			return FStyleColors::AccentBlue;
		case UE::MTF::E2E::EWarmPoolSlotState::Failed:
			return FStyleColors::Error;
		}

		return FStyleColors::AccentGray;
	}
}

void SWorkerPoolPanel::Construct(const FArguments& InArgs)
{
#if !UE_BUILD_SHIPPING
	PoolOverrideForTest = InArgs._PoolOverrideForTest;
#endif

	ListView = SNew(SListView<TSharedPtr<FWorkerPoolRowItem>>)
		.ListItemsSource(&RowItems)
		.SelectionMode(ESelectionMode::Multi)
		.OnGenerateRow(this, &SWorkerPoolPanel::OnGenerateRow)
		.OnContextMenuOpening(this, &SWorkerPoolPanel::OnContextMenuOpening);

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(STextBlock)
			.Text(this, &SWorkerPoolPanel::GetSummaryText)
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				ListView.ToSharedRef()
			]
		]
	];

	RegisterActiveTimer(0.5f, FWidgetActiveTimerDelegate::CreateSP(this, &SWorkerPoolPanel::RefreshFromPool));
	RefreshFromPool(0.0, 0.0f);
}

SWorkerPoolPanel::~SWorkerPoolPanel() = default;

UE::MTF::E2E::FMTFE2EWarmPool* SWorkerPoolPanel::GetActivePool() const
{
#if !UE_BUILD_SHIPPING
	if (PoolOverrideForTest != nullptr)
	{
		return PoolOverrideForTest;
	}
#endif

	return FModularTestFrameworkModule::GetPool();
}

EActiveTimerReturnType SWorkerPoolPanel::RefreshFromPool(double /*CurrentTime*/, float /*DeltaTime*/)
{
	UE::MTF::E2E::FMTFE2EWarmPool* Pool = GetActivePool();
	if (Pool == nullptr)
	{
		RowItems.Reset();
		SummaryText = LOCTEXT("NoPool", "No warm pool active");

		if (ListView.IsValid())
		{
			ListView->RequestListRefresh();
		}

		return EActiveTimerReturnType::Continue;
	}

	const TArray<UE::MTF::E2E::FWarmPoolSlotSnapshot> Snapshots = Pool->GetSlotSnapshots();

	// SListView keys its selection set by TSharedPtr identity, not value - re-minting every row each tick would silently drop the user's selection before they can act on it. Reusing the row for a still-present slot keeps that identity stable across ticks.
	TMap<TPair<FName, FGuid>, TSharedPtr<FWorkerPoolRowItem>> ExistingRowsByIdentity;
	for (const TSharedPtr<FWorkerPoolRowItem>& ExistingRow : RowItems)
	{
		ExistingRowsByIdentity.Add(TPair<FName, FGuid>(ExistingRow->Snapshot.RoleTag, ExistingRow->Snapshot.LoadedConfigurationGuid), ExistingRow);
	}

	TArray<TSharedPtr<FWorkerPoolRowItem>> UpdatedRowItems;
	UpdatedRowItems.Reserve(Snapshots.Num());
	int32 IdleClients = 0;
	int32 IdleServers = 0;
	int32 InUseCount = 0;
	int32 Transitioning = 0;

	for (const UE::MTF::E2E::FWarmPoolSlotSnapshot& Snapshot : Snapshots)
	{
		TSharedPtr<FWorkerPoolRowItem> Row = ExistingRowsByIdentity.FindRef(TPair<FName, FGuid>(Snapshot.RoleTag, Snapshot.LoadedConfigurationGuid));
		if (!Row.IsValid())
		{
			Row = MakeShared<FWorkerPoolRowItem>();
		}

		Row->Snapshot = Snapshot;
		UpdatedRowItems.Add(Row);

		const bool bIsServer = UE::MTF::E2E::FMTFE2EWarmPool::IsServerRoleTag(Snapshot.RoleTag);

		// bInUse can be true while State is Idle.
		if (Snapshot.bInUse)
		{
			++InUseCount;
		}
		else if (Snapshot.State == UE::MTF::E2E::EWarmPoolSlotState::Idle)
		{
			bIsServer ? ++IdleServers : ++IdleClients;
		}
		else if (Snapshot.State != UE::MTF::E2E::EWarmPoolSlotState::Failed)
		{
			++Transitioning;
		}
	}

	RowItems = MoveTemp(UpdatedRowItems);
	SummaryText = FText::Format(LOCTEXT("SummaryFormat", "{0} client(s) idle - {1} server(s) idle - {2} in use - {3} transitioning"), IdleClients, IdleServers, InUseCount, Transitioning);

	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}

	return EActiveTimerReturnType::Continue;
}

FText SWorkerPoolPanel::GetSummaryText() const
{
	return SummaryText;
}

TSharedRef<ITableRow> SWorkerPoolPanel::OnGenerateRow(TSharedPtr<FWorkerPoolRowItem> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	const UE::MTF::E2E::FWarmPoolSlotSnapshot& Snapshot = Item->Snapshot;
	const FText RoleText = FText::FromName(Snapshot.RoleTag);

	// An in-use worker can still show Idle.
	const FText StateText = Snapshot.bInUse
		? FText::Format(LOCTEXT("StateInUseFormat", "{0} (in use)"), WorkerPoolPanel::Private::DescribeState(Snapshot.State))
		: WorkerPoolPanel::Private::DescribeState(Snapshot.State);
	const FSlateColor StateColor = WorkerPoolPanel::Private::DescribeStateColor(Snapshot.State);
	const FText PidText = Snapshot.ProcessId != 0 ? FText::AsNumber(Snapshot.ProcessId) : LOCTEXT("NoPid", "-");

	return SNew(STableRow<TSharedPtr<FWorkerPoolRowItem>>, OwnerTable)
	[
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.FillWidth(0.3f)
		.Padding(4.0f, 2.0f)
		[
			SNew(STextBlock).Text(RoleText)
		]

		+ SHorizontalBox::Slot()
		.FillWidth(0.3f)
		.Padding(4.0f, 2.0f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(SImage)
				.Image(FAppStyle::GetBrush("Icons.FilledCircle"))
				.ColorAndOpacity(StateColor)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(StateText)
			]
		]

		+ SHorizontalBox::Slot()
		.FillWidth(0.2f)
		.Padding(4.0f, 2.0f)
		[
			SNew(STextBlock).Text(PidText)
		]
	];
}

TSharedPtr<SWidget> SWorkerPoolPanel::OnContextMenuOpening()
{
	if (!ListView.IsValid() || ListView->GetNumItemsSelected() == 0)
	{
		return nullptr;
	}

	FMenuBuilder MenuBuilder(/*bInShouldCloseWindowAfterMenuSelection=*/true, nullptr);
	MenuBuilder.AddMenuEntry(
		LOCTEXT("KillSelected", "Kill Selected"),
		LOCTEXT("KillSelectedTooltip", "Terminate the selected worker(s)"),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SWorkerPoolPanel::OnKillSelectedClicked)));

	return MenuBuilder.MakeWidget();
}

void SWorkerPoolPanel::OnKillSelectedClicked()
{
	if (!ListView.IsValid())
	{
		return;
	}

	TArray<TSharedPtr<FWorkerPoolRowItem>> Selected;
	ListView->GetSelectedItems(Selected);

	if (Selected.IsEmpty())
	{
		return;
	}

	int32 InUseSelectedCount = 0;

	for (const TSharedPtr<FWorkerPoolRowItem>& Item : Selected)
	{
		if (Item->Snapshot.bInUse)
		{
			++InUseSelectedCount;
		}
	}

	// Reclaiming a wedged worker is legitimate too.
	const FText ConfirmText = InUseSelectedCount > 0
		? FText::Format(LOCTEXT("KillConfirmInUseFormat", "Kill {0} selected worker(s), {1} of them claimed by a running test? This cannot be undone."), Selected.Num(), InUseSelectedCount)
		: FText::Format(LOCTEXT("KillConfirmFormat", "Kill {0} selected worker(s)? This cannot be undone."), Selected.Num());

	if (FMessageDialog::Open(EAppMsgType::YesNo, ConfirmText) != EAppReturnType::Yes)
	{
		return;
	}

	UE::MTF::E2E::FMTFE2EWarmPool* Pool = GetActivePool();
	if (Pool == nullptr)
	{
		return;
	}

	for (const TSharedPtr<FWorkerPoolRowItem>& Item : Selected)
	{
		Pool->KillSlot(Item->Snapshot.RoleTag, Item->Snapshot.LoadedConfigurationGuid, Item->Snapshot.ProcessId);
	}

	RefreshFromPool(0.0, 0.0f);
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_MODULAR_TEST_RUNNER
