// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "SCommonUITreeGraphCanvas.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Layout/Clipping.h"
#include "Layout/Geometry.h"
#include "Layout/SlateRect.h"
#include "Math/Box2D.h"
#include "Math/UnrealMathUtility.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"

#define LOCTEXT_NAMESPACE "SCommonUITreeGraphWindow"

namespace CommonUITreeGraphCanvasPrivate
{
	// Graph units, so labels scale with the view and stay attached to their bodies.
	static constexpr float BodyRadius = 5.0f;
	static constexpr float StripeWidth = 4.0f;
	static constexpr float StripeRadius = 2.0f;
	static constexpr float TextInsetX = 12.0f;
	static constexpr float TextInsetY = 6.0f;
	static constexpr int32 NameFontSize = 12;
	static constexpr int32 SubtitleFontSize = 10;
	static constexpr int32 CaptionFontSize = 10;
	static constexpr float SelectedStrokeWidth = 2.0f;
	static constexpr float DefaultStrokeWidth = 1.0f;

	static constexpr float FocusRingInset = 5.0f;
	static constexpr float FocusRingRadius = 9.0f;
	static constexpr float FocusRingWidth = 3.5f;
	static constexpr float FocusCaptionGap = 20.0f;
	/** The caption names another widget, so it may run wider than the body. */
	static constexpr float FocusCaptionWidthFactor = 1.6f;

	static constexpr float ActiveRootRingInset = 11.0f;
	static constexpr float ActiveRootRingRadius = 15.0f;
	static constexpr float ActiveRootRingWidth = 3.0f;

	static constexpr float PulseInset = 3.0f;
	static constexpr float PulseRadius = 7.0f;
	static constexpr float PulseWidth = 2.0f;
	static constexpr float PulsePeakAlpha = 0.9f;

	/** Glyph origin matches CommonUITreeGraph::HitTestChevron: (NodeWidth - 18, NodeHeight / 2 - 6). */
	static constexpr float ChevronRightInset = 18.0f;
	static constexpr float ChevronGlyphSize = 12.0f;
	static constexpr float ChevronThickness = 1.6f;
	static constexpr float ChevronAlpha = 0.55f;
	/** Label width reserved beside the chevron, or beside the body edge on a leaf. */
	static constexpr float LabelReserveWithChevron = 26.0f;
	static constexpr float LabelReserveWithoutChevron = 8.0f;

	static constexpr float ConnectorThickness = 1.6f;
	static constexpr float DimAlpha = 0.22f;
	/** Dimmed less than the rest so a filter never hides focus. */
	static constexpr float DimFocusedAlpha = 0.6f;

	static constexpr float GridStep = 24.0f;
	/** Total cursor travel, in local pixels, past which a press is a pan rather than a click. */
	static constexpr float PanSlop = 3.0f;
	static const FVector2D MinimumDesiredSize(200.0, 200.0);
	static const FString NoSubtitle;

	/** Cull margin around a node rect covering its rings and focus caption; X is widened per paint. */
	static const FVector2f CullMargin(ActiveRootRingInset + ActiveRootRingWidth, FocusCaptionGap + CaptionFontSize + ActiveRootRingWidth);

	static FLinearColor FromHex(const TCHAR* Hex)
	{
		return FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
	}

	static const FLinearColor BackgroundColor = FromHex(TEXT("131313"));
	static const FLinearColor GridColor = FromHex(TEXT("1b1b1b"));
	static const FLinearColor ConnectorColor = FromHex(TEXT("4a4a4a"));
	static const FLinearColor ConnectorDimColor = FromHex(TEXT("2b2b2b"));
	static const FLinearColor SubtitleColor = FromHex(TEXT("8a8a8a"));
	static const FLinearColor ChevronColor = FromHex(TEXT("d0d0d0"));

	struct FStatePalette
	{
		const TCHAR* Stroke;
		const TCHAR* Fill;
		const TCHAR* Text;
	};

	static const FStatePalette& GetPalette(ECommonUITreeGraphNodeState State)
	{
		static const FStatePalette Deactivated{ TEXT("b04040"), TEXT("241a1a"), TEXT("9a9a9a") };
		static const FStatePalette ActivatedOutsideActiveRoot{ TEXT("c0a030"), TEXT("252013"), TEXT("cfc7a8") };
		static const FStatePalette Activated{ TEXT("8BC24A"), TEXT("1d2617"), TEXT("d0d0d0") };
		static const FStatePalette Leafmost{ TEXT("0070E0"), TEXT("152436"), TEXT("d6e4f2") };

		switch (State)
		{
		case ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot:
			return ActivatedOutsideActiveRoot;
		case ECommonUITreeGraphNodeState::Activated:
			return Activated;
		case ECommonUITreeGraphNodeState::Leafmost:
			return Leafmost;
		case ECommonUITreeGraphNodeState::Deactivated:
		default:
			return Deactivated;
		}
	}

	static FLinearColor WithAlpha(const FLinearColor& Color, float Alpha)
	{
		return Color.CopyWithNewOpacity(Color.A * Alpha);
	}

	/** Truncates Text to MaxWidth with an ellipsis, never below one character plus the ellipsis; MaxWidth <= 0 returns it whole. */
	static FString TruncateToWidth(const FString& Text, const FSlateFontInfo& Font, float MaxWidth, const FSlateFontMeasure& FontMeasure)
	{
		if (MaxWidth <= 0.0f || FontMeasure.Measure(Text, Font).X <= MaxWidth)
		{
			return Text;
		}

		static const FString Ellipsis(TEXT("\x2026"));
		const float EllipsisWidth = FontMeasure.Measure(Ellipsis, Font).X;
		const int32 Offset = FMath::Max(0, FMath::FloorToInt(MaxWidth - EllipsisWidth));
		int32 KeepChars = FMath::Clamp(FontMeasure.FindCharacterIndexAtOffset(Text, Font, Offset), 1, Text.Len());
		// FindCharacterIndexAtOffset names the glyph under the offset, which may straddle it.
		while (KeepChars > 1 && FontMeasure.Measure(Text.Left(KeepChars) + Ellipsis, Font).X > MaxWidth)
		{
			--KeepChars;
		}
		return Text.Left(KeepChars) + Ellipsis;
	}

	static FBox2f MakeCanvasBox(const FCommonUITreeGraphView& View, const FVector2f& GraphMin, const FVector2f& GraphMax)
	{
		return FBox2f(View.GraphToCanvas(GraphMin), View.GraphToCanvas(GraphMax));
	}

	/** Paint geometry for a graph-space rect; the layout transform carries the view scale. */
	static FPaintGeometry MakeGraphPaintGeometry(const FGeometry& AllottedGeometry, const FCommonUITreeGraphView& View, const FVector2f& GraphTopLeft, const FVector2f& GraphSize)
	{
		return AllottedGeometry.ToPaintGeometry(GraphSize, FSlateLayoutTransform(View.Scale, View.GraphToCanvas(GraphTopLeft)));
	}
}

SCommonUITreeGraphCanvas::FStateBrushSet::FStateBrushSet(ECommonUITreeGraphNodeState InState)
	: Body(SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Fill), CommonUITreeGraphCanvasPrivate::BodyRadius, SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Stroke), CommonUITreeGraphCanvasPrivate::DefaultStrokeWidth)
	, SelectedBody(SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Fill), CommonUITreeGraphCanvasPrivate::BodyRadius, SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Stroke), CommonUITreeGraphCanvasPrivate::SelectedStrokeWidth)
	, Pulse(FLinearColor::Transparent, CommonUITreeGraphCanvasPrivate::PulseRadius, SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Stroke), CommonUITreeGraphCanvasPrivate::PulseWidth)
	, Stroke(SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Stroke))
	, Fill(SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Fill))
	, Text(SCommonUITreeGraphCanvas::GetStateColor(InState, ECommonUITreeGraphColorRole::Text))
{
	// MakeBox ignores a brush's TintColor, so these brushes carry only the corner radius and stroke.
	// The stroke alpha follows the tint so dimming and the pulse fade take the stroke along.
	Body.OutlineSettings.bUseBrushTransparency = true;
	SelectedBody.OutlineSettings.bUseBrushTransparency = true;
	Pulse.OutlineSettings.bUseBrushTransparency = true;
}

SCommonUITreeGraphCanvas::SCommonUITreeGraphCanvas()
	: StripeBrush(FLinearColor::White, CommonUITreeGraphCanvasPrivate::StripeRadius)
	, FocusRingBrush(FLinearColor::Transparent, CommonUITreeGraphCanvasPrivate::FocusRingRadius, FocusRingColor, CommonUITreeGraphCanvasPrivate::FocusRingWidth)
	, ActiveRootRingBrush(FLinearColor::Transparent, CommonUITreeGraphCanvasPrivate::ActiveRootRingRadius, ActiveRootRingColor, CommonUITreeGraphCanvasPrivate::ActiveRootRingWidth)
{
	// Stroke-only rings drawn with a transparent tint. bUseBrushTransparency stays off so the stroke is
	// not culled, which also keeps the rings undimmed on filtered-out nodes.

	StateBrushes.Reserve(4);
	StateBrushes.Emplace(ECommonUITreeGraphNodeState::Deactivated);
	StateBrushes.Emplace(ECommonUITreeGraphNodeState::ActivatedOutsideActiveRoot);
	StateBrushes.Emplace(ECommonUITreeGraphNodeState::Activated);
	StateBrushes.Emplace(ECommonUITreeGraphNodeState::Leafmost);
}

void SCommonUITreeGraphCanvas::Construct(const FArguments& InArgs)
{
	OnNodeClicked = InArgs._OnNodeClicked;
	OnChevronClicked = InArgs._OnChevronClicked;
	OnBackgroundClicked = InArgs._OnBackgroundClicked;
	OnZoom = InArgs._OnZoom;
	OnPanned = InArgs._OnPanned;

	// A panned graph would otherwise draw over the legend and header that share its panel.
	SetClipping(EWidgetClipping::ClipToBounds);
}

void SCommonUITreeGraphCanvas::SetState(TSharedPtr<const FCommonUITreeGraphCanvasState> InState)
{
	State = MoveTemp(InState);
	Invalidate(EInvalidateWidgetReason::Paint);
}

TArray<FString> SCommonUITreeGraphCanvas::BuildSubtitles(const FCommonUITreeGraph& Graph, const FCommonUITreeGraphVisible& Visible, const FCommonUITreeGraphPrefs& Prefs)
{
	TArray<FString> Subtitles;
	Subtitles.Reserve(Visible.List.Num());

	TArray<FString> Parts;
	for (const FCommonUITreeGraphVisible::FEntry& Entry : Visible.List)
	{
		Parts.Reset();
		if (Graph.Nodes.IsValidIndex(Entry.Source))
		{
			const FCommonUITreeGraphNode& Node = Graph.Nodes[Entry.Source];
			if (Prefs.bShowLayer && Node.PaintLayer >= 0)
			{
				// An identifier, not a quantity: layer 1401 must not read as "1,401".
				Parts.Add(FText::Format(LOCTEXT("NodeSubtitleLayer", "Layer {0}"), FText::AsNumber(Node.PaintLayer, &FNumberFormattingOptions::DefaultNoGrouping())).ToString());
			}
			if (Prefs.bShowBindings && Node.NumBindings > 0)
			{
				Parts.Add(FText::Format(LOCTEXT("NodeSubtitleBindings", "{0} bindings"), Node.NumBindings).ToString());
			}
		}
		if (Entry.HiddenChildren > 0)
		{
			Parts.Add(FText::Format(LOCTEXT("NodeSubtitleHidden", "+{0} hidden"), Entry.HiddenChildren).ToString());
		}
		Subtitles.Add(FString::Join(Parts, TEXT("  |  ")));
	}
	return Subtitles;
}

FLinearColor SCommonUITreeGraphCanvas::GetStateColor(ECommonUITreeGraphNodeState NodeState, ECommonUITreeGraphColorRole Role)
{
	using namespace CommonUITreeGraphCanvasPrivate;

	const FStatePalette& Palette = GetPalette(NodeState);
	switch (Role)
	{
	case ECommonUITreeGraphColorRole::Fill:
		return FromHex(Palette.Fill);
	case ECommonUITreeGraphColorRole::Text:
		return FromHex(Palette.Text);
	case ECommonUITreeGraphColorRole::Stroke:
	default:
		return FromHex(Palette.Stroke);
	}
}

const FLinearColor SCommonUITreeGraphCanvas::FocusRingColor = CommonUITreeGraphCanvasPrivate::FromHex(TEXT("FF5FD8"));
const FLinearColor SCommonUITreeGraphCanvas::ActiveRootRingColor = CommonUITreeGraphCanvasPrivate::FromHex(TEXT("00D3C0"));

int32 SCommonUITreeGraphCanvas::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace CommonUITreeGraphCanvasPrivate;

	// Background, connectors, then the four node layers so every label sits above every body.
	constexpr int32 BackgroundLayer = 0;
	constexpr int32 ConnectorLayer = 2;
	constexpr int32 NodeLayer = 3;
	constexpr int32 LayerCount = 7;

	PaintBackground(AllottedGeometry, OutDrawElements, LayerId + BackgroundLayer);

	if (!State.IsValid() || !State->Visible.IsValid() || !State->Graph.IsValid())
	{
		return LayerId + LayerCount;
	}

	const FBox2f LocalClip(FVector2f::ZeroVector, AllottedGeometry.GetLocalSize());
	PaintConnectors(AllottedGeometry, OutDrawElements, LayerId + ConnectorLayer, LocalClip);

	// The caption may overhang the body past the ring margin; the extra half font size keeps its last glyph from being culled.
	const float CaptionOverhang = (FocusCaptionWidthFactor - 1.0f) * 0.5f * State->Prefs.NodeWidth + CaptionFontSize * 0.5f;
	const FVector2f NodeCullMargin(FMath::Max(CullMargin.X, CaptionOverhang), CullMargin.Y);

	const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	FNodeFonts Fonts;
	Fonts.Name = FCoreStyle::GetDefaultFontStyle("Bold", NameFontSize);
	Fonts.Subtitle = FCoreStyle::GetDefaultFontStyle("Regular", SubtitleFontSize);
	Fonts.Caption = FCoreStyle::GetDefaultFontStyle("Bold", CaptionFontSize);
	const TArray<FCommonUITreeGraphVisible::FEntry>& List = State->Visible->List;
	const TArray<FString>* Subtitles = State->Subtitles.Get();
	for (int32 Slot = 0; Slot < List.Num(); ++Slot)
	{
		const FCommonUITreeGraphVisible::FEntry& Entry = List[Slot];
		const FBox2f NodeRect = CommonUITreeGraph::MakeNodeRect(Entry, State->Prefs);
		if (!MakeCanvasBox(State->View, NodeRect.Min - NodeCullMargin, NodeRect.Max + NodeCullMargin).Intersect(LocalClip))
		{
			continue;
		}
		const FString& Subtitle = (Subtitles && Subtitles->IsValidIndex(Slot)) ? (*Subtitles)[Slot] : NoSubtitle;
		PaintNode(AllottedGeometry, OutDrawElements, LayerId + NodeLayer, Entry, Subtitle, Fonts, *FontMeasure);
	}

	return LayerId + LayerCount;
}

void SCommonUITreeGraphCanvas::PaintBackground(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId) const
{
	using namespace CommonUITreeGraphCanvasPrivate;

	const FVector2f LocalSize = AllottedGeometry.GetLocalSize();
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId,
		AllottedGeometry.ToPaintGeometry(),
		FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),
		ESlateDrawEffect::None,
		BackgroundColor);

	// The grid follows the pan but not the zoom, so it never collapses into a solid.
	const FVector2f Phase = State.IsValid()
		? FVector2f(FMath::Fmod(State->View.Offset.X, GridStep), FMath::Fmod(State->View.Offset.Y, GridStep))
		: FVector2f::ZeroVector;
	// One polyline per paint rather than one allocation per grid line: the jump from the end of one
	// line to the start of the next is drawn between transparent vertices, so only the lines show.
	TArray<FVector2f> Points;
	TArray<FLinearColor> Colors;
	const int32 LineCount = FMath::CeilToInt((LocalSize.X + LocalSize.Y) / GridStep) + 4;
	Points.Reserve(LineCount * 4);
	Colors.Reserve(LineCount * 4);
	const auto AddGridLine = [&Points, &Colors](const FVector2f& From, const FVector2f& To)
		{
			if (Points.Num() > 0)
			{
				const FVector2f PreviousEnd = Points.Last();
				Points.Add(PreviousEnd);
				Colors.Add(FLinearColor::Transparent);
				Points.Add(From);
				Colors.Add(FLinearColor::Transparent);
			}
			Points.Add(From);
			Colors.Add(GridColor);
			Points.Add(To);
			Colors.Add(GridColor);
		};
	for (float X = Phase.X - GridStep; X <= LocalSize.X; X += GridStep)
	{
		AddGridLine(FVector2f(X, 0.0f), FVector2f(X, LocalSize.Y));
	}
	for (float Y = Phase.Y - GridStep; Y <= LocalSize.Y; Y += GridStep)
	{
		AddGridLine(FVector2f(0.0f, Y), FVector2f(LocalSize.X, Y));
	}
	if (Points.Num() > 0)
	{
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), MoveTemp(Points), MoveTemp(Colors), ESlateDrawEffect::None, FLinearColor::White, false, 1.0f);
	}
}

void SCommonUITreeGraphCanvas::PaintConnectors(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FBox2f& LocalClip) const
{
	using namespace CommonUITreeGraphCanvasPrivate;

	const FCommonUITreeGraphPrefs& Prefs = State->Prefs;
	const FCommonUITreeGraphView& View = State->View;
	const FCommonUITreeGraphVisible& Visible = *State->Visible;
	const FCommonUITreeGraph& Graph = *State->Graph;
	const bool bHorizontal = Prefs.Orientation == ECommonUITreeGraphOrientation::LeftToRight;
	const bool bDimming = Prefs.bDimUnmatched && !State->FilterText.IsEmpty();
	const FPaintGeometry Identity = AllottedGeometry.ToPaintGeometry();
	const float Thickness = FMath::Max(1.0f, ConnectorThickness * View.Scale);

	for (const FCommonUITreeGraphVisible::FEntry& Child : Visible.List)
	{
		if (!Visible.List.IsValidIndex(Child.Parent))
		{
			continue;
		}
		const FCommonUITreeGraphVisible::FEntry& Parent = Visible.List[Child.Parent];

		FVector2f Start;
		FVector2f End;
		FVector2f StartControl;
		FVector2f EndControl;
		if (bHorizontal)
		{
			Start = FVector2f(Parent.X + Prefs.NodeWidth, Parent.Y + Prefs.NodeHeight * 0.5f);
			End = FVector2f(Child.X, Child.Y + Prefs.NodeHeight * 0.5f);
			const float ControlX = (End.X - Start.X) * Prefs.Curve;
			StartControl = FVector2f(Start.X + ControlX, Start.Y);
			EndControl = FVector2f(End.X - ControlX, End.Y);
		}
		else
		{
			Start = FVector2f(Parent.X + Prefs.NodeWidth * 0.5f, Parent.Y + Prefs.NodeHeight);
			End = FVector2f(Child.X + Prefs.NodeWidth * 0.5f, Child.Y);
			const float ControlY = (End.Y - Start.Y) * Prefs.Curve;
			StartControl = FVector2f(Start.X, Start.Y + ControlY);
			EndControl = FVector2f(End.X, End.Y - ControlY);
		}

		// A bezier stays inside the hull of its control points, so their box is a safe cull test.
		FBox2f Hull(ForceInit);
		Hull += Start;
		Hull += End;
		Hull += StartControl;
		Hull += EndControl;
		if (!MakeCanvasBox(View, Hull.Min, Hull.Max).Intersect(LocalClip))
		{
			continue;
		}

		const bool bDimmed = bDimming
			&& Graph.Nodes.IsValidIndex(Child.Source)
			&& !CommonUITreeGraph::MatchesFilter(Graph.Nodes[Child.Source].WidgetName, State->FilterText);

		FSlateDrawElement::MakeCubicBezierSpline(
			OutDrawElements,
			LayerId,
			Identity,
			View.GraphToCanvas(Start),
			View.GraphToCanvas(StartControl),
			View.GraphToCanvas(EndControl),
			View.GraphToCanvas(End),
			Thickness,
			ESlateDrawEffect::None,
			bDimmed ? ConnectorDimColor : ConnectorColor);
	}
}

void SCommonUITreeGraphCanvas::PaintNode(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FCommonUITreeGraphVisible::FEntry& Entry, const FString& Subtitle, const FNodeFonts& Fonts, const FSlateFontMeasure& FontMeasure) const
{
	using namespace CommonUITreeGraphCanvasPrivate;

	const FCommonUITreeGraph& Graph = *State->Graph;
	if (!Graph.Nodes.IsValidIndex(Entry.Source))
	{
		return;
	}
	const FCommonUITreeGraphNode& Node = Graph.Nodes[Entry.Source];
	const FCommonUITreeGraphPrefs& Prefs = State->Prefs;
	const FCommonUITreeGraphView& View = State->View;
	const FVector2f TopLeft(Entry.X, Entry.Y);
	const FVector2f Size(Prefs.NodeWidth, Prefs.NodeHeight);
	const FStateBrushSet& Brushes = StateBrushes[FMath::Clamp(static_cast<int32>(Node.State), 0, StateBrushes.Num() - 1)];
	const FLinearColor& Stroke = Brushes.Stroke;

	const bool bMatchesFilter = !Prefs.bDimUnmatched
		|| State->FilterText.IsEmpty()
		|| CommonUITreeGraph::MatchesFilter(Node.WidgetName, State->FilterText);
	const float Alpha = bMatchesFilter ? 1.0f : (Node.bOwnsFocus ? DimFocusedAlpha : DimAlpha);
	// The tint is the rounded box's fill; the brush's own color is not multiplied in (see FStateBrushSet).
	const FLinearColor Fill = WithAlpha(Brushes.Fill, Alpha);

	const int32 BodyLayer = LayerId;
	const int32 RingLayer = LayerId + 1;
	const int32 LabelLayer = LayerId + 2;
	const int32 ChevronLayer = LayerId + 3;

	const float FreshAlpha = State->ChangeTracker.IsValid() ? State->ChangeTracker->GetFreshAlpha(Entry.Source, State->Now) : 0.0f;
	if (FreshAlpha > 0.0f)
	{
		// The body covers all but the PulseInset halo, which reads as a glow on the dark background.
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			BodyLayer,
			MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft - FVector2f(PulseInset, PulseInset), Size + FVector2f(PulseInset * 2.0f, PulseInset * 2.0f)),
			&Brushes.Pulse,
			ESlateDrawEffect::None,
			WithAlpha(Stroke, PulsePeakAlpha * FreshAlpha * Alpha));
	}

	const bool bSelected = !State->SelectedKey.IsEmpty() && Node.Key == State->SelectedKey;
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		BodyLayer,
		MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft, Size),
		bSelected ? &Brushes.SelectedBody : &Brushes.Body,
		ESlateDrawEffect::None,
		Fill);

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		RingLayer,
		MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft, FVector2f(StripeWidth, Size.Y)),
		&StripeBrush,
		ESlateDrawEffect::None,
		WithAlpha(Stroke, Alpha));

	if (Node.bIsActiveRootNode)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			RingLayer,
			MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft - FVector2f(ActiveRootRingInset, ActiveRootRingInset), Size + FVector2f(ActiveRootRingInset * 2.0f, ActiveRootRingInset * 2.0f)),
			&ActiveRootRingBrush,
			ESlateDrawEffect::None,
			FLinearColor::Transparent);
	}

	const FSlateFontInfo& NameFont = Fonts.Name;
	const FSlateFontInfo& SubtitleFont = Fonts.Subtitle;

	const float LabelMaxWidth = Size.X - TextInsetX - (Entry.bHasChildren ? LabelReserveWithChevron : LabelReserveWithoutChevron);
	const FString NameText = TruncateToWidth(Node.WidgetName, NameFont, LabelMaxWidth, FontMeasure);
	const FVector2f NameSize(FontMeasure.Measure(NameText, NameFont));
	const FLinearColor TextColor = WithAlpha(Brushes.Text, Alpha);

	FString SubtitleText;
	FVector2f SubtitleSize(ForceInit);
	if (!Subtitle.IsEmpty())
	{
		SubtitleText = TruncateToWidth(Subtitle, SubtitleFont, LabelMaxWidth, FontMeasure);
		SubtitleSize = FVector2f(FontMeasure.Measure(SubtitleText, SubtitleFont));
	}

	// A node too short for two rows keeps its name and drops the subtitle rather than spilling past the body.
	const bool bShowSubtitle = !SubtitleText.IsEmpty() && TextInsetY + NameSize.Y + SubtitleSize.Y <= Size.Y - TextInsetY;
	if (bShowSubtitle)
	{
		const float NameTop = TextInsetY;
		const float SubtitleTop = Size.Y - TextInsetY - SubtitleSize.Y;

		FSlateDrawElement::MakeText(
			OutDrawElements,
			LabelLayer,
			MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft + FVector2f(TextInsetX, NameTop), NameSize),
			NameText,
			NameFont,
			ESlateDrawEffect::None,
			TextColor);
		FSlateDrawElement::MakeText(
			OutDrawElements,
			LabelLayer,
			MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft + FVector2f(TextInsetX, SubtitleTop), SubtitleSize),
			SubtitleText,
			SubtitleFont,
			ESlateDrawEffect::None,
			WithAlpha(SubtitleColor, Alpha));
	}
	else
	{
		FSlateDrawElement::MakeText(
			OutDrawElements,
			LabelLayer,
			MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft + FVector2f(TextInsetX, (Size.Y - NameSize.Y) * 0.5f), NameSize),
			NameText,
			NameFont,
			ESlateDrawEffect::None,
			TextColor);
	}

	// Drawn after the body, stripe, pulse and root ring so it is the mark that wins on a dense graph.
	if (Node.bOwnsFocus)
	{
		FSlateDrawElement::MakeBox(
			OutDrawElements,
			RingLayer,
			MakeGraphPaintGeometry(AllottedGeometry, View, TopLeft - FVector2f(FocusRingInset, FocusRingInset), Size + FVector2f(FocusRingInset * 2.0f, FocusRingInset * 2.0f)),
			&FocusRingBrush,
			ESlateDrawEffect::None,
			FLinearColor::Transparent);

		if (!Node.FocusCaption.IsEmpty())
		{
			const FSlateFontInfo& CaptionFont = Fonts.Caption;
			const FString CaptionText = TruncateToWidth(Node.FocusCaption, CaptionFont, Size.X * FocusCaptionWidthFactor, FontMeasure);
			const FVector2f CaptionSize(FontMeasure.Measure(CaptionText, CaptionFont));
			const FVector2f CaptionTopLeft(
				TopLeft.X + (Size.X - CaptionSize.X) * 0.5f,
				TopLeft.Y + Size.Y + FocusCaptionGap - CaptionSize.Y * 0.5f);
			FSlateDrawElement::MakeText(
				OutDrawElements,
				LabelLayer,
				MakeGraphPaintGeometry(AllottedGeometry, View, CaptionTopLeft, CaptionSize),
				CaptionText,
				CaptionFont,
				ESlateDrawEffect::None,
				WithAlpha(FocusRingColor, Alpha));
		}
	}

	if (Entry.bHasChildren)
	{
		const FVector2f GlyphOrigin(TopLeft.X + Size.X - ChevronRightInset, TopLeft.Y + Size.Y * 0.5f - ChevronGlyphSize * 0.5f);
		const bool bOpen = !Entry.bCollapsed;
		TArray<FVector2f> Points;
		Points.Reserve(3);
		if (bOpen)
		{
			Points.Add(View.GraphToCanvas(GlyphOrigin + FVector2f(1.0f, 4.0f)));
			Points.Add(View.GraphToCanvas(GlyphOrigin + FVector2f(6.0f, 9.0f)));
			Points.Add(View.GraphToCanvas(GlyphOrigin + FVector2f(11.0f, 4.0f)));
		}
		else
		{
			Points.Add(View.GraphToCanvas(GlyphOrigin + FVector2f(4.0f, 1.0f)));
			Points.Add(View.GraphToCanvas(GlyphOrigin + FVector2f(9.0f, 6.0f)));
			Points.Add(View.GraphToCanvas(GlyphOrigin + FVector2f(4.0f, 11.0f)));
		}
		FSlateDrawElement::MakeLines(
			OutDrawElements,
			ChevronLayer,
			AllottedGeometry.ToPaintGeometry(),
			MoveTemp(Points),
			ESlateDrawEffect::None,
			WithAlpha(ChevronColor, ChevronAlpha * Alpha),
			true,
			FMath::Max(1.0f, ChevronThickness * View.Scale));
	}
}

FVector2D SCommonUITreeGraphCanvas::ComputeDesiredSize(float) const
{
	// The splitter sizes the canvas; the minimum only keeps it from collapsing in an empty layout.
	return CommonUITreeGraphCanvasPrivate::MinimumDesiredSize;
}

FReply SCommonUITreeGraphCanvas::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FKey Button = MouseEvent.GetEffectingButton();
	if (Button != EKeys::LeftMouseButton && Button != EKeys::MiddleMouseButton)
	{
		return FReply::Unhandled();
	}

	// A second pan button mid-drag must not restart the press, or the release would be dropped.
	if (bIsPanning)
	{
		return FReply::Handled();
	}

	// Cleared on press: a drag ending outside the widget never delivers its release here.
	bIsPanning = true;
	bDidPan = false;
	PanButton = Button;
	PanStartLocal = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	LastPanLocal = PanStartLocal;
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SCommonUITreeGraphCanvas::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	// A fast second press arrives as a double-click rather than a button-down; it still has to start
	// a click, or every other click on a chevron or node is dropped.
	return OnMouseButtonDown(MyGeometry, MouseEvent);
}

FReply SCommonUITreeGraphCanvas::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bIsPanning)
	{
		return FReply::Unhandled();
	}

	const FVector2f Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const FVector2f Travel = Local - PanStartLocal;
	if (FMath::Abs(Travel.X) + FMath::Abs(Travel.Y) > CommonUITreeGraphCanvasPrivate::PanSlop)
	{
		bDidPan = true;
	}

	const FVector2f Delta = Local - LastPanLocal;
	LastPanLocal = Local;
	if (!Delta.IsNearlyZero())
	{
		OnPanned.ExecuteIfBound(Delta);
	}
	return FReply::Handled();
}

FReply SCommonUITreeGraphCanvas::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!bIsPanning || MouseEvent.GetEffectingButton() != PanButton)
	{
		return FReply::Unhandled();
	}

	bIsPanning = false;
	if (!bDidPan)
	{
		ResolveClick(MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()));
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SCommonUITreeGraphCanvas::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2f Local = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	OnZoom.ExecuteIfBound(Local, MouseEvent.GetWheelDelta());
	return FReply::Handled();
}

void SCommonUITreeGraphCanvas::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	SLeafWidget::OnMouseCaptureLost(CaptureLostEvent);
	bIsPanning = false;
	bDidPan = false;
}

TOptional<EMouseCursor::Type> SCommonUITreeGraphCanvas::GetCursor() const
{
	return bIsPanning ? EMouseCursor::GrabHandClosed : EMouseCursor::GrabHand;
}

void SCommonUITreeGraphCanvas::ResolveClick(const FVector2f& LocalPoint) const
{
	if (!State.IsValid() || !State->Visible.IsValid())
	{
		OnBackgroundClicked.ExecuteIfBound();
		return;
	}

	const FVector2f GraphPoint = State->View.CanvasToGraph(LocalPoint);
	const int32 Slot = CommonUITreeGraph::HitTestNode(*State->Visible, State->Prefs, GraphPoint);
	if (Slot == INDEX_NONE)
	{
		OnBackgroundClicked.ExecuteIfBound();
	}
	else if (CommonUITreeGraph::HitTestChevron(State->Visible->List[Slot], State->Prefs, GraphPoint))
	{
		OnChevronClicked.ExecuteIfBound(Slot);
	}
	else
	{
		OnNodeClicked.ExecuteIfBound(Slot);
	}
}

#undef LOCTEXT_NAMESPACE
