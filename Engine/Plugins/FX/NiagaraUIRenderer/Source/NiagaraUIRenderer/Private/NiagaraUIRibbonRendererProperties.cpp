// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraUIRibbonRendererProperties.h"
#include "NiagaraUIRenderContext.h"
#include "NiagaraConstants.h"
#include "NiagaraEmitterInstance.h"

#include "Widgets/Text/STextBlock.h"
#include "MaterialDomain.h"

#define LOCTEXT_NAMESPACE "NiagaraUIRenderer"

namespace NiagaraUIRibbonRendererPropertiesPrivate
{
	static FORCEINLINE FVector2f SafePerpendicular(const FVector2f& Tangent, const FVector2f& FallbackPerp)
	{
		const float LenSq = Tangent.SizeSquared();
		if (LenSq <= UE_KINDA_SMALL_NUMBER)
		{
			return FallbackPerp;
		}
		const float InvLen = FMath::InvSqrt(LenSq);
		return FVector2f(-Tangent.Y * InvLen, Tangent.X * InvLen);
	}

	static FORCEINLINE void EvaluateHermite2D(const FVector2f& P0, const FVector2f& M0, const FVector2f& P1, const FVector2f& M1, float t, FVector2f& OutPosition, FVector2f& OutTangent)
	{
		const float t2 = t * t;
		const float t3 = t2 * t;
		const float h00 =  2.0f * t3 - 3.0f * t2 + 1.0f;
		const float h10 =         t3 - 2.0f * t2 + t;
		const float h01 = -2.0f * t3 + 3.0f * t2;
		const float h11 =         t3 -        t2;
		OutPosition = h00 * P0 + h10 * M0 + h01 * P1 + h11 * M1;

		const float dh00 =  6.0f * t2 - 6.0f * t;
		const float dh10 =  3.0f * t2 - 4.0f * t + 1.0f;
		const float dh01 = -6.0f * t2 + 6.0f * t;
		const float dh11 =  3.0f * t2 - 2.0f * t;
		OutTangent = dh00 * P0 + dh10 * M0 + dh01 * P1 + dh11 * M1;
	}
}

UNiagaraUIRibbonRendererProperties::UNiagaraUIRibbonRendererProperties()
{
	AttributeBindings =
	{
		&PositionBinding,
		&ColorBinding,
		&RibbonWidthBinding,
		&RibbonIdBinding,
		&RibbonLinkOrderBinding,
		&RendererVisibilityTagBinding,
	};
}

void UNiagaraUIRibbonRendererProperties::PostLoad()
{
	Super::PostLoad();

	if (PositionBinding.GetParamMapBindableVariable().GetName() == NAME_None)
	{
		InitBindings();
	}
}

void UNiagaraUIRibbonRendererProperties::InitBindings()
{
	if (PositionBinding.GetParamMapBindableVariable().GetName() != NAME_None)
	{
		return;
	}

	PositionBinding					= FNiagaraConstants::GetAttributeDefaultBinding(SYS_PARAM_PARTICLES_POSITION);
	ColorBinding					= FNiagaraConstants::GetAttributeDefaultBinding(SYS_PARAM_PARTICLES_COLOR);
	RibbonWidthBinding				= FNiagaraConstants::GetAttributeDefaultBinding(SYS_PARAM_PARTICLES_RIBBONWIDTH);
	RibbonLinkOrderBinding			= FNiagaraConstants::GetAttributeDefaultBinding(SYS_PARAM_PARTICLES_RIBBONLINKORDER);
	RendererVisibilityTagBinding	= FNiagaraConstants::GetAttributeDefaultBinding(SYS_PARAM_PARTICLES_VISIBILITY_TAG);
}

void UNiagaraUIRibbonRendererProperties::GetUsedMaterials(const FNiagaraEmitterInstance* /*EmitterInstance*/, TArray<UMaterialInterface*>& OutMaterials) const
{
	if (Material)
	{
		OutMaterials.AddUnique(Material);
	}
}

#if WITH_EDITORONLY_DATA
void UNiagaraUIRibbonRendererProperties::GetRendererWidgets(const FNiagaraEmitterInstance* InEmitter, TArray<TSharedPtr<SWidget>>& OutWidgets, TSharedPtr<FAssetThumbnailPool> InThumbnailPool) const
{
	TArray<UMaterialInterface*> Materials;
	GetUsedMaterials(InEmitter, Materials);
	CreateRendererWidgetsForAssets(Materials, InThumbnailPool, OutWidgets);
}

void UNiagaraUIRibbonRendererProperties::GetRendererTooltipWidgets(const FNiagaraEmitterInstance* InEmitter, TArray<TSharedPtr<SWidget>>& OutWidgets, TSharedPtr<FAssetThumbnailPool> InThumbnailPool) const
{
	TArray<UMaterialInterface*> Materials;
	GetUsedMaterials(InEmitter, Materials);
	if (Materials.Num() > 0)
	{
		GetRendererWidgets(InEmitter, OutWidgets, InThumbnailPool);
	}
	else
	{
		OutWidgets.Add(
			SNew(STextBlock)
			.Text(LOCTEXT("UIRibbonRendererNoMat", "UI Ribbon Renderer (No Material Set)"))
		);
	}
}

void UNiagaraUIRibbonRendererProperties::GetRendererFeedback(const FVersionedNiagaraEmitter& InEmitter, TArray<FNiagaraRendererFeedback>& OutErrors, TArray<FNiagaraRendererFeedback>& OutWarnings, TArray<FNiagaraRendererFeedback>& OutInfo) const
{
	Super::GetRendererFeedback(InEmitter, OutErrors, OutWarnings, OutInfo);

	if (Material == nullptr || Material->GetBaseMaterial() == nullptr)
	{
		OutErrors.Emplace(
			LOCTEXT("RibbonNoMaterial", "No material is assigned, nothing will render."),
			LOCTEXT("RibbonNoMaterialSummary", "No Material Assigned.")
		);
	}
	else if (Material->GetBaseMaterial()->MaterialDomain != MD_UI)
	{
		OutErrors.Emplace(
			LOCTEXT("RibbonInvalidMaterial", "The current material is invalid: UI ribbon renderers require a UI domain material."),
			LOCTEXT("RibbonInvalidMaterialSummary", "Invalid Material Assigned.")
		);
	}

}

TArray<FNiagaraVariable> UNiagaraUIRibbonRendererProperties::GetBoundAttributes() const
{
	TArray<FNiagaraVariable> BoundAttributes = Super::GetBoundAttributes();

	//-OPT: Can remove this binding if the link ID is valid
	BoundAttributes.AddUnique(SYS_PARAM_PARTICLES_UNIQUE_ID);

	return BoundAttributes;
}
#endif //WITH_EDITORONLY_DATA

void UNiagaraUIRibbonRendererProperties::CacheFromCompiledData(const FNiagaraDataSetCompiledData* CompiledData)
{
	InitParticleDataSetAccessor(PositionDataSetAccessor, CompiledData, PositionBinding);
	InitParticleDataSetAccessor(ColorDataSetAccessor, CompiledData, ColorBinding);
	InitParticleDataSetAccessor(RibbonWidthDataSetAccessor, CompiledData, RibbonWidthBinding);
	InitParticleDataSetAccessor(RibbonIdDataSetAccessor, CompiledData, RibbonIdBinding);
	InitParticleDataSetAccessor(RendererVisibilityTagDataSetAccessor, CompiledData, RendererVisibilityTagBinding);

	static const FName NAME_UniqueID(TEXT("UniqueID"));
	RibbonLinkOrderFloatDataSetAccessor.Init(CompiledData, RibbonLinkOrderBinding.GetDataSetBindableVariable().GetName());
	RibbonLinkOrderInt32DataSetAccessor.Init(nullptr, NAME_None);
	if (!RibbonLinkOrderFloatDataSetAccessor.IsValid())
	{
		RibbonLinkOrderInt32DataSetAccessor.Init(CompiledData, NAME_UniqueID);
	}
}

FNiagaraUIRendererRenderData* UNiagaraUIRibbonRendererProperties::CreateRenderData(const FNiagaraEmitterInstance& EmitterInstance) const
{
	const FNiagaraDataSet& ParticleDataSet = EmitterInstance.GetParticleData();
	FNiagaraDataBuffer* ParticleData = ParticleDataSet.GetCurrentData();
	if (!ParticleData || ParticleData->GetNumInstances() < 2)
	{
		return nullptr;
	}

	UMaterial* BaseMaterial = Material ? Material->GetMaterial() : nullptr;
	if (!BaseMaterial || BaseMaterial->MaterialDomain != MD_UI)
	{
		return nullptr;
	}

	FNiagaraUIRendererRenderData* RenderData = new FNiagaraUIRendererRenderData();
	RenderData->WeakProperties	= this;
	RenderData->DataBuffer		= ParticleData;
	RenderData->WeakMaterial	= Material;
	RenderData->SortOrder		= SortOrderHint;

	return RenderData;
}

void UNiagaraUIRibbonRendererProperties::ExecuteRender(const FNiagaraUIRenderContext& RenderContext, const FNiagaraUIRendererRenderData& RendererRenderData) const
{
	using namespace NiagaraUIRibbonRendererPropertiesPrivate;

	const FNiagaraDataBuffer* ParticleData = RendererRenderData.DataBuffer;
	if (!ParticleData)
	{
		return;
	}

	auto PositionReader			= PositionDataSetAccessor.GetReader(ParticleData);
	auto ColorReader			= ColorDataSetAccessor.GetReader(ParticleData);
	auto WidthReader			= RibbonWidthDataSetAccessor.GetReader(ParticleData);
	auto RibbonIdReader			= RibbonIdDataSetAccessor.GetReader(ParticleData);
	auto LinkOrderFloatReader	= RibbonLinkOrderFloatDataSetAccessor.GetReader(ParticleData);
	auto LinkOrderInt32Reader	= RibbonLinkOrderInt32DataSetAccessor.GetReader(ParticleData);
	auto VisTagReader			= RendererVisibilityTagDataSetAccessor.GetReader(ParticleData);

	const FNiagaraPosition	DefaultPosition	= FNiagaraPosition::ZeroVector;
	const FLinearColor		DefaultColor	= FLinearColor::White;

	// Get renderer vis culled list.
	// NOTE: Indices aliases the RenderContext's ParticleOrderTable scratch buffer.
	// It stays valid until the next call into the render context that touches that
	// table; don't call any context helper that mutates it between here and DrawCustomVerts.
	TArrayView<int32> Indices = RenderContext.CreateCulledParticleIndices(ParticleData->GetNumInstances(), RendererVisibility, VisTagReader);
	if (Indices.Num() < MinParticlesPerRibbon)
	{
		return;
	}

	// Sort into segments by ID and build the runs.
	// TInlineAllocator<8>: typical UI ribbon use case is a handful of ribbons per emitter.
	struct FRibbonRun { int32 Start; int32 Count; };
	TArray<FRibbonRun, TInlineAllocator<8>> Runs;

	if (RibbonIdReader.IsValid())
	{
		// Sort
		Algo::Sort(Indices, [&RibbonIdReader](int32 IndexA, int32 IndexB) { return RibbonIdReader.Get(IndexA) < RibbonIdReader.Get(IndexB); });

		// Build runs
		int32 RunStart = 0;
		int32 CurrentId = RibbonIdReader.Get(Indices[0]);
		for (int32 i = 1; i < Indices.Num(); ++i)
		{
			const int32 NextId = RibbonIdReader.Get(Indices[i]);
			if (NextId != CurrentId)
			{
				const int32 Count = i - RunStart;
				if (Count >= MinParticlesPerRibbon)
				{
					Runs.Add({ RunStart, Count });
				}
				RunStart = i;
				CurrentId = NextId;
			}
		}
		const int32 TailCount = Indices.Num() - RunStart;
		if (TailCount >= MinParticlesPerRibbon)
		{
			Runs.Add({ RunStart, TailCount });
		}
	}
	else
	{
		Runs.Add({ 0, Indices.Num() });
	}

	if (Runs.Num() == 0)
	{
		return;
	}

	// Sort each ribbon's slice along the strip. Prefer the float reader (user wired LinkOrder to
	// a float attribute like NormalizedAge), fall back to int32 (default UniqueID, or user wired
	// to any int32). If neither resolves, leave the slice in emission order.
	// StableSort: equal keys (e.g. NormalizedAge ties on co-spawned particles) must keep a
	// consistent order across frames to avoid vertex-swap flicker.
	const bool bDescending = (SortMode == ENiagaraSortMode::CustomDecending);
	if (SortMode != ENiagaraSortMode::None)
	{
		if (LinkOrderFloatReader.IsValid())
		{
			for (const FRibbonRun& Run : Runs)
			{
				TArrayView<int32> Slice = Indices.Slice(Run.Start, Run.Count);
				Algo::StableSort(Slice, [&LinkOrderFloatReader, bDescending](int32 IndexA, int32 IndexB)
				{
					// NaN-safe: NaN compares false against everything, which would break strict
					// weak ordering and make sort UB. Coerce to 0 so they cluster at one end.
					float A = LinkOrderFloatReader.Get(IndexA);
					float B = LinkOrderFloatReader.Get(IndexB);
					if (FMath::IsNaN(A)) { A = 0.0f; }
					if (FMath::IsNaN(B)) { B = 0.0f; }
					return bDescending ? (A > B) : (A < B);
				});
			}
		}
		else if (LinkOrderInt32Reader.IsValid())
		{
			for (const FRibbonRun& Run : Runs)
			{
				TArrayView<int32> Slice = Indices.Slice(Run.Start, Run.Count);
				Algo::StableSort(Slice, [&LinkOrderInt32Reader, bDescending](int32 IndexA, int32 IndexB)
				{
					const int32 A = LinkOrderInt32Reader.Get(IndexA);
					const int32 B = LinkOrderInt32Reader.Get(IndexB);
					return bDescending ? (A > B) : (A < B);
				});
			}
		}
	}

	// Pre-compute per-run data: screen positions, Catmull-Rom tangents at each particle,
	// and the subdivision count per segment. We do this in a first pass so we can size
	// the scratch vertex/index buffers exactly before emitting.
	// TInlineAllocator<64>: most UI ribbons have well under 64 particles; this avoids a
	// heap alloc in the common case. <8> on RunData matches the Runs allocator.
	struct FRunPrecompute
	{
		TArray<FVector2f, TInlineAllocator<64>> ScreenPositions;
		TArray<FVector2f, TInlineAllocator<64>> ParticleTangents;
		TArray<int32,     TInlineAllocator<64>> SegmentSubs;
		float TotalCurveLength = 0.0f;
		int32 TotalSubSegments = 0;
	};
	TArray<FRunPrecompute, TInlineAllocator<8>> RunData;
	RunData.SetNum(Runs.Num());

	const bool bNeedsCurveLength = (UVMode == ENiagaraUIRibbonUVMode::Stretch);

	int32 TotalVertexPairs = 0;
	int32 GlobalSubSegments = 0;

	for (int32 RunIdx = 0; RunIdx < Runs.Num(); ++RunIdx)
	{
		const FRibbonRun& Run = Runs[RunIdx];
		FRunPrecompute& Pre = RunData[RunIdx];

		// Runs were filtered against MinParticlesPerRibbon (clamped >= 2) when built;
		// the loops below assume at least one segment.
		checkSlow(Run.Count >= 2);

		Pre.ScreenPositions.SetNumUninitialized(Run.Count);
		for (int32 i = 0; i < Run.Count; ++i)
		{
			const int32 ParticleIndex = Indices[Run.Start + i];
			Pre.ScreenPositions[i] = RenderContext.PositionToScreen(PositionReader.GetSafe(ParticleIndex, DefaultPosition));
		}

		// Catmull-Rom tangent at each particle (tension 0.5). Endpoints mirror their
		// neighbor, which collapses to the chord vector — gives a straight line for
		// 2-particle ribbons.
		Pre.ParticleTangents.SetNumUninitialized(Run.Count);
		Pre.ParticleTangents[0]             = Pre.ScreenPositions[1]             - Pre.ScreenPositions[0];
		Pre.ParticleTangents[Run.Count - 1] = Pre.ScreenPositions[Run.Count - 1] - Pre.ScreenPositions[Run.Count - 2];
		for (int32 i = 1; i < Run.Count - 1; ++i)
		{
			Pre.ParticleTangents[i] = (Pre.ScreenPositions[i + 1] - Pre.ScreenPositions[i - 1]) * 0.5f;
		}

		// Per-segment subdivision count + cumulative curve length (used to normalize Stretch UVs).
		// The length is summed by evaluating the same Hermite samples the emit pass will, so the
		// V denominator matches the V numerator exactly even when smoothing is on.
		const int32 NumSegments = Run.Count - 1;
		Pre.SegmentSubs.SetNumUninitialized(NumSegments);
		const int32 ClampedMaxSubs = FMath::Clamp(MaxSubdivisionsPerSegment, 1, 16);
		const float TargetSegLen = FMath::Max(SmoothingTargetSegmentLength, 1.0f);

		for (int32 i = 0; i < NumSegments; ++i)
		{
			const FVector2f& P0 = Pre.ScreenPositions[i];
			const FVector2f& P1 = Pre.ScreenPositions[i + 1];
			const FVector2f& M0 = Pre.ParticleTangents[i];
			const FVector2f& M1 = Pre.ParticleTangents[i + 1];

			int32 K = 1;
			switch (SmoothingMode)
			{
				case ENiagaraUIRibbonSmoothingMode::None:
					K = 1;
					break;
				case ENiagaraUIRibbonSmoothingMode::Fixed:
					K = ClampedMaxSubs;
					break;
				case ENiagaraUIRibbonSmoothingMode::AdaptiveByScreenLength:
				{
					const float ChordLen = (P1 - P0).Size();
					K = FMath::Clamp(FMath::CeilToInt32(ChordLen / TargetSegLen), 1, ClampedMaxSubs);
					break;
				}
			}
			checkSlow(K >= 1);
			Pre.SegmentSubs[i] = K;
			Pre.TotalSubSegments += K;

			// Curve length is only consumed by Stretch UV normalization. Skip the
			// per-sub-step Hermite evaluation when the emit pass won't use it.
			if (bNeedsCurveLength)
			{
				FVector2f PrevSample = P0;
				FVector2f UnusedTangent;
				for (int32 k = 1; k <= K; ++k)
				{
					const float t = float(k) / float(K);
					FVector2f Sample;
					EvaluateHermite2D(P0, M0, P1, M1, t, Sample, UnusedTangent);
					Pre.TotalCurveLength += (Sample - PrevSample).Size();
					PrevSample = Sample;
				}
			}
		}

		// Vertex pairs: one per particle + one extra per (K-1) interior sub-step in each segment.
		// Equivalent to: 1 + sum(K_i). Sub-segment count is sum(K_i).
		TotalVertexPairs += 1 + Pre.TotalSubSegments;
		GlobalSubSegments += Pre.TotalSubSegments;
	}

	const int32 TotalVerts   = TotalVertexPairs * 2;
	const int32 TotalIndices = GlobalSubSegments * 6;

	FNiagaraUIRendererScratchBuffers Scratch = RenderContext.GetScratchBuffers(TotalVerts, TotalIndices);
	Scratch.ScratchVertices.SetNumUninitialized(TotalVerts);
	Scratch.ScratchIndices.SetNumUninitialized(TotalIndices);

	const FVector2f DefaultPerp(0.0f, 1.0f);
	int32 VertexCursor = 0;
	int32 IndexCursor  = 0;

	for (int32 RunIdx = 0; RunIdx < Runs.Num(); ++RunIdx)
	{
		const FRibbonRun&      Run = Runs[RunIdx];
		const FRunPrecompute&  Pre = RunData[RunIdx];

		float     CumulativeLength = 0.0f;
		FVector2f PrevPerp     = DefaultPerp;
		FVector2f PrevPosition = Pre.ScreenPositions[0];
		bool      bHasEmittedInRun = false;

		const int32 NumSegments = Run.Count - 1;
		for (int32 SegIdx = 0; SegIdx < NumSegments; ++SegIdx)
		{
			const FVector2f& P0 = Pre.ScreenPositions[SegIdx];
			const FVector2f& P1 = Pre.ScreenPositions[SegIdx + 1];
			const FVector2f& M0 = Pre.ParticleTangents[SegIdx];
			const FVector2f& M1 = Pre.ParticleTangents[SegIdx + 1];

			const int32        ParticleA = Indices[Run.Start + SegIdx];
			const int32        ParticleB = Indices[Run.Start + SegIdx + 1];
			const float        WidthA = WidthReader.GetSafe(ParticleA, DefaultWidth);
			const float        WidthB = WidthReader.GetSafe(ParticleB, DefaultWidth);
			const FLinearColor ColorA = ColorReader.GetSafe(ParticleA, DefaultColor);
			const FLinearColor ColorB = ColorReader.GetSafe(ParticleB, DefaultColor);

			const int32 K       = Pre.SegmentSubs[SegIdx];
			checkSlow(K >= 1);
			// First segment emits k=0 (start endpoint); subsequent segments skip k=0
			// because it coincides with the previous segment's k=K end vertex.
			const int32 KStart  = (SegIdx == 0) ? 0 : 1;

			for (int32 k = KStart; k <= K; ++k)
			{
				const float t = float(k) / float(K);
				FVector2f Position;
				FVector2f Tangent;
				EvaluateHermite2D(P0, M0, P1, M1, t, Position, Tangent);

				const FVector2f Perp = SafePerpendicular(Tangent, PrevPerp);
				PrevPerp = Perp;

				const float        Width = FMath::Lerp(WidthA, WidthB, t);
				const FLinearColor Color = FMath::Lerp(ColorA, ColorB, t);
				const float        HalfWidth  = RenderContext.SizeToScreen(FVector2f(Width, 0.0f)).X * 0.5f;

				if (bHasEmittedInRun)
				{
					CumulativeLength += (Position - PrevPosition).Size();
				}
				PrevPosition = Position;

				float V = 0.0f;
				switch (UVMode)
				{
					case ENiagaraUIRibbonUVMode::Stretch:
						V = (Pre.TotalCurveLength > 0.0f) ? (CumulativeLength / Pre.TotalCurveLength) : 0.0f;
						break;
					case ENiagaraUIRibbonUVMode::Tiled:
						V = (TilingScreenLength > 0.0f) ? (CumulativeLength / TilingScreenLength) : 0.0f;
						break;
				}

				const FColor    PackedColor = Color.ToFColor(false);
				const FVector2f LeftPos  = Position + Perp * HalfWidth;
				const FVector2f RightPos = Position - Perp * HalfWidth;

				FSlateVertex& VLeft  = Scratch.ScratchVertices[VertexCursor + 0];
				FSlateVertex& VRight = Scratch.ScratchVertices[VertexCursor + 1];

				VLeft.Position		= LeftPos;
				VLeft.TexCoords[0]	= 0.0f;
				VLeft.TexCoords[1]	= V;
				VLeft.TexCoords[2]	= 0.0f;
				VLeft.TexCoords[3]	= 0.0f;
				VLeft.MaterialTexCoords.X = 0.0f;
				VLeft.MaterialTexCoords.Y = 0.0f;
				VLeft.PixelSize[0]	= 0;
				VLeft.PixelSize[1]	= 0;
				VLeft.Color			= PackedColor;

				VRight.Position		= RightPos;
				VRight.TexCoords[0]	= 1.0f;
				VRight.TexCoords[1]	= V;
				VRight.TexCoords[2]	= 0.0f;
				VRight.TexCoords[3]	= 0.0f;
				VRight.MaterialTexCoords.X = 0.0f;
				VRight.MaterialTexCoords.Y = 0.0f;
				VRight.PixelSize[0]	= 0;
				VRight.PixelSize[1]	= 0;
				VRight.Color		= PackedColor;

				if (bHasEmittedInRun)
				{
					const SlateIndex V0L = VertexCursor - 2;
					const SlateIndex V0R = VertexCursor - 1;
					const SlateIndex V1L = VertexCursor + 0;
					const SlateIndex V1R = VertexCursor + 1;

					Scratch.ScratchIndices[IndexCursor + 0] = V0L;
					Scratch.ScratchIndices[IndexCursor + 1] = V1L;
					Scratch.ScratchIndices[IndexCursor + 2] = V1R;

					Scratch.ScratchIndices[IndexCursor + 3] = V0L;
					Scratch.ScratchIndices[IndexCursor + 4] = V1R;
					Scratch.ScratchIndices[IndexCursor + 5] = V0R;

					IndexCursor += 6;
				}

				VertexCursor += 2;
				bHasEmittedInRun = true;
			}
		}
	}

	RenderContext.DrawCustomVerts(Material);
}

#undef LOCTEXT_NAMESPACE
