// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationLabels.h"
#include "UnrealCanvasSpatialAnnotationOps.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"

#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "BatchedElements.h"
#include "CoreGlobals.h"
#include "Debug/DebugDrawService.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Text/PlainTextLayoutMarshaller.h"
#include "Framework/Text/SlateTextLayout.h"
#include "Misc/ScopeExit.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SViewport.h"
#include "Slate/SceneViewport.h"
// SceneView->Family->RenderTarget is dereferenced below, so both full definitions are needed.
#include "SceneView.h"
#include "HAL/IConsoleManager.h"
#include "SceneManagement.h"
#include "LevelEditorViewport.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "UnrealClient.h"

namespace UnrealCanvasSpatialAnnotation
{
	namespace
	{
		bool            GLabelsVisible = true;
		FDelegateHandle GLabelHandle;

		// UDebugDrawService draws no hit proxies, so the last draw's rects ARE the hit surface.
		struct FLabelHitBox
		{
			TWeakObjectPtr<UUnrealCanvasSpatialAnnotationComponent> Component;
			FBox2D                                            Box = FBox2D(ForceInit);
		};

		// Per render target, or a second viewport's draw would win. Persist until the next draw.
		TMap<const FRenderTarget*, TArray<FLabelHitBox>> GLabelHitBoxesByTarget;

		/** A prompt broken into lines where the prompt box breaks it */
		struct FWrappedPrompt
		{
			/** One wrapped line, and its offset from the top of the prompt. */
			struct FLine
			{
				FString Text;
				float OffsetY = 0.f;
			};
			TArray<FLine> Lines;

			/** Size of the whole wrapped prompt. */
			FVector2D Size = FVector2D::ZeroVector;

			/** Value of GFrameCounter when a label last drew the prompt. */
			uint64 LastUsedFrame = 0;
		};

		/** Wrapped prompts by text, so a label is laid out once rather than every frame */
		TMap<FString, FWrappedPrompt> GWrappedPrompts;

		/** Width prompts wrap at. Until the prompt box lays out, about the width it gets in the toolbox. */
		float GPromptWrapWidth = 480.f;

		TAutoConsoleVariable<int32> CVarLabelFadeMode(
			TEXT("UnrealCanvas.Annotation.LabelFadeMode"),
			3,
			TEXT("Which annotation labels fade out:\n")
			TEXT("0: none\n")
			TEXT("1: farther than LabelFadeDistance\n")
			TEXT("2: smaller on screen than LabelFadeScreenSize\n")
			TEXT("3: either of the two, by whichever fades more"),
			ECVF_Default);

		TAutoConsoleVariable<float> CVarLabelFadeDistance(
			TEXT("UnrealCanvas.Annotation.LabelFadeDistance"),
			10000.f,
			TEXT("Distance in cm from the camera to an annotation's nearest point, beyond which its label starts to fade."),
			ECVF_Default);

		TAutoConsoleVariable<float> CVarLabelFadeDistanceFalloff(
			TEXT("UnrealCanvas.Annotation.LabelFadeDistanceFalloff"),
			1000.f,
			TEXT("Distance in cm past LabelFadeDistance over which a label fades out. 0 hides it at once."),
			ECVF_Default);

		TAutoConsoleVariable<float> CVarLabelFadeScreenSize(
			TEXT("UnrealCanvas.Annotation.LabelFadeScreenSize"),
			0.02f,
			TEXT("Screen size of an annotation's bounds, as for mesh LODs, below which its label starts to fade."),
			ECVF_Default);

		TAutoConsoleVariable<float> CVarLabelFadeScreenSizeFalloff(
			TEXT("UnrealCanvas.Annotation.LabelFadeScreenSizeFalloff"),
			0.01f,
			TEXT("Screen size below LabelFadeScreenSize over which a label fades out. 0 hides it at once."),
			ECVF_Default);

		TAutoConsoleVariable<float> CVarLabelFadeMinOpacity(
			TEXT("UnrealCanvas.Annotation.LabelFadeMinOpacity"),
			0.15f,
			TEXT("Lowest opacity a fading label's leader line and dot get. The label box keeps fading to 0."),
			ECVF_Default);

		/** Returns 1 while InAmountPast is 0 or less, then falls to 0 as InAmountPast grows to InFalloff. */
		float GetFadeOpacity(double InAmountPast, float InFalloff)
		{
			if (InAmountPast <= 0.0)
			{
				return 1.f;
			}
			return InFalloff > 0.f ? 1.f - FMath::Clamp(static_cast<float>(InAmountPast / InFalloff), 0.f, 1.f) : 0.f;
		}

		/** Returns the opacity of the label of the annotation in InWorldBox, from the LabelFade console variables. */
		float GetLabelOpacity(const FBox& InWorldBox, const FSceneView& InView)
		{
			const int32 Mode = CVarLabelFadeMode.GetValueOnGameThread();
			float Opacity = 1.f;
			if (Mode == 1 || Mode == 3)
			{
				const double Distance = FMath::Sqrt(InWorldBox.ComputeSquaredDistanceToPoint(InView.ViewMatrices.GetViewOrigin()));
				Opacity = FMath::Min(Opacity, GetFadeOpacity(Distance - CVarLabelFadeDistance.GetValueOnGameThread(), CVarLabelFadeDistanceFalloff.GetValueOnGameThread()));
			}
			if (Mode == 2 || Mode == 3)
			{
				const float ScreenSize = ComputeBoundsScreenSize(InWorldBox.GetCenter(), static_cast<float>(InWorldBox.GetExtent().Size()), InView);
				Opacity = FMath::Min(Opacity, GetFadeOpacity(CVarLabelFadeScreenSize.GetValueOnGameThread() - ScreenSize, CVarLabelFadeScreenSizeFalloff.GetValueOnGameThread()));
			}
			return Opacity;
		}

		/** Returns InPrompt wrapped at the prompt box's width. */
		const FWrappedPrompt& WrapPrompt(const FString& InPrompt)
		{
			if (FWrappedPrompt* Found = GWrappedPrompts.Find(InPrompt))
			{
				Found->LastUsedFrame = GFrameCounter;
				return *Found;
			}
			constexpr int32 MaxWrappedPrompts = 256;
			if (GWrappedPrompts.Num() >= MaxWrappedPrompts)
			{
				// Prompts drawn this frame stay, so more prompts on screen than the limit are not laid out again every frame.
				for (TMap<FString, FWrappedPrompt>::TIterator It = GWrappedPrompts.CreateIterator(); It; ++It)
				{
					if (It.Value().LastUsedFrame != GFrameCounter)
					{
						It.RemoveCurrent();
					}
				}
			}

			// The text layout the prompt box wraps with, at the same font and width. It needs an owner widget.
			const TSharedRef<SWidget> LayoutOwner = SNew(SBox);
			const TSharedRef<FSlateTextLayout> Layout = FSlateTextLayout::Create(&LayoutOwner.Get(), FTextBlockStyle().SetFont(GetPromptFont()));
			Layout->SetWrappingWidth(GPromptWrapWidth);
			FPlainTextLayoutMarshaller::Create()->SetText(InPrompt, *Layout);
			Layout->UpdateLayout();

			FWrappedPrompt Wrapped;
			for (const FTextLayout::FLineView& LineView : Layout->GetLineViews())
			{
				const FString& LineText = *Layout->GetLineModels()[LineView.ModelIndex].Text;
				Wrapped.Lines.Add({ LineText.Mid(LineView.Range.BeginIndex, LineView.Range.Len()).TrimEnd(), LineView.OffsetY });
			}
			const FVector2f DrawSize = Layout->GetDrawSize();
			Wrapped.Size = FVector2D(DrawSize);
			Wrapped.LastUsedFrame = GFrameCounter;
			return GWrappedPrompts.Add(InPrompt, MoveTemp(Wrapped));
		}

		/** Draws label text with a drop shadow, at InOpacity. */
		void DrawLabelText(UCanvas& InCanvas, const FVector2D& InPosition, const FString& InText, float InOpacity)
		{
			FCanvasTextItem Text(InPosition, FText::FromString(InText), GetPromptFont(), FLinearColor(0.96f, 0.96f, 0.98f, InOpacity));
			Text.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.9f * InOpacity));
			InCanvas.DrawItem(Text);
		}

		// Labels only draw under Editor; without this their rects outlive them.
		bool ViewportDrawsLabels(const FLevelEditorViewportClient& Client)
		{
			FEngineShowFlags Flags = Client.EngineShowFlags;
			EngineShowFlagOverride(ESFIM_Editor, Client.GetViewMode(), Flags, /*bCanDisableTonemapper*/ false);
			return Flags.Editor != 0;
		}

		// Click position -> device pixels. From the event: GetMouseX/Y is a cache editors never clear.
		TOptional<FVector2D> ViewportPixelFromEvent(
			const FSceneViewport& SceneViewport, const FPointerEvent& MouseEvent, const SWidget* LeafUnderCursor)
		{
			const TSharedPtr<SViewport> Widget = SceneViewport.GetViewportWidget().Pin();
			if (!Widget.IsValid())
			{
				return {};
			}
			const FGeometry& Geometry = Widget->GetCachedGeometry();
			const FVector2f  ScreenPos = MouseEvent.GetScreenSpacePosition();
			if (!Geometry.IsUnderLocation(ScreenPos))
			{
				return {};
			}

			// Overlays are CHILDREN of the SViewport, so only the leaf test proves the click hit the scene.
			if (LeafUnderCursor != Widget.Get())
			{
				return {};
			}
			const FVector2D LocalPos  = FVector2D(Geometry.AbsoluteToLocal(ScreenPos));
			const FVector2D LocalSize = FVector2D(Geometry.GetLocalSize());
			const FIntPoint SizeXY    = SceneViewport.GetSizeXY();
			if (LocalSize.X <= 0.f || LocalSize.Y <= 0.f || SizeXY.X <= 0 || SizeXY.Y <= 0)
			{
				return {};
			}
			return FVector2D(
				LocalPos.X / LocalSize.X * static_cast<double>(SizeXY.X),
				LocalPos.Y / LocalSize.Y * static_cast<double>(SizeXY.Y));
		}

		// Selects an annotation from its label. Sees every editor click, so it declines fast.
		class FLabelClickProcessor : public IInputProcessor
		{
		public:
			virtual void Tick(const float, FSlateApplication& SlateApp, TSharedRef<ICursor>) override
			{
				// The release does not always reach us, and a stuck flag would swallow an unrelated later click.
				if (bConsumedPress && !SlateApp.GetPressedMouseButtons().Contains(EKeys::LeftMouseButton))
				{
					bConsumedPress = false;
				}
			}

			virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
			{
				if (!GLabelsVisible || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton
					|| !GEditor || GLabelHitBoxesByTarget.IsEmpty())
				{
					return false;
				}
				// Ctrl/Shift extend the selection and Alt orbits or drag-duplicates - the editor's.
				if (MouseEvent.IsControlDown() || MouseEvent.IsShiftDown()
					|| MouseEvent.IsAltDown() || MouseEvent.IsCommandDown())
				{
					return false;
				}
				// PIE keeps the show flag set, so labels still cache boxes over a running game.
				if (GEditor->PlayWorld || GEditor->bIsSimulatingInEditor)
				{
					return false;
				}
				// We run ahead of Slate's routing, so geometry alone cannot see a menu over the viewport.
				if (SlateApp.AnyMenusVisible())
				{
					return false;
				}

				// Resolved once: this walks the whole Slate hit-test grid.
				const FWidgetPath WidgetsUnderCursor = SlateApp.LocateWindowUnderMouse(
					MouseEvent.GetScreenSpacePosition(), SlateApp.GetInteractiveTopLevelWindows());
				if (!WidgetsUnderCursor.IsValid() || WidgetsUnderCursor.Widgets.Num() == 0)
				{
					return false;
				}
				const SWidget* LeafUnderCursor = &WidgetsUnderCursor.Widgets.Last().Widget.Get();

				// Not GetActiveViewport(): that is the focused viewport, not the one being clicked.
				for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
				{
					FViewport* Viewport = Client ? Client->Viewport : nullptr;
					// Gates the downcast: a high-res screenshot swaps in an FDummyViewport.
					if (!Client || !Viewport || !Viewport->IsSlateViewport() || !ViewportDrawsLabels(*Client))
					{
						continue;
					}
					const TOptional<FVector2D> PixelPos =
						ViewportPixelFromEvent(static_cast<FSceneViewport&>(*Viewport), MouseEvent, LeafUnderCursor);
					if (!PixelPos.IsSet())
					{
						continue;
					}
					UUnrealCanvasSpatialAnnotationComponent* Component = HitTestLabelAt(Viewport, PixelPos.GetValue());
					AActor* Owner = Component ? Component->GetOwner() : nullptr;
					if (!Owner)
					{
						return false;
					}
					// Only when the selection would change, or a double-click adds an inert undo step.
					const bool bAlreadySole = GEditor->GetSelectedActorCount() == 1
						&& GEditor->GetSelectedActors()
						&& GEditor->GetSelectedActors()->IsSelected(Owner);
					if (!bAlreadySole)
					{
						const FScopedTransaction Transaction(
							NSLOCTEXT("UnrealCanvasSpatialAnnotation", "SelectByLabel", "Select Annotation By Label"));
						GEditor->SelectNone(/*bNoteSelectionChange*/ false, /*bDeselectBSPSurfs*/ true);
						GEditor->SelectActor(Owner, /*bInSelected*/ true, /*bNotify*/ true);
					}
					// Swallow the release too - an unpaired IE_Released confuses the viewport client.
					bConsumedPress = true;
					return true;
				}
				return false;
			}

			virtual bool HandleMouseButtonUpEvent(FSlateApplication&, const FPointerEvent& MouseEvent) override
			{
				if (!bConsumedPress || MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
				{
					return false;
				}
				bConsumedPress = false;
				return true;
			}

			// The second press of a double-click lands here; the selection is already correct.
			virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override
			{
				return HandleMouseButtonDownEvent(SlateApp, MouseEvent);
			}

			virtual const TCHAR* GetDebugName() const override { return TEXT("UnrealCanvasAnnotationLabelClick"); }

		private:
			bool bConsumedPress = false;
		};

		TSharedPtr<FLabelClickProcessor> GLabelClickProcessor;

		void DrawLabels(UCanvas* Canvas, APlayerController*)
		{
			// The VIEW FAMILY's target, not this debug canvas's, or the click side never matches.
			const FRenderTarget* HitTarget = Canvas && Canvas->SceneView && Canvas->SceneView->Family
				? Canvas->SceneView->Family->RenderTarget
				: nullptr;

			// Dropped before any early-out, and republished only if non-empty, so no rect outlives its draw.
			TArray<FLabelHitBox> HitBoxes;
			if (HitTarget)
			{
				// Prune on a new target only: nothing else drops entries for retired viewports.
				const bool bNewTarget = !GLabelHitBoxesByTarget.Contains(HitTarget);
				GLabelHitBoxesByTarget.Remove(HitTarget);
				if (bNewTarget && GLabelHitBoxesByTarget.Num() > 0 && GEditor)
				{
					TSet<const FRenderTarget*> LiveTargets;
					for (const FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
					{
						if (Client && Client->Viewport)
						{
							LiveTargets.Add(static_cast<const FRenderTarget*>(Client->Viewport));
						}
					}
					for (auto It = GLabelHitBoxesByTarget.CreateIterator(); It; ++It)
					{
						if (!LiveTargets.Contains(It.Key()))
						{
							It.RemoveCurrent();
						}
					}
				}
			}
			ON_SCOPE_EXIT
			{
				if (HitTarget && HitBoxes.Num() > 0)
				{
					GLabelHitBoxesByTarget.Add(HitTarget, MoveTemp(HitBoxes));
				}
			};

			if (!GLabelsVisible || !Canvas)
			{
				return;
			}
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!World)
			{
				return;
			}
			const float CanvasDPIScale = Canvas->Canvas ? Canvas->Canvas->GetDPIScale() : 1.f;

			// Project() is relative to the view rect, but the debug canvas rasterizes into the whole
			// viewport; FEditorViewportClient omits the origin push FGameViewportClient does.
			FVector2D ViewOffset = FVector2D::ZeroVector;
			if (const FSceneView* View = Canvas->SceneView)
			{
				if (CanvasDPIScale > 0.f)
				{
					// UnscaledViewRect is device pixels; canvas coordinates are logical.
					ViewOffset = FVector2D(View->UnscaledViewRect.Min) / CanvasDPIScale;
				}
			}
			const FBox2D ViewRect(ViewOffset, ViewOffset + FVector2D(Canvas->ClipX, Canvas->ClipY));

			TArray<UUnrealCanvasSpatialAnnotationComponent*> AnnotationComponents;
			CollectAnnotations(World, AnnotationComponents);

			if (!FSlateApplication::IsInitialized())
			{
				return;
			}
			const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();

			auto AccentOf = [](const FLinearColor& InColor)
			{
				const float Max = FMath::Max3(InColor.R, InColor.G, InColor.B);
				const FLinearColor Base = (Max > KINDA_SMALL_NUMBER) ? (InColor / Max) : FLinearColor::White;
				return FLinearColor(Base.R, Base.G, Base.B, 1.f);
			};

			for (UUnrealCanvasSpatialAnnotationComponent* AnnotationComponent : AnnotationComponents)
			{
				// An empty prompt draws no label
				if (!AnnotationComponent || !AnnotationComponent->GetOwner() || !AnnotationComponent->bShowLabel || AnnotationComponent->Prompt.IsEmpty())
				{
					continue;
				}

				const int32 GroupIdx = static_cast<int32>(AnnotationComponent->Group);
				if (GroupIdx >= 0 && GroupIdx < UnrealCanvasAnnotationGroups::Count && !GroupState().Visible[GroupIdx])
				{
					continue;
				}

				// Invalid while a target is unresolved, which leaves nothing to point the label at.
				const FBox    WorldBox = GetAnnotationBounds(AnnotationComponent);
				if (!WorldBox.IsValid)
				{
					continue;
				}
				const FVector BoxMin = WorldBox.Min;
				const FVector BoxMax = WorldBox.Max;
				const FVector Corners[8] = {
					FVector(BoxMin.X, BoxMin.Y, BoxMin.Z), FVector(BoxMax.X, BoxMin.Y, BoxMin.Z),
					FVector(BoxMin.X, BoxMax.Y, BoxMin.Z), FVector(BoxMax.X, BoxMax.Y, BoxMin.Z),
					FVector(BoxMin.X, BoxMin.Y, BoxMax.Z), FVector(BoxMax.X, BoxMin.Y, BoxMax.Z),
					FVector(BoxMin.X, BoxMax.Y, BoxMax.Z), FVector(BoxMax.X, BoxMax.Y, BoxMax.Z),
				};
				FBox2D ScreenRect(ForceInit);
				bool   bAnyInFront = false;
				for (const FVector& Corner : Corners)
				{
					const FVector Projected = Canvas->Project(Corner);
					if (Projected.Z <= 0.0)
					{
						continue;
					}
					const FVector2D ScreenPos = ViewOffset + FVector2D(Projected.X, Projected.Y);
					if (!bAnyInFront) { ScreenRect = FBox2D(ScreenPos, ScreenPos); bAnyInFront = true; }
					else              { ScreenRect += ScreenPos; }
				}
				if (!bAnyInFront)
				{
					continue;
				}

				if (!ScreenRect.Intersect(ViewRect))
				{
					continue;
				}

				const FLinearColor Accent = AccentOf(AnnotationComponent->Color);
				FVector2D Anchor = ScreenRect.Overlap(ViewRect).GetCenter();
				constexpr float ViewMargin = 8.f;
				Anchor.X = FMath::Clamp(Anchor.X, ViewRect.Min.X + ViewMargin, ViewRect.Max.X - ViewMargin);
				Anchor.Y = FMath::Clamp(Anchor.Y, ViewRect.Min.Y + ViewMargin, ViewRect.Max.Y - ViewMargin);

				// A far or small annotation's label fades out. Its leader line and dot stop at the minimum opacity.
				const float BoxOpacity = Canvas->SceneView ? GetLabelOpacity(WorldBox, *Canvas->SceneView) : 1.f;
				const float LeaderOpacity = FMath::Max(BoxOpacity, CVarLabelFadeMinOpacity.GetValueOnGameThread());

				// The id gets its own column, so the prompt wraps as it does in the prompt box
				const FString IdText = FString::Printf(TEXT("#%d"), AnnotationComponent->ObjectId);
				const FVector2D IdSize = FontMeasure->Measure(IdText, GetPromptFont());
				const FWrappedPrompt& Prompt = WrapPrompt(AnnotationComponent->Prompt);
				constexpr float IdGap = 12.f;
				const float PromptX = IdSize.X + IdGap;
				const float TextW = PromptX + Prompt.Size.X;
				const float TextH = FMath::Max(IdSize.Y, Prompt.Size.Y);

				constexpr float Pad     = 6.f;
				constexpr float AccentW = 4.f;
				const FVector2D BoxSize(TextW + Pad * 2.f + AccentW + 4.f, TextH + Pad * 2.f);

				// Clamping the anchor is not enough: the box sits off it, so flip to whichever side
				// fits or it lands in a letterbox bar (top/bottom or, for a narrow camera, left/right).
				constexpr float LeaderGap = 24.f;
				const bool bBoxBelow = (Anchor.Y - LeaderGap - BoxSize.Y) < ViewRect.Min.Y
					&& (Anchor.Y + LeaderGap + BoxSize.Y) <= ViewRect.Max.Y;
				const bool bBoxLeft = (Anchor.X + LeaderGap + BoxSize.X) > ViewRect.Max.X
					&& (Anchor.X - LeaderGap - BoxSize.X) >= ViewRect.Min.X;
				const FVector2D BoxPos(
					bBoxLeft  ? Anchor.X - LeaderGap - BoxSize.X : Anchor.X + LeaderGap,
					bBoxBelow ? Anchor.Y + LeaderGap             : Anchor.Y - LeaderGap - BoxSize.Y);
				const FVector2D LeaderOrigin(
					bBoxLeft  ? BoxPos.X + BoxSize.X : BoxPos.X,
					bBoxBelow ? BoxPos.Y             : BoxPos.Y + BoxSize.Y);

				// A translucent line, since canvas line items draw lines opaque
				if (FCanvas* const LineCanvas = Canvas->Canvas)
				{
					LineCanvas->GetBatchedElements(FCanvas::ET_Line)->AddTranslucentLine(
						FVector(LeaderOrigin, 0.0), FVector(Anchor, 0.0),
						FLinearColor(1.f, 1.f, 1.f, LeaderOpacity), LineCanvas->GetHitProxyId(), /*Thickness*/ 1.25f);
				}

				const FVector2D DotSize(8.f, 8.f);
				FCanvasTileItem Dot(Anchor - DotSize * 0.5f, DotSize, Accent.CopyWithNewOpacity(LeaderOpacity));
				Dot.BlendMode = SE_BLEND_AlphaBlend;
				Canvas->DrawItem(Dot);

				// Faded out, the box is neither drawn nor clickable
				if (BoxOpacity <= 0.f)
				{
					continue;
				}

				FCanvasTileItem Shadow(BoxPos + FVector2D(1.5f, 1.5f), BoxSize, FLinearColor(0.f, 0.f, 0.f, 0.35f * BoxOpacity));
				Shadow.BlendMode = SE_BLEND_AlphaBlend;
				Canvas->DrawItem(Shadow);

				FCanvasTileItem Background(BoxPos, BoxSize, FLinearColor(0.015f, 0.017f, 0.022f, 0.82f * BoxOpacity));
				Background.BlendMode = SE_BLEND_AlphaBlend;
				Canvas->DrawItem(Background);

				FCanvasTileItem AccentBar(BoxPos, FVector2D(AccentW, BoxSize.Y), Accent.CopyWithNewOpacity(BoxOpacity));
				AccentBar.BlendMode = SE_BLEND_AlphaBlend;
				Canvas->DrawItem(AccentBar);

				const FVector2D TextPos(BoxPos.X + AccentW + Pad, BoxPos.Y + Pad);
				DrawLabelText(*Canvas, TextPos, IdText, BoxOpacity);
				for (const FWrappedPrompt::FLine& Line : Prompt.Lines)
				{
					DrawLabelText(*Canvas, TextPos + FVector2D(PromptX, Line.OffsetY), Line.Text, BoxOpacity);
				}

				// Draw order for topmost-first hit testing; DEVICE pixels to match the click side.
				HitBoxes.Add({
					AnnotationComponent,
					FBox2D(BoxPos * CanvasDPIScale, (BoxPos + BoxSize) * CanvasDPIScale) });
			}
		}
	}

	float GetPromptWrapWidth()
	{
		return GPromptWrapWidth;
	}

	void SetPromptWrapWidth(float InWidth)
	{
		const float Width = FMath::RoundToFloat(InWidth);
		if (Width != GPromptWrapWidth)
		{
			GPromptWrapWidth = Width;
			// Wrapped at the old width
			GWrappedPrompts.Reset();
		}
	}

	FSlateFontInfo GetPromptFont()
	{
		// Canvas text draws only fonts backed by a font asset
		if (const UFont* SmallFont = GEngine ? GEngine->GetSmallFont() : nullptr)
		{
			return SmallFont->GetLegacySlateFontInfo();
		}
		return FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox").TextStyle.Font;
	}

	void RegisterLabelDrawing()
	{
		if (!GLabelHandle.IsValid())
		{
			GLabelHandle = UDebugDrawService::Register(
				TEXT("Editor"),
				FDebugDrawDelegate::CreateStatic(&DrawLabels));
		}
	}

	void RegisterLabelClickHandling()
	{
		if (GLabelClickProcessor.IsValid() || !FSlateApplication::IsInitialized())
		{
			return;
		}
		GLabelClickProcessor = MakeShared<FLabelClickProcessor>();
		FSlateApplication::Get().RegisterInputPreProcessor(GLabelClickProcessor);
	}

	void UnregisterLabelDrawing()
	{
		if (GLabelHandle.IsValid())
		{
			UDebugDrawService::Unregister(GLabelHandle);
			GLabelHandle.Reset();
		}
		if (GLabelClickProcessor.IsValid())
		{
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().UnregisterInputPreProcessor(GLabelClickProcessor);
			}
			GLabelClickProcessor.Reset();
		}
		GLabelHitBoxesByTarget.Empty();
	}

	UUnrealCanvasSpatialAnnotationComponent* HitTestLabelAt(const FRenderTarget* RenderTarget, FVector2D PixelPos)
	{
		if (!GLabelsVisible || !RenderTarget)
		{
			return nullptr;
		}
		const TArray<FLabelHitBox>* HitBoxes = GLabelHitBoxesByTarget.Find(RenderTarget);
		if (!HitBoxes)
		{
			return nullptr;
		}
		for (int32 Index = HitBoxes->Num() - 1; Index >= 0; --Index)
		{
			const FLabelHitBox& Hit = (*HitBoxes)[Index];
			if (Hit.Box.bIsValid && Hit.Box.IsInside(PixelPos))
			{
				if (UUnrealCanvasSpatialAnnotationComponent* Component = Hit.Component.Get())
				{
					return Component;
				}
			}
		}
		return nullptr;
	}

	void SetLabelsVisible(bool bVisible) { GLabelsVisible = bVisible; }
	bool AreLabelsVisible()              { return GLabelsVisible; }
}
