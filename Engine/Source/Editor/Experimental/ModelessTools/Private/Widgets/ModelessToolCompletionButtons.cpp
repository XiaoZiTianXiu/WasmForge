// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/ModelessToolCompletionButtons.h"

#include "InteractiveToolsContext.h"
#include "ModelessToolsStyle.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "ModelessToolCompletionButtons"

namespace UE::ModelessTools
{

/**
 * Direct mirror of FMeshTerrainModeToolkit::MakeToolShutdownButtons (see
 * MeshTerrainModeToolkit.cpp:2247-2307). The button style and SVG brushes are
 * duplicates registered on FModelessToolsStyle since the mesh-terrain plugin
 * style set is not reachable from engine code -- if a future merge unifies
 * them, the names ("Modeless.ToolShutdown.*") map onto mesh terrain's
 * ("MeshTerrainMode.DetailsViewToolShutdown" / "ToolShutdown.*") cleanly.
 */
TSharedRef<SWidget> MakeToolCompletionButtons(TWeakObjectPtr<UInteractiveToolsContext> WeakContext)
{
	auto AcceptVisibility = [WeakContext]()
	{
		const UInteractiveToolsContext* Ctx = WeakContext.Get();
		return (Ctx && Ctx->ActiveToolHasAccept(EToolSide::Mouse))
			? EVisibility::Visible : EVisibility::Collapsed;
	};
	auto AcceptEnabled = [WeakContext]()
	{
		const UInteractiveToolsContext* Ctx = WeakContext.Get();
		return Ctx && Ctx->CanAcceptActiveTool(EToolSide::Mouse);
	};
	auto CancelEnabled = [WeakContext]()
	{
		const UInteractiveToolsContext* Ctx = WeakContext.Get();
		return Ctx && Ctx->CanCancelActiveTool(EToolSide::Mouse);
	};
	auto CompleteVisibility = [WeakContext]()
	{
		const UInteractiveToolsContext* Ctx = WeakContext.Get();
		return (Ctx && Ctx->CanCompleteActiveTool(EToolSide::Mouse))
			? EVisibility::Visible : EVisibility::Collapsed;
	};
	auto CompleteEnabled = [WeakContext]()
	{
		const UInteractiveToolsContext* Ctx = WeakContext.Get();
		return Ctx && Ctx->CanCompleteActiveTool(EToolSide::Mouse);
	};

	auto OnAcceptCancelClicked = [WeakContext](bool bAccept)
	{
		if (UInteractiveToolsContext* Ctx = WeakContext.Get())
		{
			Ctx->EndTool(EToolSide::Mouse, bAccept ? EToolShutdownType::Accept : EToolShutdownType::Cancel);
		}
		return FReply::Handled();
	};
	auto OnCompleteClicked = [WeakContext]()
	{
		if (UInteractiveToolsContext* Ctx = WeakContext.Get())
		{
			Ctx->EndTool(EToolSide::Mouse, EToolShutdownType::Completed);
		}
		return FReply::Handled();
	};

	const FButtonStyle& ButtonStyle =
		FModelessToolsStyle::Get()->GetWidgetStyle<FButtonStyle>("Modeless.ToolShutdown.ButtonStyle");

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.HAlign(HAlign_Left)
			[
				/** Accept */
				SNew(SButton)
				.ToolTipText(LOCTEXT("AcceptTooltip", "Accept"))
				.OnClicked_Lambda([OnAcceptCancelClicked]() { return OnAcceptCancelClicked(true); })
				.IsEnabled_Lambda(AcceptEnabled)
				.Visibility_Lambda(AcceptVisibility)
				.ButtonStyle(&ButtonStyle)
				[
					SNew(SImage)
					.Image_Lambda([AcceptEnabled]()
					{
						return AcceptEnabled() ? FModelessToolsStyle::GetBrush("Modeless.ToolShutdown.Accept")
							: FModelessToolsStyle::GetBrush("Modeless.ToolShutdown.AcceptDisabled");
					})
					.DesiredSizeOverride(FVector2D(20, 20))
				]
			]
			+ SHorizontalBox::Slot()
			.HAlign(HAlign_Right)
			.Padding(8.f, 0.f, 4.f, 0.f)
			[
				/** Cancel */
				SNew(SButton)
				.ToolTipText(LOCTEXT("CancelTooltip", "Cancel"))
				.HAlign(HAlign_Center)
				.OnClicked_Lambda([OnAcceptCancelClicked]() { return OnAcceptCancelClicked(false); })
				.IsEnabled_Lambda(CancelEnabled)
				.Visibility_Lambda(AcceptVisibility)
				.ContentPadding(FMargin(2.f))
				.ButtonStyle(&ButtonStyle)
				[
					SNew(SImage)
					.Image(FModelessToolsStyle::GetBrush("Modeless.ToolShutdown.Cancel"))
					.DesiredSizeOverride(FVector2D(20, 20))
				]
			]
			+ SHorizontalBox::Slot()
			.HAlign(HAlign_Right)
			.Padding(8.f, 0.f, 4.f, 0.f)
			[
				/** Complete */
				SNew(SButton)
				.ToolTipText(LOCTEXT("CompleteTooltip", "Complete"))
				.OnClicked_Lambda([OnCompleteClicked]() { return OnCompleteClicked(); })
				.IsEnabled_Lambda(CompleteEnabled)
				.Visibility_Lambda(CompleteVisibility)
				.ButtonStyle(&ButtonStyle)
				[
					SNew(SImage)
					.Image(FModelessToolsStyle::GetBrush("Modeless.ToolShutdown.Accept"))
					.DesiredSizeOverride(FVector2D(20, 20))
				]
			]
		];
}

} // namespace UE::ModelessTools

#undef LOCTEXT_NAMESPACE
