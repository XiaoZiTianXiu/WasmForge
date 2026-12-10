// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Delegates/IDelegateInstance.h"
#include "IGameplayProvider.h"
#include "IRewindDebuggerExtension.h"
#include "RewindDebuggerSettings.h"
#include "RewindDebuggerViewPlayers.h"
#include "UObject/WeakObjectPtr.h"

class ACameraActor;
class APlayerController;
class IConsoleObject;
class UCanvas;
class UToolMenu;
class UWorld;
enum class ECheckBoxState : uint8;

// Rewind debugger extension for camera support: replays the recorded camera, follows the selected actor, and debug draws every traced player's
// recorded view (frustum, camera axes and an optional path trail).

class FRewindDebuggerCamera : public IRewindDebuggerExtension
{
public:


	FRewindDebuggerCamera();
	virtual ~FRewindDebuggerCamera();
	void Initialize();
	void Shutdown();

	virtual void Update(float DeltaTime, IRewindDebugger* RewindDebugger) override;
	virtual void Clear(IRewindDebugger* RewindDebugger) override;
	virtual FString GetName() { return TEXT("RewindDebuggerCamera"); }

	ERewindDebuggerCameraMode CameraMode() const;
	void SetCameraMode(ERewindDebuggerCameraMode Mode);
	
private:

	void MakeCameraModeMenu(UToolMenu* InMenu);
	void SetReplayPlayerId(uint64 InPlayerId);
	ECheckBoxState GetReplayPlayerCheckState(uint64 InPlayerId) const;
	uint64 ResolveReplayPlayerId() const;

	void UpdateViewDraw(IRewindDebugger* RewindDebugger);
	void ToggleDrawViews();
	void ToggleDrawTrail();
	ECheckBoxState GetDrawViewsCheckState() const;
	ECheckBoxState GetDrawTrailCheckState() const;
	bool CanToggleDrawTrail() const;

	void SetDebugDrawRegistered(bool bRegistered);
	void DebugDraw(UCanvas* Canvas, APlayerController* PlayerController) const;
	void ResetDrawState();

	bool bLastPositionValid;
	FVector LastPosition;

	/** Trace time of the last camera update; the viewport moves freely while this matches the scrub time. */
	double LastCameraScrubTime = -1.0;

	/** Player whose recorded view is replayed. Unset means the first player traced. */
	TOptional<uint64> ReplayPlayerId;
	FRewindDebuggerViewPlayers ViewPlayers;

	TWeakObjectPtr<ACameraActor> CameraActor;

	struct FPlayerView
	{
		bool bHasView = false;
		FViewMessage View{};
		TArray<FVector> Trail;
	};

	bool bDrawViews = false;
	bool bDrawTrail = false;

	/** Inputs of the last view draw timeline read; a mismatch with the current state triggers a re-read. */
	double LastDrawTraceTime = -1.0;
	bool bLastReadHadTrail = false;

	/** Event count of the view timeline at the last view draw read; growth means new data, and possibly new players. */
	uint64 LastViewEventCount = 0;

	/** Bounds the re-reads at one trace time when some player never gets a view. */
	double RetryTraceTime = -1.0;
	int32 LateDataRetries = 0;

	TWeakObjectPtr<UWorld> WorldToVisualize;

	/** Parallel to ViewPlayers.PlayerIds, so the index picks the player's color. */
	TArray<FPlayerView> PlayerViews;

	/** Frame in which DebugDraw last submitted lines; every viewport callback in a frame draws into the same world, so later ones skip. */
	mutable uint64 LastDrawFrame = 0;

	FDelegateHandle DebugDrawDelegateHandle;
	TArray<IConsoleObject*> ConsoleObjects;
};
