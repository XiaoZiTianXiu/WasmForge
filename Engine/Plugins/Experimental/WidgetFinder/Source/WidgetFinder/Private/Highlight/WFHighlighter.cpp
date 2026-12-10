// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Highlight/WFHighlighter.h"
#include "CoreGlobals.h"
#include "Layout/Geometry.h"
#include "Math/UnrealMathUtility.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Rendering/DrawElements.h"
#include "SlateCoreDelegates.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"

namespace UE::WidgetFinder::Private
{
	FHighlighter::FHighlighter() = default;

	FHighlighter::~FHighlighter()
	{
		Disable();
	}

	void FHighlighter::Enable()
	{
		if (!PaintHandle.IsValid())
		{
			PaintHandle = FSlateCoreDelegates::OnEndWindowPaint().AddRaw(this, &FHighlighter::HandleEndWindowPaint);
		}
	}

	void FHighlighter::Disable()
	{
		if (PaintHandle.IsValid())
		{
			FSlateCoreDelegates::OnEndWindowPaint().Remove(PaintHandle);
			PaintHandle.Reset();
		}
		SelectedWidgetsWeak.Reset();
	}

	void FHighlighter::SetSelection(const TArray<TWeakPtr<const SWidget>>& InWidgets)
	{
		SelectedWidgetsWeak = InWidgets;
	}

	void FHighlighter::ClearSelection()
	{
		SelectedWidgetsWeak.Reset();
	}

	void FHighlighter::HandleEndWindowPaint(const FSlateEndWindowPaintArgs& Args)
	{
		// The MoviePlayer loading screen paints on its own thread, and the selection is game thread state.
		if (!IsInGameThread())
		{
			return;
		}

		if (SelectedWidgetsWeak.IsEmpty())
		{
			return;
		}

		const SWindow* PaintWindow = &Args.Window;
		FSlateWindowElementList& OutDrawElements = Args.OutDrawElements;
		int32& LayerId = Args.InOutLayerId;

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FHighlighter::HandleEndWindowPaint);

		static const FLinearColor HighlightColor(0.0f, 1.0f, 0.2f, 1.0f);

		// Hoisted: loop-invariant, and a style-set lookup that ran per widget per frame.
		const FSlateBrush* const BorderBrush = FCoreStyle::Get().GetBrush("Debug.Border");

		for (const TWeakPtr<const SWidget>& WeakWidget : SelectedWidgetsWeak)
		{
			const TSharedPtr<const SWidget> Widget = WeakWidget.Pin();
			if (!Widget.IsValid())
			{
				continue;
			}

			// Only widgets rooted under the painting window, so the transform below resolves into its space.
			const SWidget* Root = Widget.Get();
			while (const SWidget* Parent = Root->GetParentWidget().Get())
			{
				Root = Parent;
			}
			if (Root != PaintWindow)
			{
				continue;
			}

			FPaintGeometry WindowSpaceGeometry = Widget->GetCachedGeometry().ToPaintGeometry();
			WindowSpaceGeometry.AppendTransform(
				TransformCast<FSlateLayoutTransform>(Inverse(PaintWindow->GetPositionInScreen())));

			// A zero-sized widget still occupies a position (a collapsed spacer, an empty box),
			// so draw it as a line rather than nothing, like the Widget Reflector does.
			const FVector2f LocalSize = FVector2f(Widget->GetCachedGeometry().GetLocalSize());
			if (FMath::IsNearlyZero(LocalSize.X) || FMath::IsNearlyZero(LocalSize.Y))
			{
				TArray<FVector2f> LinePoints = { FVector2f::ZeroVector, LocalSize };
				FSlateDrawElement::MakeLines(
					OutDrawElements,
					++LayerId,
					WindowSpaceGeometry,
					MoveTemp(LinePoints),
					ESlateDrawEffect::None,
					HighlightColor,
					/*bAntialias*/ true,
					/*Thickness*/ 2.0f);
				continue;
			}

			FSlateDrawElement::MakeBox(
				OutDrawElements,
				++LayerId,
				WindowSpaceGeometry,
				BorderBrush,
				ESlateDrawEffect::None,
				HighlightColor);
		}
	}
}
