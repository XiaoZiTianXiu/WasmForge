// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FXSystemComponent.h"
#include "FXSystemAsset.h"
#include "HAL/IConsoleManager.h"
#include "Misc/LargeWorldRenderPosition.h"
#include "Misc/App.h"

float GFXLWCTileRecache = 2;
FAutoConsoleVariableRef CVarFXLWCTileRecache(
	TEXT("fx.LWCTileRecache"),
	GFXLWCTileRecache,
	TEXT("When we cross this number of LWC tiles from where we started the FX we need to recache the LWC tile to avoid artifacts.\n")
	TEXT("When this occurs the system may need to reset, cull particles too far away, or do some additional processing to handle it.\n")
	TEXT("Set to 0 to disable."),
	ECVF_Default);

UFXSystemComponent::UFXSystemComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{}

bool UFXSystemComponent::RequiresLWCTileRecache(const FVector3f CurrentTile, const FVector CurrentLocation)
{
	bool bNeedsRecache = false;
	const float TileRecache = GFXLWCTileRecache;
	if (TileRecache > 0.0f)
	{
		const FVector3f ActorTile = FLargeWorldRenderScalar::GetTileFor(CurrentLocation);
		const float MaxMovement = (CurrentTile - ActorTile).GetAbs().GetMax();
		bNeedsRecache = MaxMovement >= TileRecache;
	}
	return bNeedsRecache;
}

void UFXSystemComponent::PrecacheAssetPSOs(UFXSystemAsset* FXSystemAsset)
{
#if UE_WITH_PSO_PRECACHING
	if (!FApp::CanEverRender() || (!IsComponentPSOPrecachingEnabled()) || FXSystemAsset == nullptr || bPSOPrecacheCalled)
	{
		return;
	}
	bPSOPrecacheCalled = true;
	FXSystemAsset->PrecacheAssetPSOs();

	FGraphEventRef GraphEvent = FXSystemAsset->GetPrecachePSOsEvent();

	check(IsInGameThread() || IsInParallelGameThread());

	PSOPrecacheComponentData.Reset();

	// The asset will keep the Precache events alive, but these might be over. Avoid delaying scene proxy creation if everything is finished
	bool bAllEventsDone = GraphEvent == nullptr || GraphEvent->IsComplete();

	TArray<FMaterialPSOPrecacheRequestID> MaterialPSOPrecacheRequestIDs;
	FGraphEventArray PSOPrecacheCompileEvents;
	if (!bAllEventsDone)
	{
		MaterialPSOPrecacheRequestIDs.Append(FXSystemAsset->GetMaterialPSOPrecacheRequestIDs());
		PSOPrecacheCompileEvents.Add(GraphEvent);
	}

	SetMaterialPSOPrecacheData(MaterialPSOPrecacheRequestIDs, PSOPrecacheCompileEvents);
#endif // UE_WITH_PSO_PRECACHING
}
