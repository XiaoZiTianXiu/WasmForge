// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PaletteEditor/MetaHumanCharacterPaletteEditorViewportClient.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "PreviewScene.h"

FMetaHumanCharacterPaletteViewportClient::FMetaHumanCharacterPaletteViewportClient(FEditorModeTools* InModeTools, FPreviewScene* InPreviewScene)
	: FEditorViewportClient{ InModeTools, InPreviewScene }
{
	// The real time override is required to make sure the world ticks while the viewport is not active
	// or this requires the user to interact with the viewport to get up to date lighting and textures
	AddRealtimeOverride(true, NSLOCTEXT("FMetaHumanCharacterPaletteViewportClient", "RealTimeOverride", "Real-time Override"));
	SetRealtime(true);
}

void FMetaHumanCharacterPaletteViewportClient::Tick(float InDeltaSeconds)
{
	FEditorViewportClient::Tick(InDeltaSeconds);

	if (!GIntraFrameDebuggingGameThread && GetPreviewScene() != nullptr)
	{
		GetPreviewScene()->GetWorld()->Tick(LEVELTICK_All, InDeltaSeconds);
	}
}

void FMetaHumanCharacterPaletteViewportClient::Draw(FViewport* InViewport, FCanvas* InCanvas)
{
	FEditorViewportClient::Draw(InViewport, InCanvas);

	if (!OverlayText.IsEmpty())
	{
		const float ViewportWidth = InViewport->GetSizeXY().X / InCanvas->GetDPIScale();
		const FTextSizingParameters Sizing(0.0f, 0.0f, FMath::Max(ViewportWidth - 40.0f, 1.0f), 0.0f, GEngine->GetLargeFont());
		TArray<FWrappedStringElement> Lines;
		FCanvasWordWrapper Wrapper;
		Wrapper.Execute(OverlayText.ToString(), Sizing, Lines, nullptr);

		double Y = 20.0;
		for (const FWrappedStringElement& Line : Lines)
		{
			FCanvasTextItem TextItem(FVector2D(ViewportWidth * 0.5f, Y), FText::FromString(Line.Value), GEngine->GetLargeFont(), FLinearColor(FColor(139, 0, 0)));
			TextItem.bCentreX = true;
			InCanvas->DrawItem(TextItem);
			Y += Line.LineExtent.Y;
		}
	}
}
