// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassCommonTypes.h"
#include "MassEntityQuery.h"
#include "MassEntityTypes.h"
#include "MassProcessor.h"

#include "MassCharacterDebug.generated.h"

class APlayerController;
class UCanvas;
class ULineBatchComponent;

#if WITH_MASSGAMEPLAY_DEBUG

namespace UE::Mass::Characters::Debug
{
	/** Bitmask categories for MassCharacter debug visualization */
	enum class EMassCharacterDebugCategory : uint32
	{
		None           = 0,
		Representation = 1 << 0,  // Pawn vs Mass entity state, swap transition progress
		Interpolation  = 1 << 1,  // Extrapolated vs actual position, chase speed, lerp alpha, velocity
		Significance   = 1 << 2,  // Client-recalculated distance, view angle, significance score
		Animation      = 1 << 3,  // Current animation index, VAT/ISKM mode
		Network        = 1 << 4,  // Network ID, last received location delta, replication staleness

		Default        = Representation | Significance,
		All            = Representation | Interpolation | Significance | Animation | Network,
	};
	ENUM_CLASS_FLAGS(EMassCharacterDebugCategory);

	/** Per-entity debug data accumulated each frame */
	struct FMassCharacterDebugData
	{
		TArray<FString, TInlineAllocator<8>> DebugLines;
		FColor BoxColor = FColor::White;
		FVector TextWorldLocation = FVector::ZeroVector;
	};

	// Console variables - declared here, defined in MassCharacterDebug.cpp
	extern int32 GDebugEnable;
	extern int32 GDebugCategories;
	extern float GDebugMaxDistance;

	// Full size (cm) of the per-entity debug box. Defaults fit a humanoid Character capsule (~84 wide, ~176 tall).
	// Used as the fallback when an archetype does not have UMassCharacterDebugVisualizationTrait.
	extern FVector GDebugBoxSize;

	inline bool IsDebugEnabled() { return GDebugEnable != 0; }
	inline bool IsCategoryEnabled(EMassCharacterDebugCategory Category) { return (static_cast<uint32>(GDebugCategories) & static_cast<uint32>(Category)) != 0; }

	/** Override the global debug box size (full size, not half-extents). Use the trait for per-archetype overrides. */
	MASSCHARACTERSRUNTIME_API void SetDebugBoxSize(const FVector& NewBoxSize);
}

#endif // WITH_MASSGAMEPLAY_DEBUG

/**
 * Client-side processor that draws debug boxes and text for MassCharacter entities.
 *
 * Debug box color indicates representation state:
 *   Green   = Full pawn representation (HighRes/LowRes spawned actor)
 *   Cyan    = Mass entity (ISM/ISKM mesh instance)
 *   Yellow  = Pawn spawned but vis not yet enabled (Mass -> Pawn transition)
 *   Red     = No representation
 *   Magenta = Sentinel for unexpected EMassRepresentationType value (file a bug)
 *
 * Debug text lines are contributed per-category and can be extended by other processors
 * via AddDebugText().
 *
 * Controlled by console variables:
 *   mass.characters.debug.Enable      - Master toggle (0/1)
 *   mass.characters.debug.Categories  - Bitmask of enabled categories
 *   mass.characters.debug.MaxDistance  - Max draw distance from camera
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Character Debug Visualization"))
class UMassCharacterDebugVisualizationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UMassCharacterDebugVisualizationProcessor();

#if WITH_MASSGAMEPLAY_DEBUG
	/**
	 * Allow other processors to contribute debug text for a specific entity.
	 * Text is accumulated per-frame and cleared at the start of each Execute.
	 * Must be called from the game thread, scoped to the World whose debug processor will draw it.
	 * The processor runs in EMassProcessingPhase::FrameEnd, so anything contributed earlier in the
	 * frame (PrePhysics through PostPhysics) gets picked up; FrameEnd-or-later contributions are dropped.
	 */
	static void AddDebugText(const UWorld* World, FMassEntityHandle EntityHandle, UE::Mass::Characters::Debug::EMassCharacterDebugCategory Category, const FString& Text);
#endif // WITH_MASSGAMEPLAY_DEBUG

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;
	virtual void BeginDestroy() override;

	FMassEntityQuery EntityQuery;

#if WITH_MASSGAMEPLAY_DEBUG
	/** Render-thread-friendly text overlay via UDebugDrawService, fires every viewport draw (including PIE pause). */
	void DrawDebugTextCallback(UCanvas* Canvas, APlayerController* PC);

	FDelegateHandle DebugTextDrawHandle;
#endif // WITH_MASSGAMEPLAY_DEBUG

private:
	// Dedicated line batcher we Flush() each frame, so moving entities don't ghost.
	// The world viewport flush only touches the World/Foreground batchers (not custom ones),
	// so this survives PIE pause naturally — pause stops Execute, so we don't Flush either.
	// Declared unconditionally so UHT can parse the UPROPERTY; only populated in WITH_MASSGAMEPLAY_DEBUG builds.
	UPROPERTY(Transient)
	TObjectPtr<ULineBatchComponent> DebugLineBatcher;

#if WITH_MASSGAMEPLAY_DEBUG
	// Per-world accumulator (one processor instance per phase manager).
	TMap<FMassEntityHandle, UE::Mass::Characters::Debug::FMassCharacterDebugData> DebugDataMap;
#endif // WITH_MASSGAMEPLAY_DEBUG
};
