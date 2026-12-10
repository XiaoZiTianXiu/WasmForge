// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "NiagaraUIRendererProperties.h"
#include "NiagaraUIRibbonRendererProperties.generated.h"

UENUM()
enum class ENiagaraUIRibbonUVMode : uint8
{
	// UV.V stretches 0..1 evenly across the ribbon's segments.
	Stretch,
	// UV.V tiles along the ribbon, one tile per TilingScreenLength pixels of screen-space length.
	Tiled,
};

UENUM()
enum class ENiagaraUIRibbonSmoothingMode : uint8
{
	// No curve smoothing — segments are straight chords between particles. Cheapest.
	None,
	// Each segment is subdivided MaxSubdivisionsPerSegment times. Constant cost regardless of segment length.
	Fixed,
	// Each segment's subdivision count is chosen by screen-space length / SmoothingTargetSegmentLength, capped by MaxSubdivisionsPerSegment. Recommended default.
	AdaptiveByScreenLength,
};

// Niagara Renderer for ribbons in the UI (Slate / UMG). Draws a per-particle strip per RibbonId in screen space against the Slate widget geometry.
UCLASS(EditInlineNew, meta=(DisplayName="UI Ribbon Renderer", PrioritizeCategories="Material Bindings Ribbon Sorting"))
class UNiagaraUIRibbonRendererProperties : public UNiagaraUIRendererProperties
{
	GENERATED_BODY()

public:
	UNiagaraUIRibbonRendererProperties();

	//~ BEGIN: UNiagaraRendererProperties interface
	virtual void GetUsedMaterials(const FNiagaraEmitterInstance* EmitterInstance, TArray<UMaterialInterface*>& OutMaterials) const override;
	virtual void PostLoad() override;
#if WITH_EDITORONLY_DATA
	virtual void GetRendererWidgets(const FNiagaraEmitterInstance* InEmitter, TArray<TSharedPtr<SWidget>>& OutWidgets, TSharedPtr<FAssetThumbnailPool> InThumbnailPool) const override;
	virtual void GetRendererTooltipWidgets(const FNiagaraEmitterInstance* InEmitter, TArray<TSharedPtr<SWidget>>& OutWidgets, TSharedPtr<FAssetThumbnailPool> InThumbnailPool) const override;
	virtual void GetRendererFeedback(const FVersionedNiagaraEmitter& InEmitter, TArray<FNiagaraRendererFeedback>& OutErrors, TArray<FNiagaraRendererFeedback>& OutWarnings, TArray<FNiagaraRendererFeedback>& OutInfo) const override;
	virtual TArray<FNiagaraVariable> GetBoundAttributes() const override;
#endif
	virtual void CacheFromCompiledData(const FNiagaraDataSetCompiledData* CompiledData) override;
	//~ END: UNiagaraRendererProperties interface

	//~ BEGIN: UNiagaraUIRendererProperties interface
	virtual FNiagaraUIRendererRenderData* CreateRenderData(const FNiagaraEmitterInstance& EmitterInstance) const override;
	virtual void ExecuteRender(const FNiagaraUIRenderContext& RenderContext, const FNiagaraUIRendererRenderData& RendererRenderData) const override;
	virtual void InitBindings() override;
	//~ END: UNiagaraUIRendererProperties interface

public:
	UPROPERTY(EditAnywhere, Category="Material")
	TObjectPtr<UMaterialInterface> Material;

	/** Width applied to each ribbon vertex when RibbonWidthBinding is unset. */
	UPROPERTY(EditAnywhere, Category="Ribbon", meta=(ClampMin="0.0"))
	float DefaultWidth = 10.0f;

	/** Ribbons with fewer than this many particles after culling are skipped. */
	UPROPERTY(EditAnywhere, Category="Ribbon", meta=(ClampMin="2"))
	int32 MinParticlesPerRibbon = 2;

	UPROPERTY(EditAnywhere, Category="UV")
	ENiagaraUIRibbonUVMode UVMode = ENiagaraUIRibbonUVMode::Stretch;

	/** Screen-space length, in pixels, of one V tile when UVMode is Tiled. */
	UPROPERTY(EditAnywhere, Category="UV", meta=(ClampMin="1.0", EditCondition="UVMode==ENiagaraUIRibbonUVMode::Tiled", EditConditionHides))
	float TilingScreenLength = 64.0f;

	/** Catmull-Rom smoothing strategy. Use Adaptive (default) so dense ribbons stay cheap and sparse ribbons get curved. */
	UPROPERTY(EditAnywhere, Category="Smoothing")
	ENiagaraUIRibbonSmoothingMode SmoothingMode = ENiagaraUIRibbonSmoothingMode::AdaptiveByScreenLength;

	/** Upper bound on subdivisions per segment. Fixed uses this directly; Adaptive caps the per-segment count to this. */
	UPROPERTY(EditAnywhere, Category="Smoothing", meta=(ClampMin="1", ClampMax="16", EditCondition="SmoothingMode!=ENiagaraUIRibbonSmoothingMode::None", EditConditionHides))
	int32 MaxSubdivisionsPerSegment = 8;

	/** Target sub-segment length in screen-space pixels (Adaptive only). Smaller values produce smoother curves with more vertices. */
	UPROPERTY(EditAnywhere, Category="Smoothing", meta=(ClampMin="1.0", EditCondition="SmoothingMode==ENiagaraUIRibbonSmoothingMode::AdaptiveByScreenLength", EditConditionHides))
	float SmoothingTargetSegmentLength = 16.0f;

	/** Per-ribbon ordering of particles along the strip. None = emission order. */
	UPROPERTY(EditAnywhere, Category="Sorting And Visibility")
	ENiagaraSortMode SortMode = ENiagaraSortMode::CustomAscending;

	/** If a render visibility tag is present, particles whose tag matches this value will be visible in this renderer. */
	UPROPERTY(EditAnywhere, Category="Sorting And Visibility")
	uint32 RendererVisibility = 0;

	UPROPERTY(EditAnywhere, Category="Bindings")
	FNiagaraVariableAttributeBinding PositionBinding;

	UPROPERTY(EditAnywhere, Category="Bindings")
	FNiagaraVariableAttributeBinding ColorBinding;

	UPROPERTY(EditAnywhere, Category="Bindings")
	FNiagaraVariableAttributeBinding RibbonWidthBinding;

	/** Particles with the same RibbonID form one strip. Bind to an int32 attribute; leave unset to treat all particles as one ribbon. */
	UPROPERTY(EditAnywhere, Category="Bindings")
	FNiagaraVariableAttributeBinding RibbonIdBinding;

	/** Particles within a ribbon are sorted along the strip by this float attribute. Defaults to Particles.RibbonLinkOrder. When the bound attribute isn't present on the emitter, the renderer falls back to Particles.UniqueID (int32) for stable, tie-free ordering. */
	UPROPERTY(EditAnywhere, Category="Bindings")
	FNiagaraVariableAttributeBinding RibbonLinkOrderBinding;

	UPROPERTY(EditAnywhere, Category="Bindings")
	FNiagaraVariableAttributeBinding RendererVisibilityTagBinding;

private:
	FNiagaraDataSetAccessor<FNiagaraPosition>	PositionDataSetAccessor;
	FNiagaraDataSetAccessor<FLinearColor>		ColorDataSetAccessor;
	FNiagaraDataSetAccessor<float>				RibbonWidthDataSetAccessor;
	FNiagaraDataSetAccessor<int32>				RibbonIdDataSetAccessor;
	FNiagaraDataSetAccessor<float>				RibbonLinkOrderFloatDataSetAccessor;
	FNiagaraDataSetAccessor<int32>				RibbonLinkOrderInt32DataSetAccessor;
	FNiagaraDataSetAccessor<int32>				RendererVisibilityTagDataSetAccessor;
};
