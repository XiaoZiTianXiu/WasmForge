// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "STmvMediaMipPyramid.h"

#include "BatchedElements.h"
#include "InputCoreTypes.h"
#include "MediaTexture.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHIResourceUtils.h"
#include "RHIStaticStates.h"
#include "RenderDeferredCleanup.h"
#include "RenderGraphBuilder.h"
#include "Rendering/DrawElements.h"
#include "Rendering/RenderingCommon.h"
#include "RenderingThread.h"
#include "ShaderParameterMacros.h"
#include "Styling/AppStyle.h"
#include "Texture2DPreview.h"
#include "TextureResource.h"
#include "Widgets/Input/SSegmentedControl.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "STmvMediaMipPyramid"

namespace UE::TmvMediaEditor::MipPyramid::Private
{
	static FSimpleElementVertex MakeVertex(const FVector2f& InPosition, const FVector2f& InTextureCoordinate)
	{
		return FSimpleElementVertex(FVector4f(InPosition.X, InPosition.Y, 0.0f, 1.0f), InTextureCoordinate, FLinearColor::White, FColor(0));
	}

	/**
	 * Draws one mip of a texture into the Slate output during Slate's own pass, with the shader the texture editor uses to
	 * show a single mip: no copy of the texture, no render target of its own and no material.
	 */
	class FMipDrawElement : public ICustomSlateElement
	{
	public:
		explicit FMipDrawElement(int32 InMipLevel)
			: BilinearParameters(MakePreviewParameters(InMipLevel, /*bInUsePointSampling*/ false))
			, PointParameters(MakePreviewParameters(InMipLevel, /*bInUsePointSampling*/ true))
		{
		}

		/**
		 * Game thread: what the next draw shows, once. Rects are in Slate output pixels. InTexture must stay valid until
		 * the frame's Slate draw, as a texture resource painted that frame does.
		 */
		void Update(const FTexture* InTexture, const FIntRect& InRect, const FIntRect& InClipRect, bool bInUsePointSampling)
		{
			ENQUEUE_RENDER_COMMAND(UpdateTmvMipDrawElement)([this, InTexture, InRect, InClipRect, bInUsePointSampling](FRHICommandListImmediate&)
			{
				Texture = InTexture;
				Rect = InRect;
				ClipRect = InClipRect;
				bUsePointSampling = bInUsePointSampling;
			});
		}

		virtual void Draw_RenderThread(FRDGBuilder& InGraphBuilder, const FDrawPassInputs& InInputs) override
		{
			// The resource is only known to be alive for the draw of the frame that painted it.
			const FTexture* DrawTexture = Texture;
			Texture = nullptr;
			if (!DrawTexture || !DrawTexture->TextureRHI || !InInputs.OutputTexture)
			{
				return;
			}

			const FIntPoint OutputSize(InInputs.OutputTexture->Desc.Extent);
			FIntRect ScissorRect = ClipRect;
			ScissorRect.Clip(FIntRect(FIntPoint::ZeroValue, OutputSize));
			if (ScissorRect.Area() <= 0)
			{
				return;
			}

			FRenderTargetParameters* PassParameters = InGraphBuilder.AllocParameters<FRenderTargetParameters>();
			PassParameters->RenderTargets[0] = FRenderTargetBinding(InInputs.OutputTexture, ERenderTargetLoadAction::ELoad);

			const FMatrix PixelToClip(
				FPlane(2.0 / OutputSize.X, 0.0, 0.0, 0.0),
				FPlane(0.0, -2.0 / OutputSize.Y, 0.0, 0.0),
				FPlane(0.0, 0.0, 1.0, 0.0),
				FPlane(-1.0, 1.0, 0.0, 1.0));

			// The shader encodes for display with the inverse of the gamma it is given, as a canvas would.
			const float Gamma = 1.0f / InInputs.DisplayGamma;

			InGraphBuilder.AddPass(RDG_EVENT_NAME("TmvMediaMipView"), PassParameters, ERDGPassFlags::Raster,
				[Parameters = (bUsePointSampling ? PointParameters : BilinearParameters).GetReference(), DrawTexture, DrawRect = Rect, ScissorRect, OutputSize, PixelToClip, Gamma](FRHICommandList& RHICmdList)
				{
					RHICmdList.SetViewport(0.0f, 0.0f, 0.0f, static_cast<float>(OutputSize.X), static_cast<float>(OutputSize.Y), 1.0f);
					RHICmdList.SetScissorRect(true, ScissorRect.Min.X, ScissorRect.Min.Y, ScissorRect.Max.X, ScissorRect.Max.Y);

					FGraphicsPipelineStateInitializer GraphicsPSOInit;
					RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
					// Colors only: the destination keeps the alpha Slate composites the UI with.
					GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGB>::GetRHI();
					GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();

					const FMatrix ColorWeights(FPlane(1.0, 0.0, 0.0, 0.0), FPlane(0.0, 1.0, 0.0, 0.0), FPlane(0.0, 0.0, 1.0, 0.0), FPlane(0.0, 0.0, 0.0, 0.0));
					Parameters->BindShaders(RHICmdList, GraphicsPSOInit, GMaxRHIShaderPlatform, PixelToClip, Gamma, ColorWeights, DrawTexture);

					const FVector2f Min(DrawRect.Min);
					const FVector2f Max(DrawRect.Max);
					const FSimpleElementVertex Vertices[] =
					{
						MakeVertex(Min, FVector2f(0.0f, 0.0f)), MakeVertex(FVector2f(Max.X, Min.Y), FVector2f(1.0f, 0.0f)), MakeVertex(Max, FVector2f(1.0f, 1.0f)),
						MakeVertex(Min, FVector2f(0.0f, 0.0f)), MakeVertex(Max, FVector2f(1.0f, 1.0f)), MakeVertex(FVector2f(Min.X, Max.Y), FVector2f(0.0f, 1.0f)),
					};
					FBufferRHIRef VertexBuffer = UE::RHIResourceUtils::CreateVertexBufferFromArray(RHICmdList, TEXT("TmvMediaMipView"), EBufferUsageFlags::Volatile, MakeConstArrayView(Vertices));
					RHICmdList.SetStreamSource(0, VertexBuffer, 0);
					RHICmdList.DrawPrimitive(0, 2, 1);
				});
		}

	private:
		static FBatchedElementParameters* MakePreviewParameters(int32 InMipLevel, bool bInUsePointSampling)
		{
			return new FBatchedElementTexture2DPreviewParameters(
				static_cast<float>(InMipLevel), /*InLayerIndex*/ 0.0f, /*InSliceIndex*/ 0.0f, /*bInIsNormalMap*/ false,
				/*bInIsSingleChannel*/ false, /*bInIsSingleVTPhysicalSpace*/ false, /*bInIsVirtualTexture*/ false,
				/*bInIsTextureArray*/ false, bInUsePointSampling);
		}

		const FTexture* Texture = nullptr;
		FIntRect Rect;
		FIntRect ClipRect;
		bool bUsePointSampling = false;
		TRefCountPtr<FBatchedElementParameters> BilinearParameters;
		TRefCountPtr<FBatchedElementParameters> PointParameters;
	};

	/**
	 * Keeps a draw element alive until the render thread has finished the current frame. Slate holds the element weakly
	 * and its render batch by raw pointer, so a widget destroyed after painting must not free it before that draw.
	 */
	struct FMipDrawElementCleanup : public FDeferredCleanupInterface
	{
		TSharedPtr<FMipDrawElement, ESPMode::ThreadSafe> DrawElement;
	};
}

/** One mip of a media texture, drawn straight from it. */
class STmvMediaMipImage : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(STmvMediaMipImage) {}
		SLATE_ATTRIBUTE(FVector2D, DesiredSize)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UMediaTexture* InMediaTexture, int32 InMipLevel, const FIntPoint& InMipSize)
	{
		DesiredSize = InArgs._DesiredSize;
		MediaTexture = InMediaTexture;
		MipSize = InMipSize.ComponentMax(FIntPoint(1, 1));
		DrawElement = MakeShared<UE::TmvMediaEditor::MipPyramid::Private::FMipDrawElement, ESPMode::ThreadSafe>(InMipLevel);

		// Repainted every frame: the texture resource it draws is only valid for the frame that painted it.
		ForceVolatile(true);
	}

	virtual ~STmvMediaMipImage() override
	{
		UE::TmvMediaEditor::MipPyramid::Private::FMipDrawElementCleanup* Cleanup = new UE::TmvMediaEditor::MipPyramid::Private::FMipDrawElementCleanup();
		Cleanup->DrawElement = MoveTemp(DrawElement);
		BeginCleanup(Cleanup);
	}

	virtual int32 OnPaint(
		const FPaintArgs& InArgs,
		const FGeometry& InAllottedGeometry,
		const FSlateRect& InCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 InLayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bInParentEnabled) const override
	{
		const UMediaTexture* Texture = MediaTexture.Get();
		const FTexture* TextureResource = Texture ? Texture->GetResource() : nullptr;
		if (!TextureResource)
		{
			return InLayerId;
		}

		auto ToPixels = [](const FSlateRect& InRect)
		{
			return FIntRect(
				FMath::FloorToInt32(InRect.Left), FMath::FloorToInt32(InRect.Top),
				FMath::CeilToInt32(InRect.Right), FMath::CeilToInt32(InRect.Bottom));
		};

		const FSlateRect Bounds = InAllottedGeometry.GetLayoutBoundingRect();
		const FIntRect ClipRect = ToPixels(Bounds.IntersectionWith(InCullingRect));
		if (ClipRect.Area() <= 0)
		{
			return InLayerId;
		}

		const double TexelPixels = Bounds.GetSize().X / MipSize.X;
		DrawElement->Update(TextureResource, ToPixels(Bounds), ClipRect, TexelPixels >= AutoFilteringThreshold);
		FSlateDrawElement::MakeCustom(OutDrawElements, InLayerId, DrawElement);

		if (TexelPixels >= PixelGridThreshold)
		{
			PaintPixelGrid(InAllottedGeometry, InCullingRect, OutDrawElements, InLayerId + 1);
		}
		return InLayerId + 2;
	}

	virtual FVector2D ComputeDesiredSize(float InLayoutScaleMultiplier) const override
	{
		return DesiredSize.Get();
	}

private:
	/** Texel boundaries over the visible part of the mip. */
	void PaintPixelGrid(const FGeometry& InAllottedGeometry, const FSlateRect& InCullingRect, FSlateWindowElementList& OutDrawElements, int32 InLayerId) const
	{
		const FVector2D LocalSize = InAllottedGeometry.GetLocalSize();
		const FVector2D CellSize(LocalSize.X / MipSize.X, LocalSize.Y / MipSize.Y);
		const FVector2D VisibleMin = FVector2D(InAllottedGeometry.AbsoluteToLocal(InCullingRect.GetTopLeft())).ComponentMax(FVector2D::ZeroVector);
		const FVector2D VisibleMax = FVector2D(InAllottedGeometry.AbsoluteToLocal(InCullingRect.GetBottomRight())).ComponentMin(LocalSize);
		if (VisibleMin.X >= VisibleMax.X || VisibleMin.Y >= VisibleMax.Y)
		{
			return;
		}

		const FPaintGeometry PaintGeometry = InAllottedGeometry.ToPaintGeometry();
		const FLinearColor GridColor(0.0f, 0.0f, 0.0f, 0.4f);
		TArray<FVector2D> LinePoints;
		LinePoints.SetNum(2);

		const int32 LastColumn = FMath::Min(MipSize.X, FMath::CeilToInt32(VisibleMax.X / CellSize.X));
		for (int32 Column = FMath::FloorToInt32(VisibleMin.X / CellSize.X); Column <= LastColumn; ++Column)
		{
			LinePoints[0] = FVector2D(Column * CellSize.X, VisibleMin.Y);
			LinePoints[1] = FVector2D(Column * CellSize.X, VisibleMax.Y);
			FSlateDrawElement::MakeLines(OutDrawElements, InLayerId, PaintGeometry, LinePoints, ESlateDrawEffect::NoPixelSnapping, GridColor, /*bAntialias*/ false, 1.0f);
		}

		const int32 LastRow = FMath::Min(MipSize.Y, FMath::CeilToInt32(VisibleMax.Y / CellSize.Y));
		for (int32 Row = FMath::FloorToInt32(VisibleMin.Y / CellSize.Y); Row <= LastRow; ++Row)
		{
			LinePoints[0] = FVector2D(VisibleMin.X, Row * CellSize.Y);
			LinePoints[1] = FVector2D(VisibleMax.X, Row * CellSize.Y);
			FSlateDrawElement::MakeLines(OutDrawElements, InLayerId, PaintGeometry, LinePoints, ESlateDrawEffect::NoPixelSnapping, GridColor, /*bAntialias*/ false, 1.0f);
		}
	}

	/** Screen pixels per texel from which texels are sampled nearest and outlined, as in the Media Viewer. */
	static constexpr double AutoFilteringThreshold = 4.0;
	static constexpr double PixelGridThreshold = 9.0;

	TAttribute<FVector2D> DesiredSize;
	TWeakObjectPtr<UMediaTexture> MediaTexture;
	FIntPoint MipSize = FIntPoint(1, 1);
	TSharedPtr<UE::TmvMediaEditor::MipPyramid::Private::FMipDrawElement, ESPMode::ThreadSafe> DrawElement;
};

void STmvMediaMipPyramid::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SAssignNew(Canvas, SConstraintCanvas)
		.Clipping(EWidgetClipping::ClipToBounds)
	];
}

void STmvMediaMipPyramid::SetMediaTexture(UMediaTexture* InMediaTexture)
{
	if (MediaTexture.Get() != InMediaTexture)
	{
		MediaTexture = InMediaTexture;
		PanOffset = FVector2D::ZeroVector;
		Refresh();
	}
}

void STmvMediaMipPyramid::Refresh()
{
	UMediaTexture* Texture = MediaTexture.Get();
	const FIntPoint Size = Texture ? FIntPoint(Texture->GetWidth(), Texture->GetHeight()) : FIntPoint::ZeroValue;
	const int32 NumMips = Texture ? FMath::Max(1, Texture->GetTextureNumMips()) : 0;

	// The size is zero until the first frame arrives.
	if (Size.X <= 0 || Size.Y <= 0)
	{
		if (!Cells.IsEmpty())
		{
			Cells.Reset();
			BuiltTexture.Reset();
			RebuildLayout();
		}
		return;
	}

	if (BuiltTexture.Get() == Texture && BuiltSize == Size && BuiltNumMips == NumMips)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("TmvMediaMipPyramid.Rebuild");

	const float DisplayScale = FMath::Min(1.0f, MaxMip0DisplayWidth / static_cast<float>(Size.X));
	MaxZoom = MaxTexelDisplaySize / DisplayScale;
	Zoom = FMath::Min(Zoom, MaxZoom);

	Cells.Reset(NumMips);
	for (int32 MipLevel = 0; MipLevel < NumMips; ++MipLevel)
	{
		FCell& Cell = Cells.AddDefaulted_GetRef();
		Cell.MipSize = FIntPoint(FMath::Max(1, Size.X >> MipLevel), FMath::Max(1, Size.Y >> MipLevel));
		Cell.BaseDisplaySize = FVector2D(
			FMath::Max(1.0f, Cell.MipSize.X * DisplayScale),
			FMath::Max(1.0f, Cell.MipSize.Y * DisplayScale));
	}

	BuiltTexture = Texture;
	BuiltSize = Size;
	BuiltNumMips = NumMips;
	RebuildLayout();
}

TSharedRef<SWidget> STmvMediaMipPyramid::MakeViewControls()
{
	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SSegmentedControl<ELayout>)
			.Value_Lambda([this]() { return Layout; })
			.OnValueChanged(this, &STmvMediaMipPyramid::SetLayout)
			+ SSegmentedControl<ELayout>::Slot(ELayout::Packed)
				.Text(LOCTEXT("LayoutPacked", "Packed"))
				.ToolTip(LOCTEXT("LayoutPackedTooltip", "Mip 0 on the left, the smaller mips stacked to its right."))
			+ SSegmentedControl<ELayout>::Slot(ELayout::Row)
				.Text(LOCTEXT("LayoutRow", "Row"))
				.ToolTip(LOCTEXT("LayoutRowTooltip", "All mips in a single row."))
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(8.0f, 0.0f, 4.0f, 0.0f)
		[
			SNew(STextBlock).Text(LOCTEXT("ZoomLabel", "Zoom"))
		]

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(110.0f)
			[
				SNew(SSpinBox<float>)
				.MinValue(MinZoom)
				.MaxValue_Lambda([this]() { return TOptional<float>(MaxZoom); })
				.MinSliderValue(MinZoom)
				.MaxSliderValue_Lambda([this]() { return TOptional<float>(MaxZoom); })
				.SliderExponent(4.0f)
				.Delta(0.05f)
				.Value_Lambda([this]() { return Zoom; })
				.OnValueChanged_Lambda([this](float InZoom)
				{
					SetZoomAroundPoint(InZoom, Canvas.IsValid() ? FVector2D(Canvas->GetTickSpaceGeometry().GetLocalSize()) * 0.5 : FVector2D::ZeroVector);
				})
			]
		];
}

FReply STmvMediaMipPyramid::OnMouseWheel(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetWheelDelta() == 0.0f || !Canvas.IsValid())
	{
		return FReply::Unhandled();
	}

	const FVector2D LocalCursor(Canvas->GetTickSpaceGeometry().AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
	SetZoomAroundPoint(Zoom * FMath::Pow(ZoomWheelStep, InMouseEvent.GetWheelDelta()), LocalCursor);
	return FReply::Handled();
}

FReply STmvMediaMipPyramid::OnMouseButtonDown(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	if (IsPanButton(InMouseEvent))
	{
		bIsPanning = true;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply STmvMediaMipPyramid::OnMouseButtonUp(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	if (bIsPanning && IsPanButton(InMouseEvent))
	{
		bIsPanning = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply STmvMediaMipPyramid::OnMouseMove(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	if (!bIsPanning)
	{
		return FReply::Unhandled();
	}

	// The cursor delta is in screen pixels, the offset in canvas units.
	const float Scale = Canvas.IsValid() ? Canvas->GetTickSpaceGeometry().Scale : 1.0f;
	PanOffset += FVector2D(InMouseEvent.GetCursorDelta()) / FMath::Max(Scale, UE_SMALL_NUMBER);
	Invalidate(EInvalidateWidgetReason::Layout);
	return FReply::Handled();
}

bool STmvMediaMipPyramid::IsPanButton(const FPointerEvent& InMouseEvent)
{
	return InMouseEvent.GetEffectingButton() == EKeys::MiddleMouseButton || InMouseEvent.GetEffectingButton() == EKeys::RightMouseButton;
}

void STmvMediaMipPyramid::SetLayout(ELayout InLayout)
{
	if (Layout != InLayout)
	{
		Layout = InLayout;
		PanOffset = FVector2D::ZeroVector;
		RebuildLayout();
	}
}

void STmvMediaMipPyramid::SetZoomAroundPoint(float InZoom, const FVector2D& InLocalAnchor)
{
	const float NewZoom = FMath::Clamp(InZoom, MinZoom, MaxZoom);
	if (FMath::IsNearlyEqual(NewZoom, Zoom))
	{
		return;
	}

	// Keeps the content under the anchor in place.
	PanOffset = InLocalAnchor - (InLocalAnchor - PanOffset) * (NewZoom / Zoom);
	Zoom = NewZoom;
	Invalidate(EInvalidateWidgetReason::Layout);
}

FMargin STmvMediaMipPyramid::GetContentOffset() const
{
	return FMargin(PanOffset.X, PanOffset.Y, 0.0f, 0.0f);
}

void STmvMediaMipPyramid::RebuildLayout()
{
	Canvas->ClearChildren();
	if (Cells.IsEmpty())
	{
		return;
	}

	TSharedRef<SHorizontalBox> Content = SNew(SHorizontalBox);
	if (Layout == ELayout::Row)
	{
		for (int32 MipLevel = 0; MipLevel < Cells.Num(); ++MipLevel)
		{
			Content->AddSlot()
			.AutoWidth()
			.VAlign(VAlign_Top)
			.Padding(0.0f, 0.0f, 4.0f, 0.0f)
			[
				MakeCellWidget(MipLevel)
			];
		}
	}
	else
	{
		Content->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Top)
		[
			MakeCellWidget(0)
		];

		// Each mip halves the height, so the column stays shorter than mip 0.
		TSharedRef<SVerticalBox> SmallerMips = SNew(SVerticalBox);
		for (int32 MipLevel = 1; MipLevel < Cells.Num(); ++MipLevel)
		{
			// Left aligned, or the column stretches every cell to mip 1's width.
			SmallerMips->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Left)
			[
				MakeCellWidget(MipLevel)
			];
		}

		Content->AddSlot()
		.AutoWidth()
		.VAlign(VAlign_Top)
		.Padding(2.0f, 0.0f, 0.0f, 0.0f)
		[
			SmallerMips
		];
	}

	Canvas->AddSlot()
	.Anchors(FAnchors(0.0f, 0.0f))
	.Alignment(FVector2D(0.0f, 0.0f))
	.AutoSize(true)
	.Offset(TAttribute<FMargin>::CreateSP(this, &STmvMediaMipPyramid::GetContentOffset))
	[
		Content
	];
}

TSharedRef<SWidget> STmvMediaMipPyramid::MakeCellWidget(int32 InMipLevel) const
{
	const FCell& Cell = Cells[InMipLevel];
	const FVector2D BaseDisplaySize = Cell.BaseDisplaySize;
	const FText Label = FText::Format(LOCTEXT("MipLabel", "Mip {0}  {1}x{2}"), InMipLevel, Cell.MipSize.X, Cell.MipSize.Y);

	return SNew(SOverlay)
		.ToolTipText(Label)

		+ SOverlay::Slot()
		[
			SNew(STmvMediaMipImage, MediaTexture.Get(), InMipLevel, Cell.MipSize)
			.DesiredSize_Lambda([this, BaseDisplaySize]() { return (BaseDisplaySize * Zoom).ComponentMax(FVector2D(1.0, 1.0)); })
		]

		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Top)
		.Padding(2.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.6f))
			.Padding(FMargin(4.0f, 1.0f))
			.Visibility_Lambda([this, BaseDisplaySize]()
			{
				return BaseDisplaySize.X * Zoom >= MinLabelDisplayWidth ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
			[
				SNew(STextBlock)
				.Text(Label)
				.ColorAndOpacity(FLinearColor::White)
			]
		];
}

#undef LOCTEXT_NAMESPACE
