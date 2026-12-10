// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureOrbitScoring.h"

#include "HAL/ConsoleManager.h"
#include "Math/Vector.h"

constexpr int32 STENCIL_VISIBILITY_THRESHOLD = 5;

// ---------------------------------------------------------------------------
// Scoring CVars — defined here (exactly one TU) because TAutoConsoleVariable
// cannot be defined in a header without causing multiple-definition linker errors.
// NormalizeAndScore and both ScoreView overloads read these, so they all live here.
// ---------------------------------------------------------------------------

static TAutoConsoleVariable<float> GScoreWeightCoverage(
	TEXT("SemanticSearch.CaptureVisuals.Score.WeightCoverage"),
	0.3f,
	TEXT("Weight for fill rate (fraction of frame occupied by target pixels)."));
static TAutoConsoleVariable<float> GScoreWeightVisibility(
	TEXT("SemanticSearch.CaptureVisuals.Score.WeightVisibility"),
	1.0f,
	TEXT("Weight for visibility score: average of (fraction of primitives visible by stencil) "
	     "and (fraction appearing as spatially distinct connected regions)."));
static TAutoConsoleVariable<float> GScoreWeightDepth(
	TEXT("SemanticSearch.CaptureVisuals.Score.WeightDepth"),
	0.3f,
	TEXT("Weight for depth variance (coefficient of variation of target pixel depths)."));
static TAutoConsoleVariable<float> GScoreWeightNormals(
	TEXT("SemanticSearch.CaptureVisuals.Score.WeightNormals"),
	0.1f,
	TEXT("Weight for normal diversity (fraction of orientation hemisphere bins occupied)."));

// ---------------------------------------------------------------------------
// Shared helpers — called by both ScoreView overloads after mask decoding.
// ---------------------------------------------------------------------------

static int32 CountRegions(const TArray<bool>& Fg, int32 W, int32 H)
{
	const int32 Total = W * H;
	TArray<bool> Visited;
	Visited.SetNumZeroed(Total);
	TArray<int32> Stack;
	Stack.Reserve(Total);
	int32 NRegions = 0;

	constexpr int32 DX[8] = { -1,  0,  1, -1,  1, -1,  0,  1 };
	constexpr int32 DY[8] = { -1, -1, -1,  0,  0,  1,  1,  1 };

	for (int32 Start = 0; Start < Total; ++Start)
	{
		if (!Fg[Start] || Visited[Start]) continue;
		++NRegions;
		Stack.Reset();
		Stack.Add(Start);
		Visited[Start] = true;
		while (Stack.Num() > 0)
		{
			const int32 Idx = Stack.Pop(EAllowShrinking::No);
			const int32 X   = Idx % W;
			const int32 Y   = Idx / W;
			for (int32 d = 0; d < 8; ++d)
			{
				const int32 NX = X + DX[d];
				const int32 NY = Y + DY[d];
				if (NX < 0 || NX >= W || NY < 0 || NY >= H) continue;
				const int32 NIdx = NY * W + NX;
				if (!Fg[NIdx] || Visited[NIdx]) continue;
				Visited[NIdx] = true;
				Stack.Add(NIdx);
			}
		}
	}
	return NRegions;
}

static void AccumulateDepthScore(
	const TArray<bool>& Fg, int32 Total,
	const TArray<FLinearColor>& DepthPixels, float CamDistCm,
	FCaptureVisualsCandidateScore& Out, float& WeightedSum, float& TotalWeight)
{
	if (DepthPixels.IsEmpty()) return;

	TArray<float> MaskedDepths;
	MaskedDepths.Reserve(Total);
	for (int32 i = 0; i < Total; ++i)
		if (Fg[i] && i < DepthPixels.Num())
			MaskedDepths.Add(DepthPixels[i].R);

	if (MaskedDepths.Num() <= 1 || CamDistCm <= 0.f) return;

	MaskedDepths.Sort();
	const int32 N          = MaskedDepths.Num();
	const float P05        = MaskedDepths[FMath::FloorToInt(0.05f * (N - 1))];
	const float P95        = MaskedDepths[FMath::CeilToInt( 0.95f * (N - 1))];
	const float DepthScore = FMath::Min((P95 - P05) / CamDistCm, 1.f);
	Out.DepthCVScore = DepthScore;

	const float WDepth = GScoreWeightDepth.GetValueOnGameThread();
	WeightedSum += WDepth * DepthScore;
	TotalWeight += WDepth;
}

static void AccumulateNormalScore(
	const TArray<bool>& Fg, int32 Total, int32 WhiteCount,
	const TArray<FLinearColor>& NormalPixels,
	FCaptureVisualsCandidateScore& Out, float& WeightedSum, float& TotalWeight)
{
	if (NormalPixels.IsEmpty() || WhiteCount <= 0) return;

	int32 BinCounts[6] = {};
	for (int32 i = 0; i < Total; ++i)
	{
		if (!Fg[i] || i >= NormalPixels.Num()) continue;
		const FVector N(NormalPixels[i].R, NormalPixels[i].G, NormalPixels[i].B);
		if (N.SizeSquared() < 1e-6f) continue;
		const float AX = FMath::Abs(N.X), AY = FMath::Abs(N.Y), AZ = FMath::Abs(N.Z);
		if      (AX >= AY && AX >= AZ) BinCounts[N.X > 0.f ? 0 : 1]++;
		else if (AY >  AX && AY >= AZ) BinCounts[N.Y > 0.f ? 2 : 3]++;
		else                           BinCounts[N.Z > 0.f ? 4 : 5]++;
	}

	const int32 MinPixelsPerBin      = FMath::Max(1, (int32)(WhiteCount * 0.05f));
	int32       FilledBins           = 0;
	for (int32 b = 0; b < 6; ++b)
		if (BinCounts[b] >= MinPixelsPerBin) FilledBins++;

	const float NormalDiversityScore = FMath::Clamp((FilledBins - 1) / 3.f, 0.f, 1.f);
	Out.NormalDiversityScore = NormalDiversityScore;
	const float WNormals = GScoreWeightNormals.GetValueOnGameThread();
	WeightedSum += WNormals * NormalDiversityScore;
	TotalWeight += WNormals;
}

// ---------------------------------------------------------------------------
// NormalizeAndScore
// Normalizes each scoring term across the candidate batch to [0,1], then
// recomputes Score as a weighted average of the normalized terms.
// ---------------------------------------------------------------------------

void NormalizeAndScore(TArray<FCaptureVisualsCandidateScore>& Candidates)
{
	if (Candidates.IsEmpty()) return;

	float MinCov = FLT_MAX, MaxCov = -FLT_MAX;
	float MinVis = FLT_MAX, MaxVis = -FLT_MAX;
	float MinDep = FLT_MAX, MaxDep = -FLT_MAX;
	float MinNrm = FLT_MAX, MaxNrm = -FLT_MAX;
	for (const FCaptureVisualsCandidateScore& C : Candidates)
	{
		MinCov = FMath::Min(MinCov, C.CoverageScore);         MaxCov = FMath::Max(MaxCov, C.CoverageScore);
		MinVis = FMath::Min(MinVis, C.VisibilityScore);       MaxVis = FMath::Max(MaxVis, C.VisibilityScore);
		MinDep = FMath::Min(MinDep, C.DepthCVScore);          MaxDep = FMath::Max(MaxDep, C.DepthCVScore);
		MinNrm = FMath::Min(MinNrm, C.NormalDiversityScore);  MaxNrm = FMath::Max(MaxNrm, C.NormalDiversityScore);
	}

	const float WCov     = GScoreWeightCoverage.GetValueOnGameThread();
	const float WVis     = GScoreWeightVisibility.GetValueOnGameThread();
	const float WDepth   = GScoreWeightDepth.GetValueOnGameThread();
	const float WNormals = GScoreWeightNormals.GetValueOnGameThread();

	for (FCaptureVisualsCandidateScore& C : Candidates)
	{
		float WeightedSum = 0.f;
		float TotalWeight = 0.f;

		auto AddTerm = [&](float W, float V, float Lo, float Hi)
		{
			if (W <= 0.f || Hi - Lo <= UE_SMALL_NUMBER) return;
			WeightedSum += W * (V - Lo) / (Hi - Lo);
			TotalWeight += W;
		};

		AddTerm(WCov,     C.CoverageScore,       MinCov, MaxCov);
		AddTerm(WVis,     C.VisibilityScore,      MinVis, MaxVis);
		AddTerm(WDepth,   C.DepthCVScore,         MinDep, MaxDep);
		AddTerm(WNormals, C.NormalDiversityScore, MinNrm, MaxNrm);

		if (TotalWeight > 0.f)
			C.Score = WeightedSum / TotalWeight;
		// else: no term discriminates (single candidate or all weights zero) — keep raw ScoreView score.
	}
}

// ---------------------------------------------------------------------------
// ScoreView — FColor overload (shared-stencil path)
// ---------------------------------------------------------------------------

FCaptureVisualsCandidateScore ScoreView(
	const TArray<FColor>& MaskPixels, int32 W, int32 H, int32 ExpectedRegions,
	const TArray<FLinearColor>& DepthPixels, const TArray<FLinearColor>& NormalPixels,
	float CamDistCm, int32 MaskThreshold)
{
	FCaptureVisualsCandidateScore Out;
	const int32 Total = W * H;
	if (MaskPixels.Num() < Total) return Out;

	TArray<bool> Fg;
	Fg.SetNumZeroed(Total);
	int32 WhiteCount = 0;
	for (int32 i = 0; i < Total; ++i)
	{
		if (MaskPixels[i].R >= MaskThreshold)
		{
			Fg[i] = true;
			++WhiteCount;
		}
	}

	Out.WhiteRatio = (float)WhiteCount / Total;
	Out.bAllBlack  = (WhiteCount == 0);
	if (Out.bAllBlack) return Out;

	const int32 NRegions    = CountRegions(Fg, W, H);
	Out.CoverageScore       = (float)WhiteCount / Total;
	Out.VisibilityScore     = FMath::Min((float)NRegions / FMath::Max(ExpectedRegions, 1), 1.f);

	const float WCov  = GScoreWeightCoverage.GetValueOnGameThread();
	const float WVis  = GScoreWeightVisibility.GetValueOnGameThread();
	float WeightedSum = WCov * Out.CoverageScore + WVis * Out.VisibilityScore;
	float TotalWeight = WCov + WVis;

	AccumulateDepthScore  (Fg, Total, DepthPixels,  CamDistCm,  Out, WeightedSum, TotalWeight);
	AccumulateNormalScore (Fg, Total, WhiteCount, NormalPixels,  Out, WeightedSum, TotalWeight);

	if (TotalWeight > 0.f)
		Out.Score = WeightedSum / TotalWeight;
	return Out;
}

// ---------------------------------------------------------------------------
// ScoreView — FLinearColor overload (per-actor stencil path)
// ---------------------------------------------------------------------------

FCaptureVisualsCandidateScore ScoreView(
	const TArray<FLinearColor>& FloatMaskPixels, int32 W, int32 H, int32 NumPrims,
	const TArray<FLinearColor>& DepthPixels, const TArray<FLinearColor>& NormalPixels, float CamDistCm)
{
	FCaptureVisualsCandidateScore Out;
	const int32 Total = W * H;
	if (FloatMaskPixels.Num() < Total || NumPrims <= 0) return Out;

	TArray<int32> PrimCounts;
	PrimCounts.SetNumZeroed(NumPrims);
	TArray<bool> Fg;
	Fg.SetNumZeroed(Total);
	int32 WhiteCount = 0;
	for (int32 i = 0; i < Total; ++i)
	{
		const int32 ID = FMath::RoundToInt(FloatMaskPixels[i].R * 255.0f);
		if (ID > 0 && ID <= NumPrims)
		{
			PrimCounts[ID - 1]++;
			Fg[i] = true;
			WhiteCount++;
		}
	}

	Out.WhiteRatio = (float)WhiteCount / Total;
	Out.bAllBlack  = (WhiteCount == 0);
	if (Out.bAllBlack) return Out;

	int32 VisiblePrims = 0;
	for (int32 Count : PrimCounts)
		if (Count >= STENCIL_VISIBILITY_THRESHOLD)
			VisiblePrims++;

	const int32 NRegions       = CountRegions(Fg, W, H);
	const float PrimFraction   = FMath::Min((float)VisiblePrims / FMath::Max(NumPrims, 1), 1.f);
	const float RegionFraction = FMath::Min((float)NRegions     / FMath::Max(NumPrims, 1), 1.f);
	Out.CoverageScore   = (float)WhiteCount / Total;
	Out.VisibilityScore = (PrimFraction + RegionFraction) * 0.5f;

	const float WCov  = GScoreWeightCoverage.GetValueOnGameThread();
	const float WVis  = GScoreWeightVisibility.GetValueOnGameThread();
	float WeightedSum = WCov * Out.CoverageScore + WVis * Out.VisibilityScore;
	float TotalWeight = WCov + WVis;

	AccumulateDepthScore  (Fg, Total, DepthPixels,  CamDistCm,  Out, WeightedSum, TotalWeight);
	AccumulateNormalScore (Fg, Total, WhiteCount, NormalPixels,  Out, WeightedSum, TotalWeight);

	if (TotalWeight > 0.f)
		Out.Score = WeightedSum / TotalWeight;
	return Out;
}
