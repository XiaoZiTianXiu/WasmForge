// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SUnrealCanvasGraphBackdrop.h"

#include "Engine/Texture2D.h"
#include "GraphEditor.h"
#include "SGraphPanel.h"
#include "Styling/AppStyle.h"
#include "TextureResource.h"

void SUnrealCanvasGraphBackdrop::Construct(const FArguments& InArgs)
{
	// Nothing here is interactive, and everything below it is: a backdrop that swallowed a click
	// would break marquee-select and node dragging on the graph sitting on top of it.
	SetVisibility(EVisibility::HitTestInvisible);

	// The grid is deliberately drawn wider than the widget (a whole cell past each edge, so the
	// pattern's phase can be anchored to the graph's origin rather than to this widget's corner), and
	// this is what keeps that overdraw inside the panel.
	SetClipping(EWidgetClipping::ClipToBounds);

	// The cell texture is rebuilt on zoom changes, and Tick runs at the top of this widget's own
	// Paint, so the grid is never a frame behind the nodes it sits under.
	SetCanTick(true);
}

void SUnrealCanvasGraphBackdrop::SetSurface(
	const TSharedPtr<SGraphEditor>& InGraphEditor,
	const FUnrealCanvasSurfaceStyle& InStyle,
	float InDotGap,
	float InDotRadius)
{
	GraphEditorWeak = InGraphEditor;
	Style = InStyle;

	// A changed grid invalidates every cached cell, since the cell texture encodes the dot's share of
	// the cell. Cheap to notice here and impossible to notice later.
	if (!FMath::IsNearlyEqual(DotGap, InDotGap) || !FMath::IsNearlyEqual(DotRadius, InDotRadius))
	{
		CellTextures.Reset();
		BrushCellPixels = 0;
	}

	DotGap = InDotGap;
	DotRadius = InDotRadius;
	bHasSurface = InGraphEditor.IsValid() && DotGap > 0.f;

	Invalidate(EInvalidateWidgetReason::Paint);
}

void SUnrealCanvasGraphBackdrop::ClearSurface()
{
	GraphEditorWeak.Reset();
	bHasSurface = false;
	BrushCellPixels = 0;
	Invalidate(EInvalidateWidgetReason::Paint);
}

SGraphPanel* SUnrealCanvasGraphBackdrop::ResolvePanel() const
{
	const TSharedPtr<SGraphEditor> GraphEditor = GraphEditorWeak.Pin();
	return GraphEditor.IsValid() ? GraphEditor->GetGraphPanel() : nullptr;
}

int32 SUnrealCanvasGraphBackdrop::CurrentCellPixels() const
{
	const SGraphPanel* Panel = ResolvePanel();
	if (!bHasSurface || !Panel)
	{
		return 0;
	}

	// Rounded to whole pixels so the texture lands on the pixel grid: a fractional cell would be
	// resampled every tile and turn crisp dots into a grey haze.
	const int32 Cell = FMath::RoundToInt(DotGap * Panel->GetZoomAmount());
	return (Cell >= MinCellPixels && Cell <= MaxCellPixels) ? Cell : 0;
}

UTexture2D* SUnrealCanvasGraphBackdrop::GetOrCreateCellTexture(int32 CellPixels) const
{
	if (const TStrongObjectPtr<UTexture2D>* Existing = CellTextures.Find(CellPixels))
	{
		return Existing->Get();
	}

	UTexture2D* Texture = UTexture2D::CreateTransient(CellPixels, CellPixels, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}

	// A coverage mask, not a picture: the RGB is white and the tint supplies the colour, so there is
	// no gamma curve to apply and SRGB would only darken the anti-aliased rim.
	Texture->SRGB = false;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Wrap;
	Texture->AddressY = TA_Wrap;
	Texture->NeverStream = true;

	// The dot keeps its authored share of the cell (radius / gap), which is what makes a dot at 4x
	// zoom look like the same dot rather than a blob -- and it is the same ratio the web scales by.
	const float Radius = CellPixels * (DotRadius / DotGap);

	uint8* Pixels = static_cast<uint8*>(
		Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));

	for (int32 Y = 0; Y < CellPixels; ++Y)
	{
		for (int32 X = 0; X < CellPixels; ++X)
		{
			// The dot sits on the cell's CORNERS, split across all four of them, so tiling reassembles
			// whole dots at multiples of the gap from the graph's origin. Centring it instead would
			// lay down the same-looking lattice half a gap out of step with the nodes' snap grid --
			// which is exactly the misalignment nobody notices until they are aligning something.
			const float DX = FMath::Min(X + 0.5f, CellPixels - (X + 0.5f));
			const float DY = FMath::Min(Y + 0.5f, CellPixels - (Y + 0.5f));
			const float Distance = FMath::Sqrt(DX * DX + DY * DY);

			// One pixel of coverage ramp: enough to anti-alias a dot that is often only two or three
			// pixels across, where a hard cut-off reads as a square.
			const float Coverage = FMath::Clamp(Radius + 0.5f - Distance, 0.f, 1.f);

			uint8* Texel = Pixels + (static_cast<int64>(Y) * CellPixels + X) * 4;
			Texel[0] = 255; // B
			Texel[1] = 255; // G
			Texel[2] = 255; // R
			Texel[3] = static_cast<uint8>(FMath::RoundToInt(Coverage * 255.f));
		}
	}

	Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
	Texture->UpdateResource();

	CellTextures.Add(CellPixels, TStrongObjectPtr<UTexture2D>(Texture));
	return Texture;
}

void SUnrealCanvasGraphBackdrop::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	const int32 Cell = CurrentCellPixels();
	if (Cell == BrushCellPixels)
	{
		return;
	}

	BrushCellPixels = 0;
	if (Cell == 0)
	{
		DotBrush.SetResourceObject(nullptr);
		return;
	}

	UTexture2D* Texture = GetOrCreateCellTexture(Cell);
	if (!Texture)
	{
		return;
	}

	DotBrush.SetResourceObject(Texture);
	DotBrush.ImageSize = FVector2f(Cell, Cell);
	DotBrush.DrawAs = ESlateBrushDrawType::Image;
	DotBrush.Tiling = ESlateBrushTileType::Both;
	BrushCellPixels = Cell;
}

int32 SUnrealCanvasGraphBackdrop::OnPaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	if (!bHasSurface)
	{
		// The Engine's own backdrop is still switched on in this case, so painting nothing is what
		// leaves a working graph rather than a black rectangle.
		return LayerId;
	}

	const FSlateBrush* Fill = FAppStyle::GetBrush("WhiteBrush");
	FSlateDrawElement::MakeBox(
		OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Fill, ESlateDrawEffect::None, Style.Background);

	SGraphPanel* Panel = ResolvePanel();
	if (BrushCellPixels == 0 || !Panel)
	{
		return LayerId + 1;
	}

	// Where graph (0,0) lands in this widget's local space. Taken from the PANEL's geometry rather
	// than assumed to be this widget's corner: the two are siblings in an overlay today, and an
	// assumption like that fails silently -- as a grid that is a few pixels out of step with the
	// nodes -- the moment anything is put above the graph.
	const FVector2f MyOrigin = AllottedGeometry.GetAbsolutePosition();
	const FVector2f PanelOrigin = Panel->GetTickSpaceGeometry().GetAbsolutePosition();
	const FVector2f PanelLocal = (PanelOrigin - MyOrigin) / AllottedGeometry.Scale;

	const float Zoom = Panel->GetZoomAmount();
	const FVector2f ViewOffset(Panel->GetViewOffset());
	const FVector2f GraphOrigin = PanelLocal - ViewOffset * Zoom;

	const float Cell = static_cast<float>(BrushCellPixels);
	auto PhaseOf = [Cell](float Coordinate)
	{
		// Fmod keeps the sign of its argument, and the origin is off-screen negative for most of any
		// real canvas -- so the tile would start on the wrong side of it half the time.
		const float Phase = FMath::Fmod(Coordinate, Cell);
		return FMath::RoundToFloat(Phase < 0.f ? Phase + Cell : Phase);
	};

	// One cell back from the phase, so the tile whose dot sits just off the top-left corner still
	// paints its share. The clipping set in Construct is what keeps that overdraw inside the panel.
	const FVector2f TileStart(PhaseOf(GraphOrigin.X) - Cell, PhaseOf(GraphOrigin.Y) - Cell);
	const FVector2f TileSize = AllottedGeometry.GetLocalSize() - TileStart;

	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId + 1,
		AllottedGeometry.ToPaintGeometry(TileSize, FSlateLayoutTransform(TileStart)),
		&DotBrush,
		ESlateDrawEffect::None,
		Style.DotColor);

	return LayerId + 2;
}
