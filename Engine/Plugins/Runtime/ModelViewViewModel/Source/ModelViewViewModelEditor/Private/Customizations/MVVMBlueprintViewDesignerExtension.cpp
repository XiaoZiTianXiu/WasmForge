// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Customizations/MVVMBlueprintViewDesignerExtension.h"

#include "Editor.h"
#include "Extensions/MVVMBlueprintViewExtension.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "MVVMEditorSubsystem.h"
#include "MVVMWidgetBlueprintExtension_View.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Styling/StyleColors.h"
#include "WidgetBlueprintExtension.h"

#define LOCTEXT_NAMESPACE "MVVMBlueprintViewDesignerExtension"

namespace UE::MVVM
{
TSharedRef<FDesignerExtension> FBlueprintViewDesignerExtensionFactory::CreateDesignerExtension() const
{
	return StaticCastSharedRef<FBlueprintViewDesignerExtension>(MakeShared<FBlueprintViewDesignerExtension>());
}

void FBlueprintViewDesignerExtension::PreviewContentChanged(TSharedRef<SWidget> NewContent)
{
	const UWidgetBlueprint* WidgetBlueprint = Blueprint.Get();

	if (UMVVMWidgetBlueprintExtension_View* ExtensionView = WidgetBlueprint ? UWidgetBlueprintExtension::GetExtension<UMVVMWidgetBlueprintExtension_View>(WidgetBlueprint) : nullptr)
	{
		for (UMVVMBlueprintViewExtension* BlueprintViewExtension : ExtensionView->GetAllBlueprintExtensions())
		{
			if (ensure(BlueprintViewExtension))
			{
				BlueprintViewExtension->OnPreviewContentChanged(NewContent);
			}
		}
	}
}

void FBlueprintViewDesignerExtension::Paint(const TSet<FWidgetReference>& Selection, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId) const
{
	// Visual cue that the View Bindings panel's design-time preview is active for this WBP.
	// Mirrors the engine's SIMULATING / RECORDING / SELECTED overlay (UMGEditor.DesignerMessageBorder
	// brush + Graph.SimulatingText font), tinted AccentBlue. Tuned quieter than the animation overlay
	// (border alpha 0.6, smaller font, tighter padding) because designers will often leave preview on.
	// Label sits bottom-left rather than top-right (engine convention) so it clears the always-visible
	// designer toolbar; SIMULATING / RECORDING hide that toolbar so the engine overlay can stay up top.
	const UWidgetBlueprint* WidgetBlueprint = Blueprint.Get();
	if (!WidgetBlueprint || !GEditor)
	{
		return;
	}
	UMVVMEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UMVVMEditorSubsystem>();
	if (!Subsystem || !Subsystem->IsBlueprintPreviewActive(WidgetBlueprint))
	{
		return;
	}

	const float BorderAlpha = 0.6f;
	const float LabelFontSize = 14.0f;
	const float LabelPadding = 12.0f;
	const float LabelExtraOffsetX = 10.0f;
	const float LabelExtraOffsetY = 5.0f;

	FLinearColor BorderColor = FStyleColors::AccentBlue.GetSpecifiedColor();
	BorderColor.A *= BorderAlpha;
	FLinearColor LabelColor = FStyleColors::AccentBlue.GetSpecifiedColor();

	const FSlateBrush* BorderBrush = FAppStyle::GetBrush(TEXT("UMGEditor.DesignerMessageBorder"));
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId,
		AllottedGeometry.ToPaintGeometry(),
		BorderBrush,
		ESlateDrawEffect::None,
		BorderColor);

	const FText LabelText = Subsystem->IsPreviewStale(WidgetBlueprint)
		? LOCTEXT("PreviewingViewBindingsStale", "PREVIEWING: VIEW BINDINGS (COMPILE TO REFRESH)")
		: LOCTEXT("PreviewingViewBindings", "PREVIEWING: VIEW BINDINGS");
	const FTextBlockStyle& LabelStyle = FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("Graph.SimulatingText");
	FSlateFontInfo LabelFont = LabelStyle.Font;
	LabelFont.Size = LabelFontSize;

	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D LabelSize = FontMeasure->Measure(LabelText, LabelFont);
	const FVector2D LocalSize = AllottedGeometry.GetLocalSize();
	const FVector2D LabelPos(LabelPadding + LabelExtraOffsetX, LocalSize.Y - LabelSize.Y - LabelPadding - LabelExtraOffsetY);

	FSlateDrawElement::MakeText(
		OutDrawElements,
		LayerId + 1,
		AllottedGeometry.ToOffsetPaintGeometry(LabelPos),
		LabelText,
		LabelFont,
		ESlateDrawEffect::None,
		LabelColor);
}
}

#undef LOCTEXT_NAMESPACE
