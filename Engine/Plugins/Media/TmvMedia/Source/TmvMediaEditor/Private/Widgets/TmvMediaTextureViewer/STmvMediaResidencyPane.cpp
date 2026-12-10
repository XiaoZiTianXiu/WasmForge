// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "STmvMediaResidencyPane.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "STmvMediaSlotMap.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "STmvMediaResidencyPane"

void STmvMediaResidencyPane::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 2.0f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.0f, 0.0f, 6.0f, 0.0f)
			[
				SNew(STextBlock).Text(LOCTEXT("ResidencyLabel", "Tile residency"))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SBox)
				.WidthOverride(340.0f)
				[
					SAssignNew(BufferCombo, SComboBox<TSharedPtr<FBufferOption>>)
					.OptionsSource(&Options)
					.OnGenerateWidget(this, &STmvMediaResidencyPane::OnGenerateBufferRow)
					.OnSelectionChanged(this, &STmvMediaResidencyPane::OnBufferSelectionChanged)
					[
						SNew(STextBlock)
						.Text(this, &STmvMediaResidencyPane::GetSelectedBufferLabel)
					]
				]
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(12.0f, 0.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return Summary; })
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			STmvMediaSlotMap::MakeLegend()
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.02f, 0.02f, 0.02f, 1.0f))
			.Padding(2.0f)
			[
				SAssignNew(SlotMap, STmvMediaSlotMap)
			]
		]
	];
}

void STmvMediaResidencyPane::SetTextureWidth(int32 InTextureWidth)
{
	if (TextureWidth != InTextureWidth)
	{
		TextureWidth = InTextureWidth;
		if (SelectedMipLevel == INDEX_NONE)
		{
			SelectedBufferId = 0;
		}
	}
}

void STmvMediaResidencyPane::ResetSelection()
{
	SelectedBufferId = 0;
	SelectedMipLevel = INDEX_NONE;
}

void STmvMediaResidencyPane::Refresh()
{
	using namespace UE::TmvMediaEditor;

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("TmvMediaResidencyPane.Refresh");

	Residency::ListMipBuffers(Buffers);
	RefreshOptions();
	SelectBuffer();

	const FTmvMediaMipBufferInfo* Selected = FindSelectedBuffer();
	if (!Selected)
	{
		Summary = LOCTEXT("NoBuffer", "No virtualized mip buffer is in a shared tile pool (see r.TmvMedia.VirtualizeMipBuffers and r.TmvMedia.UseSharedTilePool).");
		SlotMap->SetSlots({}, INDEX_NONE, 0, {});
		return;
	}

	FTmvMediaTilePoolInfo Pool;
	if (!Residency::FindTilePool(Selected->PoolId, /*bInWithSlots*/ true, Pool))
	{
		Summary = LOCTEXT("PoolGone", "The buffer's shared tile pool was released.");
		SlotMap->SetSlots({}, INDEX_NONE, 0, {});
		return;
	}

	Summary = MakeSummary(*Selected, Pool);

	TMap<int32, STmvMediaSlotMap::FOwnerInfo> Owners;
	for (const FTmvMediaMipBufferInfo& Buffer : Buffers)
	{
		if (Buffer.PoolId == Pool.PoolId && Buffer.OwnerId != INDEX_NONE)
		{
			Owners.Add(Buffer.OwnerId, { Buffer.FrameId, Buffer.MipLevel });
		}
	}
	SlotMap->SetSlots(MoveTemp(Pool.Slots), Selected->OwnerId, Pool.SlotBytes, MoveTemp(Owners));
}

void STmvMediaResidencyPane::RefreshOptions()
{
	// Rebuilt only when the buffers or their labels change, so an open dropdown isn't replaced under the cursor. A buffer
	// gets its frame with its first upload.
	bool bChanged = Options.Num() != Buffers.Num();
	for (int32 Index = 0; !bChanged && Index < Buffers.Num(); ++Index)
	{
		const FBufferOption& Option = *Options[Index];
		const FTmvMediaMipBufferInfo& Buffer = Buffers[Index];
		bChanged = Option.BufferId != Buffer.BufferId || Option.FrameId != Buffer.FrameId || Option.MipLevel != Buffer.MipLevel;
	}
	if (!bChanged)
	{
		return;
	}

	Options.Reset(Buffers.Num());
	for (const FTmvMediaMipBufferInfo& Buffer : Buffers)
	{
		const FText Frame = Buffer.FrameId != INDEX_NONE
			? FText::Format(LOCTEXT("OptionFrame", "Frame {0}"), Buffer.FrameId)
			: LOCTEXT("OptionNoFrame", "(no frame yet)");
		TSharedRef<FBufferOption> Option = MakeShared<FBufferOption>();
		Option->BufferId = Buffer.BufferId;
		Option->FrameId = Buffer.FrameId;
		Option->MipLevel = Buffer.MipLevel;
		Option->Label = FText::Format(LOCTEXT("OptionLabel", "{0}  -  mip {1}  -  {2}x{3} tiles  -  pool owner {4}"),
			Frame, Buffer.MipLevel, Buffer.NumTiles.X, Buffer.NumTiles.Y, Buffer.OwnerId);
		Options.Add(Option);
	}
	BufferCombo->RefreshOptions();
}

void STmvMediaResidencyPane::SelectBuffer()
{
	if (FindSelectedBuffer() || Buffers.IsEmpty())
	{
		return;
	}

	const FTmvMediaMipBufferInfo* Newest = UE::TmvMediaEditor::Residency::FindNewestBuffer(Buffers, SelectedMipLevel, TextureWidth);
	SelectedBufferId = Newest ? Newest->BufferId : Buffers[0].BufferId;
}

const FTmvMediaMipBufferInfo* STmvMediaResidencyPane::FindSelectedBuffer() const
{
	return Buffers.FindByPredicate([this](const FTmvMediaMipBufferInfo& InBuffer) { return InBuffer.BufferId == SelectedBufferId; });
}

FText STmvMediaResidencyPane::MakeSummary(const FTmvMediaMipBufferInfo& InBuffer, const FTmvMediaTilePoolInfo& InPool) const
{
	constexpr double BytesPerMB = 1024.0 * 1024.0;

	const FTmvMediaMipBufferOccupancy Occupancy = UE::TmvMediaEditor::Residency::ComputeOccupancy(InBuffer, InPool, Buffers);
	return FText::FromString(FString::Printf(
		TEXT("Shared pool: %d slots x %.2f MB = %.2f MB  |  this mip %d, rest of this frame %d, other frames %d (%d frames, %d owners)  |  %d visible, %d free  |  mip has %d tiles, grows to %d slots"),
		InPool.NumSlots, InPool.SlotBytes / BytesPerMB, InPool.AllocatedBytes / BytesPerMB,
		Occupancy.NumOwnSlots, Occupancy.NumSameFrameSlots, Occupancy.NumOtherFrameSlots, Occupancy.NumFrames, InPool.NumOwners,
		InPool.NumVisibleSlots, InPool.NumFreeSlots,
		InBuffer.NumTiles.X * InBuffer.NumTiles.Y, InBuffer.MaxSlots));
}

TSharedRef<SWidget> STmvMediaResidencyPane::OnGenerateBufferRow(TSharedPtr<FBufferOption> InOption) const
{
	return SNew(STextBlock).Text(InOption.IsValid() ? InOption->Label : FText::GetEmpty());
}

void STmvMediaResidencyPane::OnBufferSelectionChanged(TSharedPtr<FBufferOption> InOption, ESelectInfo::Type InSelectInfo)
{
	// Direct changes come from RefreshOptions, not from the user.
	if (InSelectInfo == ESelectInfo::Direct || !InOption.IsValid())
	{
		return;
	}

	SelectedBufferId = InOption->BufferId;
	const FTmvMediaMipBufferInfo* Selected = FindSelectedBuffer();
	SelectedMipLevel = Selected ? Selected->MipLevel : INDEX_NONE;
	Refresh();
}

FText STmvMediaResidencyPane::GetSelectedBufferLabel() const
{
	for (const TSharedPtr<FBufferOption>& Option : Options)
	{
		if (Option->BufferId == SelectedBufferId)
		{
			return Option->Label;
		}
	}
	return LOCTEXT("NoBufferSelected", "No virtualized mip buffer");
}

#undef LOCTEXT_NAMESPACE
