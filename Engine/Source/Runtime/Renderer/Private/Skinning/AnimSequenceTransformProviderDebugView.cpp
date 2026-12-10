// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimSequenceTransformProviderDebugView.h"

#if UE_ENABLE_DEBUG_DRAWING

#include "AnimSequenceTransformProvider.h"
#include "Animation/AnimSequence.h"
#include "CanvasTypes.h"
#include "CanvasItem.h"
#include "Engine/Engine.h"
#include "EngineGlobals.h"
#include "Engine/Font.h"
#include "ScenePrivate.h"
#include "ScreenPass.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "HAL/IConsoleManager.h"

namespace AnimSequenceTransformProviderDebug
{
static TAutoConsoleVariable<bool> CVarEnable(
	TEXT("r.AnimSequenceTransformProvider.Debug.View"), false,
	TEXT("Show the AnimSequenceTransformProvider streaming and bounds debug overlay."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<bool> CVarCaptureBounds(
	TEXT("r.AnimSequenceTransformProvider.Debug.CaptureBounds"), false,
	TEXT("Capture the ASTP bounds dispatch in RenderDoc."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarSelectedSequence(
	TEXT("r.AnimSequenceTransformProvider.Debug.Sequence"), -1,
	TEXT("Sequence slot to show in detail. -1 shows summary only."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarMaxSequences(
	TEXT("r.AnimSequenceTransformProvider.Debug.MaxSequences"), 32,
	TEXT("Maximum number of sequences shown in the summary."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarMaxEvents(
	TEXT("r.AnimSequenceTransformProvider.Debug.WaterfallRows"), 48,
	TEXT("Maximum historical bitmask rows retained for the selected sequence."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarCellWidth(
	TEXT("r.AnimSequenceTransformProvider.Debug.FrameWidth"), 3,
	TEXT("Pixel width of each uploaded-frame cell."),
	ECVF_RenderThreadSafe);

struct FSequenceHistory
{
	TArray<TArray<uint8>> Rows;
	uint32 NumFrames = 0;
	uint32 LastUploaded = 0;
	uint32 LastSeenFrame = 0;
};

struct FSequenceHistoryKey
{
	const FAnimSequenceTransformProvider* Provider = nullptr;
	const UAnimSequence* Sequence = nullptr;

	bool operator==(const FSequenceHistoryKey& Other) const
	{
		return Provider == Other.Provider && Sequence == Other.Sequence;
	}

	friend uint32 GetTypeHash(const FSequenceHistoryKey& Key)
	{
		return PointerHash(Key.Provider, PointerHash(Key.Sequence));
	}
};

static TMap<FSequenceHistoryKey, FSequenceHistory> Histories;

static FColor FrameColor(uint8 State)
{
	switch (State)
	{
	case 1: return FColor(45, 190, 75, 230);  // uploaded
	case 2: return FColor(230, 165, 35, 230); // requested
	case 3: return FColor(150, 60, 210, 230); // both / transition marker
	default: return FColor(35, 35, 35, 220);
	}
}
}

bool IsAnimSequenceTransformProviderDebugViewEnabled()
{
	return AnimSequenceTransformProviderDebug::CVarEnable.GetValueOnRenderThread();
}

bool IsAnimSequenceTransformProviderBoundsCaptureEnabled()
{
	return AnimSequenceTransformProviderDebug::CVarCaptureBounds.GetValueOnRenderThread();
}

struct FAnimSequenceTransformProviderDebugView::FProviderAccess
{
	using FSequencePair = TPair<const UAnimSequence*, TUniquePtr<FAnimSequenceTransformProvider::FSequence>>;

	static TArray<const FSequencePair*> GetSortedSequences(const FAnimSequenceTransformProvider& Provider)
	{
		TArray<const FSequencePair*> Sequences;
		Sequences.Reserve(Provider.SequenceRegistry.Num());
		for (const FSequencePair& Pair : Provider.SequenceRegistry)
		{
			Sequences.Add(&Pair);
		}
		Sequences.Sort([](const FSequencePair& A, const FSequencePair& B)
		{
			return A.Key->GetPathName() < B.Key->GetPathName();
		});
		return Sequences;
	}
};

FAnimSequenceTransformProviderDebugView::FAnimSequenceTransformProviderDebugView(const FAutoRegister& AutoRegister)
	: FSceneViewExtensionBase(AutoRegister)
{
	EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddLambda([]()
	{
		Instance = nullptr;
	});
}

FAnimSequenceTransformProviderDebugView::~FAnimSequenceTransformProviderDebugView()
{
	if (EnginePreExitHandle.IsValid())
	{
		FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
	}
}

void FAnimSequenceTransformProviderDebugView::SubscribeToPostProcessingPass(
	EPostProcessingPass PassId,
	const FSceneView& View,
	FAfterPassCallbackDelegateArray& InOutPassCallbacks,
	bool bIsPassEnabled)
{
	if (PassId == EPostProcessingPass::VisualizeDepthOfField && AnimSequenceTransformProviderDebug::CVarEnable.GetValueOnRenderThread())
	{
		InOutPassCallbacks.Add(FAfterPassCallbackDelegate::CreateRaw(this, &FAnimSequenceTransformProviderDebugView::PostProcessPass_RenderThread));
	}
}

FScreenPassTexture FAnimSequenceTransformProviderDebugView::PostProcessPass_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FPostProcessMaterialInputs& Inputs)
{
	FScreenPassTextureSlice SceneColorSlice = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
	if (!SceneColorSlice.IsValid())
	{
		return FScreenPassTexture();
	}

	FScreenPassTexture SceneColor(SceneColorSlice);
	FScreenPassRenderTarget Output = Inputs.OverrideOutput;
	if (!Output.IsValid())
	{
		Output = FScreenPassRenderTarget(SceneColor.Texture, SceneColor.ViewRect, View.GetOverwriteLoadAction());
	}
	else
	{
		AddDrawTexturePass(GraphBuilder, View, SceneColorSlice, Output);
	}

	if (!View.Family || !View.Family->Scene || !GEngine)
	{
		return MoveTemp(Output);
	}

	const FScene* Scene = static_cast<const FScene*>(View.Family->Scene);
	const FAnimSequenceTransformProvider* Provider = Scene->GetExtensionPtr<FAnimSequenceTransformProvider>();
	if (!Provider)
	{
		return MoveTemp(Output);
	}

	CaptureHistory(*Provider);
	AddDrawCanvasPass(GraphBuilder, {}, View, Output,
		[this, &View, Provider](FCanvas& Canvas)
		{
			Draw(Canvas, View, *Provider);
		});

	return MoveTemp(Output);
}

void FAnimSequenceTransformProviderDebugView::CaptureHistory(const FAnimSequenceTransformProvider& Provider)
{
	using namespace AnimSequenceTransformProviderDebug;

	for (auto It = Histories.CreateIterator(); It; ++It)
	{
		const bool bSequenceRemoved = It.Key().Provider == &Provider && !Provider.SequenceRegistry.Contains(It.Key().Sequence);
		const bool bProviderRemoved = It.Value().LastSeenFrame + 1 < GFrameNumberRenderThread;
		if (bSequenceRemoved || bProviderRemoved)
		{
			It.RemoveCurrent();
		}
	}

	using FSequencePair = FProviderAccess::FSequencePair;

	const TArray<const FSequencePair*> Sequences = FProviderAccess::GetSortedSequences(Provider);
	const int32 Selected = CVarSelectedSequence.GetValueOnRenderThread();
	if (!Sequences.IsValidIndex(Selected))
	{
		return;
	}

	const FSequencePair& Pair = *Sequences[Selected];
	const FAnimSequenceTransformProvider::FSequence& Sequence = *Pair.Value;
	FSequenceHistory& History = Histories.FindOrAdd({ &Provider, Pair.Key });
	History.LastSeenFrame = GFrameNumberRenderThread;
	if (History.NumFrames != Sequence.NumFrames || Sequence.NumFramesUploaded < History.LastUploaded)
	{
		History.Rows.Reset();
		History.NumFrames = Sequence.NumFrames;
	}

	TArray<uint8> Row;
	Row.SetNumZeroed(Sequence.NumFrames);
	for (uint32 FrameIndex = 0; FrameIndex < Sequence.NumFrames; ++FrameIndex)
	{
		const bool bUploaded = Sequence.FramesUploaded.IsValidIndex(FrameIndex) && Sequence.FramesUploaded[FrameIndex];
		const bool bRequested = Sequence.FramesRequested.IsValidIndex(FrameIndex) && Sequence.FramesRequested[FrameIndex];
		Row[FrameIndex] = bUploaded ? (bRequested ? 3 : 1) : (bRequested ? 2 : 0);
	}

	if (History.Rows.IsEmpty() || History.Rows.Last() != Row)
	{
		History.Rows.Add(MoveTemp(Row));
		while (History.Rows.Num() > FMath::Max(1, CVarMaxEvents.GetValueOnRenderThread()))
		{
			History.Rows.RemoveAt(0);
		}
	}
	History.LastUploaded = Sequence.NumFramesUploaded;
}

namespace AnimSequenceTransformProviderDebug
{
// Columns are placed at explicit offsets: the debug font is proportional, so padded format strings
// do not line up.
static constexpr float ColIndex   = 0.0f;
static constexpr float ColName    = 26.0f;
static constexpr float ColBar     = 236.0f;
static constexpr float BarWidth   = 92.0f;
// Right edges for the numeric columns. ColPct clears ColBar + BarWidth so the percentage never
// lands on top of the bar.
static constexpr float ColPct     = 376.0f;
static constexpr float ColFrames  = 452.0f;
static constexpr float ColPending = 524.0f;
static constexpr float ColStep    = 566.0f;
static constexpr float ColDemand  = 656.0f;
static constexpr float ColValue   = 66.0f;
static constexpr float PanelWidth = 848.0f;

static void DrawText(FCanvas& Canvas, UFont* Font, float X, float Y, const FString& Text, const FColor& Color)
{
	FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font, Color);
	Canvas.DrawItem(Item);
}

static void DrawTextRight(FCanvas& Canvas, UFont* Font, float RightEdge, float Y, const FString& Text, const FColor& Color)
{
	int32 Width = 0;
	int32 Height = 0;
	Font->GetStringHeightAndWidth(Text, Height, Width);
	DrawText(Canvas, Font, RightEdge - Width, Y, Text, Color);
}

static void DrawRect(FCanvas& Canvas, float X, float Y, float W, float H, const FColor& Color)
{
	FCanvasTileItem Tile(FVector2D(X, Y), GWhiteTexture, FVector2D(W, H), Color);
	Tile.BlendMode = SE_BLEND_Translucent;
	Canvas.DrawItem(Tile);
}

static FString ElideText(UFont* Font, const FString& Text, float MaxWidth)
{
	int32 Width = 0;
	int32 Height = 0;
	Font->GetStringHeightAndWidth(Text, Height, Width);
	if (Width <= MaxWidth)
	{
		return Text;
	}

	FString Result = Text;
	while (Result.Len() > 4)
	{
		Result.LeftInline(Result.Len() - 1, EAllowShrinking::No);
		Font->GetStringHeightAndWidth(Result + TEXT("..."), Height, Width);
		if (Width <= MaxWidth)
		{
			break;
		}
	}
	return Result + TEXT("...");
}

static FColor ResidencyColor(float Pct)
{
	if (Pct >= 99.0f) return FColor(120, 220, 130);
	if (Pct >= 50.0f) return FColor(225, 205, 105);
	if (Pct > 0.0f)   return FColor(230, 150, 80);
	return FColor(170, 120, 120);
}
}

void FAnimSequenceTransformProviderDebugView::Draw(FCanvas& Canvas, const FSceneView& View, const FAnimSequenceTransformProvider& Provider)
{
	using namespace AnimSequenceTransformProviderDebug;
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!Font)
	{
		return;
	}

	using FSequencePair = FProviderAccess::FSequencePair;

	const float X = 28.0f;
	const float Line = 15.0f;
	const int32 Selected = CVarSelectedSequence.GetValueOnRenderThread();
	const int32 MaxSequences = FMath::Max(1, CVarMaxSequences.GetValueOnRenderThread());
	const int32 CellWidth = FMath::Max(1, CVarCellWidth.GetValueOnRenderThread());
	const TArray<const FSequencePair*> Sequences = FProviderAccess::GetSortedSequences(Provider);

	const int32 VisibleSequences = FMath::Min(Sequences.Num(), MaxSequences);
	int32 DetailRows = 0;
	if (Sequences.IsValidIndex(Selected) && Selected < VisibleSequences)
	{
		const FSequenceHistory* History = Histories.Find({ &Provider, (*Sequences[Selected]).Key });
		DetailRows = 2 + (History ? History->Rows.Num() : 0);
	}

	const float PanelHeight = (5 + VisibleSequences + Provider.BoundsReadbacks.Num()) * Line + DetailRows * 8.0f + 58.0f;
	DrawRect(Canvas, X - 12.0f, 22.0f, PanelWidth, PanelHeight, FColor(12, 14, 20, 205));

	float Y = 32.0f;
	DrawText(Canvas, Font, X, Y, TEXT("Anim Sequence Streaming"), FColor::White);
	DrawTextRight(Canvas, Font, X + PanelWidth - 24.0f, Y,
		FString::Printf(TEXT("%d sequences"), VisibleSequences), FColor(140, 150, 170));
	Y += Line + 3.0f;

	{
		float LegendX = X;
		auto DrawSwatch = [&Canvas, &LegendX, Y, Font](uint8 State, const TCHAR* Label)
		{
			DrawRect(Canvas, LegendX, Y + 3.0f, 9.0f, 9.0f, FrameColor(State));
			LegendX += 13.0f;
			DrawText(Canvas, Font, LegendX, Y, Label, FColor(150, 158, 175));

			int32 Width = 0;
			int32 Height = 0;
			Font->GetStringHeightAndWidth(Label, Height, Width);
			LegendX += Width + 16.0f;
		};

		DrawSwatch(1, TEXT("uploaded"));
		DrawSwatch(2, TEXT("pending"));
		DrawSwatch(3, TEXT("both"));
		DrawSwatch(0, TEXT("absent"));
		Y += Line + 4.0f;
	}

	const FColor HeaderColor(120, 165, 220);
	DrawText(Canvas, Font, X + ColIndex, Y, TEXT("#"), HeaderColor);
	DrawText(Canvas, Font, X + ColName, Y, TEXT("SEQUENCE"), HeaderColor);
	DrawText(Canvas, Font, X + ColBar, Y, TEXT("RESIDENCY"), HeaderColor);
	DrawTextRight(Canvas, Font, X + ColFrames, Y, TEXT("FRAMES"), HeaderColor);
	DrawTextRight(Canvas, Font, X + ColPending, Y, TEXT("PEND"), HeaderColor);
	DrawText(Canvas, Font, X + ColStep, Y, TEXT("STRIDE"), HeaderColor);
	DrawText(Canvas, Font, X + ColDemand, Y, TEXT("DEMAND"), HeaderColor);
	Y += Line;
	DrawRect(Canvas, X, Y - 2.0f, PanelWidth - 48.0f, 1.0f, FColor(60, 70, 90, 200));
	Y += 3.0f;

	uint32 TotalFrames = 0;
	uint32 UploadedFrames = 0;
	for (const FSequencePair* Pair : Sequences)
	{
		TotalFrames += Pair->Value->NumFrames;
		UploadedFrames += Pair->Value->NumFramesUploaded;
	}

	for (int32 SequenceIndex = 0; SequenceIndex < VisibleSequences; ++SequenceIndex)
	{
		const FSequencePair& Pair = *Sequences[SequenceIndex];
		const FAnimSequenceTransformProvider::FSequence& Sequence = *Pair.Value;

		// Pending is what is still owed, unlike NumFramesRequested which is a cumulative counter.
		uint32 PendingFrames = 0;
		for (uint32 FrameIndex = 0; FrameIndex < Sequence.NumFrames; ++FrameIndex)
		{
			const bool bUploaded = Sequence.FramesUploaded.IsValidIndex(FrameIndex) && Sequence.FramesUploaded[FrameIndex];
			const bool bRequested = Sequence.FramesRequested.IsValidIndex(FrameIndex) && Sequence.FramesRequested[FrameIndex];
			PendingFrames += (bRequested && !bUploaded) ? 1u : 0u;
		}

		const bool bIsSelected = SequenceIndex == Selected;
		if (bIsSelected)
		{
			DrawRect(Canvas, X - 6.0f, Y - 1.0f, PanelWidth - 36.0f, Line, FColor(40, 60, 95, 190));
		}

		const float ResidentPct = Sequence.NumFrames > 0 ? 100.0f * float(Sequence.NumFramesUploaded) / float(Sequence.NumFrames) : 0.0f;
		const FColor RowColor = bIsSelected ? FColor(245, 245, 250) : FColor(198, 202, 212);

		DrawText(Canvas, Font, X + ColIndex, Y, FString::Printf(TEXT("%d"), SequenceIndex), bIsSelected ? FColor(255, 214, 110) : FColor(130, 138, 155));

		const FString Name = Sequence.Sequence ? Sequence.Sequence->GetName() : TEXT("<null>");
		DrawText(Canvas, Font, X + ColName, Y, ElideText(Font, Name, ColBar - ColName - 14.0f), RowColor);

		// Residency bar, so partial streaming reads at a glance instead of by comparing numbers.
		DrawRect(Canvas, X + ColBar, Y + 4.0f, BarWidth, 7.0f, FColor(38, 42, 52, 220));
		if (ResidentPct > 0.0f)
		{
			DrawRect(Canvas, X + ColBar, Y + 4.0f, BarWidth * (ResidentPct / 100.0f), 7.0f, ResidencyColor(ResidentPct));
		}

		DrawTextRight(Canvas, Font, X + ColPct, Y, FString::Printf(TEXT("%.0f%%"), ResidentPct), ResidencyColor(ResidentPct));
		DrawTextRight(Canvas, Font, X + ColFrames, Y, FString::Printf(TEXT("%u/%u"), Sequence.NumFramesUploaded, Sequence.NumFrames), RowColor);
		DrawTextRight(Canvas, Font, X + ColPending, Y,
			PendingFrames > 0 ? FString::Printf(TEXT("%u"), PendingFrames) : TEXT("-"),
			PendingFrames > 0 ? FColor(235, 180, 90) : FColor(105, 112, 128));

		const uint32 CurrentStep = 1u << Sequence.CurrentSampleRateLevel;
		const uint32 TargetStep = 1u << Sequence.TargetSampleRateLevel;
		const FString Stride = CurrentStep == TargetStep
			? FString::Printf(TEXT("1/%u"), CurrentStep)
			: FString::Printf(TEXT("1/%u > 1/%u"), CurrentStep, TargetStep);
		DrawText(Canvas, Font, X + ColStep, Y, Stride, CurrentStep == TargetStep ? RowColor : FColor(150, 190, 235));

		FString Demand;
		FColor DemandColor(105, 112, 128);
		if (Sequence.bPlaybackDemand)
		{
			Demand = TEXT("playback");
			DemandColor = FColor(130, 215, 140);
		}
		else if (Sequence.bBoundsPending || Sequence.bBoundsUploadDemand)
		{
			Demand = Sequence.bBoundsPending ? TEXT("bounds wait") : TEXT("bounds");
			DemandColor = FColor(225, 175, 105);
		}
		else
		{
			Demand = TEXT("idle");
		}
		DrawText(Canvas, Font, X + ColDemand, Y, Demand, DemandColor);
		Y += Line;

		if (bIsSelected)
		{
			Y += 4.0f;
			if (CellWidth >= 2)
			{
				DrawText(Canvas, Font, X + ColName, Y, TEXT("live frame residency"), FColor(120, 165, 220));
				Y += Line;

				const float StripWidth = Sequence.NumFrames * CellWidth;
				DrawRect(Canvas, X + ColName - 2.0f, Y - 2.0f, StripWidth + 4.0f, 12.0f, FColor(22, 25, 33, 220));
				for (uint32 FrameIndex = 0; FrameIndex < Sequence.NumFrames; ++FrameIndex)
				{
					const bool bUploaded = Sequence.FramesUploaded.IsValidIndex(FrameIndex) && Sequence.FramesUploaded[FrameIndex];
					const bool bRequested = Sequence.FramesRequested.IsValidIndex(FrameIndex) && Sequence.FramesRequested[FrameIndex];
					const uint8 State = bUploaded ? (bRequested ? 3 : 1) : (bRequested ? 2 : 0);
					DrawRect(Canvas, X + ColName + FrameIndex * CellWidth, Y, FMath::Max(1.0f, CellWidth - 1.0f), 8.0f, FrameColor(State));
				}
				Y += 14.0f;
			}
			else
			{
				DrawText(Canvas, Font, X + ColName, Y, TEXT("frame cells hidden - raise r.AnimSequenceTransformProvider.Debug.FrameWidth"), FColor(200, 160, 90));
				Y += Line;
			}

			const FSequenceHistory* History = Histories.Find({ &Provider, Pair.Key });
			if (History && !History->Rows.IsEmpty() && CellWidth >= 2)
			{
				DrawText(Canvas, Font, X + ColName, Y, TEXT("history (newest last)"), FColor(120, 165, 220));
				Y += Line;

				for (int32 RowIndex = 0; RowIndex < History->Rows.Num(); ++RowIndex)
				{
					const TArray<uint8>& Row = History->Rows[RowIndex];
					for (int32 FrameIndex = 0; FrameIndex < Row.Num(); ++FrameIndex)
					{
						DrawRect(Canvas, X + ColName + FrameIndex * CellWidth, Y, FMath::Max(1.0f, CellWidth - 1.0f), 4.0f, FrameColor(Row[FrameIndex]));
					}
					Y += 5.0f;
				}
			}
			Y += 6.0f;
		}
	}

	Y += 6.0f;
	DrawRect(Canvas, X, Y, PanelWidth - 48.0f, 1.0f, FColor(60, 70, 90, 200));
	Y += 6.0f;

	const double BufferMB = double(Provider.SequenceTransformAllocator.GetMaxSize() * sizeof(FVector4f)) / (1024.0 * 1024.0);
	const float TotalPct = TotalFrames > 0 ? 100.0f * float(UploadedFrames) / float(TotalFrames) : 0.0f;
	DrawText(Canvas, Font, X, Y, TEXT("TOTAL"), FColor(120, 165, 220));
	DrawText(Canvas, Font, X + ColValue, Y,
		FString::Printf(TEXT("%u/%u frames resident (%.0f%%)   %.2f MB sequence buffer"), UploadedFrames, TotalFrames, TotalPct, BufferMB),
		FColor(198, 202, 212));
	Y += Line;

	DrawText(Canvas, Font, X, Y, TEXT("BOUNDS"), FColor(120, 165, 220));
	if (Provider.BoundsReadbacks.IsEmpty())
	{
		DrawText(Canvas, Font, X + ColValue, Y, TEXT("no readbacks in flight"), FColor(105, 112, 128));
		Y += Line;
	}
	else
	{
		DrawText(Canvas, Font, X + ColValue, Y, FString::Printf(TEXT("%d readback(s) in flight"), Provider.BoundsReadbacks.Num()), FColor(225, 175, 105));
		Y += Line;

		for (int32 ReadbackIndex = 0; ReadbackIndex < Provider.BoundsReadbacks.Num(); ++ReadbackIndex)
		{
			const FAnimSequenceTransformProvider::FBoundsReadback& Readback = Provider.BoundsReadbacks[ReadbackIndex];
			const bool bReady = Readback.Buffer && Readback.Buffer->IsReady();
			const FString Text = FString::Printf(TEXT("[%d] %u result(s), %d request(s), %s"),
				ReadbackIndex, Readback.NumResults, Readback.Requests.Num(),
				bReady ? TEXT("ready") : (Readback.bCopyEnqueued ? TEXT("copy enqueued") : TEXT("waiting")));
			DrawText(Canvas, Font, X + ColValue, Y, Text, bReady ? FColor(130, 215, 140) : FColor(198, 202, 212));
			Y += Line;
		}
	}
}

#endif
