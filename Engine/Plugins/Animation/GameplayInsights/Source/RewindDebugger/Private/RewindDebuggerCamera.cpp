// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerCamera.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Common/ProviderLock.h"
#include "Debug/DebugDrawService.h"
#include "DrawDebugHelpers.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "IGameplayProvider.h"
#include "Insights/IUnrealInsightsModule.h"
#include "IRewindDebugger.h"
#include "LevelEditor.h"
#include "RewindDebuggerModule.h"
#include "Modules/ModuleManager.h"
#include "SLevelViewport.h"
#include "Styling/SlateTypes.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "TraceServices/Model/Frames.h"

#define LOCTEXT_NAMESPACE "RewindDebuggerCamera"

namespace UE::RewindDebuggerCamera::Private
{
	constexpr double FrustumDepth = 150.0;
	constexpr float AxesScale = 40.0f;
	constexpr float FrustumThickness = 1.5f;
	constexpr double TrailSeconds = 10.0;
	constexpr int32 MaxLateDataRetries = 30;

	// A longer gap between consecutive camera samples is a teleport or respawn, so the trail breaks there.
	constexpr double TrailBreakDistance = 2000.0;

	void DrawViewFrustum(const UWorld* World, const FViewMessage& View, const FColor& Color)
	{
		const FRotationMatrix Axes(View.Rotation);
		const FVector Forward = Axes.GetScaledAxis(EAxis::X);
		const FVector Right = Axes.GetScaledAxis(EAxis::Y);
		const FVector Up = Axes.GetScaledAxis(EAxis::Z);

		// The traced FOV is horizontal.
		const double HalfWidth = FrustumDepth * FMath::Tan(FMath::DegreesToRadians(View.Fov * 0.5));
		const double HalfHeight = View.AspectRatio > UE_KINDA_SMALL_NUMBER ? HalfWidth / View.AspectRatio : HalfWidth;

		const FVector Center = View.Position + Forward * FrustumDepth;
		constexpr int32 NumCorners = 4;
		const FVector Corners[NumCorners] =
		{
			Center + Right * HalfWidth + Up * HalfHeight,
			Center - Right * HalfWidth + Up * HalfHeight,
			Center - Right * HalfWidth - Up * HalfHeight,
			Center + Right * HalfWidth - Up * HalfHeight,
		};

		for (int32 CornerIndex = 0; CornerIndex < NumCorners; ++CornerIndex)
		{
			const FVector& NextCorner = Corners[(CornerIndex + 1) % NumCorners];
			DrawDebugLine(World, View.Position, Corners[CornerIndex], Color, false, -1.0f, SDPG_World, FrustumThickness);
			DrawDebugLine(World, Corners[CornerIndex], NextCorner, Color, false, -1.0f, SDPG_World, FrustumThickness);
		}

		// Marks the top edge so roll is readable.
		DrawDebugLine(World, Center + Up * HalfHeight, Center + Up * HalfHeight * 1.3, Color, false, -1.0f, SDPG_World, FrustumThickness);

		DrawDebugCoordinateSystem(World, View.Position, View.Rotation, AxesScale, false, -1.0f, SDPG_World, FrustumThickness);
	}

	void DrawTrail(const UWorld* World, const TArray<FVector>& Trail, const FColor& Color)
	{
		for (int32 PointIndex = 1; PointIndex < Trail.Num(); ++PointIndex)
		{
			if (FVector::DistSquared(Trail[PointIndex - 1], Trail[PointIndex]) > FMath::Square(TrailBreakDistance))
			{
				continue;
			}

			DrawDebugLine(World, Trail[PointIndex - 1], Trail[PointIndex], Color, false, -1.0f, SDPG_World, FrustumThickness);
		}
	}

	void RefreshViewPlayers(const IRewindDebugger* RewindDebugger, FRewindDebuggerViewPlayers& OutViewPlayers)
	{
		const TraceServices::IAnalysisSession* Session = RewindDebugger ? RewindDebugger->GetAnalysisSession() : nullptr;
		if (const IGameplayProvider* GameplayProvider = Session ? Session->ReadProvider<IGameplayProvider>("GameplayProvider") : nullptr)
		{
			TraceServices::FProviderReadScopeLock ProviderReadScope(*GameplayProvider);
			GameplayProvider->ReadViewTimeline([&OutViewPlayers](const IGameplayProvider::ViewTimeline& TimelineData)
			{
				OutViewPlayers.Update(TimelineData);
			});
		}
	}
}

FRewindDebuggerCamera::FRewindDebuggerCamera()
	: bLastPositionValid(false)
	, LastPosition()
{
}

FRewindDebuggerCamera::~FRewindDebuggerCamera()
{
	if (UToolMenus* Menus = UToolMenus::Get())
	{
		if (UToolMenu* Menu = Menus->FindMenu(FRewindDebuggerModule::MainToolBarName))
		{
			Menu->RemoveSection("CameraControls");
		}
	}
}

void FRewindDebuggerCamera::Initialize()
{
	UToolMenu* ToolBar = UToolMenus::Get()->ExtendMenu(FRewindDebuggerModule::MainToolBarName);
	FToolMenuSection& Section = ToolBar->AddSection("CameraControls", FText::GetEmpty(), FToolMenuInsert("CategoriesControls", EToolMenuInsertType::Before));

	Section.AddEntry(FToolMenuEntry::InitComboButton(
		"CameraMode",
		FUIAction(),
		FNewToolMenuDelegate::CreateRaw(this, &FRewindDebuggerCamera::MakeCameraModeMenu),
		LOCTEXT("CameraModeLabel", "Camera Mode"),
		LOCTEXT("CameraModeTooltip", "Choose how the viewport camera behaves during playback"),
		FSlateIcon("RewindDebuggerStyle", "RewindDebugger.Camera")
	));

	ConsoleObjects.Add(IConsoleManager::Get().RegisterConsoleVariableRef(TEXT("RewindDebugger.Camera.DrawViews"), bDrawViews,
		TEXT("Draw the recorded view frustum of every traced player at the Rewind Debugger scrub time (same as the Preview menu toggle).")));
	ConsoleObjects.Add(IConsoleManager::Get().RegisterConsoleVariableRef(TEXT("RewindDebugger.Camera.DrawTrail"), bDrawTrail,
		TEXT("Also draw each recorded camera's recent path when RewindDebugger.Camera.DrawViews is on.")));

	UToolMenu* PreviewMenu = UToolMenus::Get()->ExtendMenu(FRewindDebuggerModule::PreviewMenuName);
	FToolMenuSection& PreviewSection = PreviewMenu->FindOrAddSection("PreviewCameras", LOCTEXT("CamerasSectionLabel", "Recorded Cameras"));

	PreviewSection.AddMenuEntry("DrawCameraViews",
		LOCTEXT("DrawCameraViewsLabel", "View Frustums"),
		LOCTEXT("DrawCameraViewsTooltip", "Draw the recorded view frustum and camera axes of every traced player at the current time, one color per player"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateRaw(this, &FRewindDebuggerCamera::ToggleDrawViews),
			FCanExecuteAction(),
			FGetActionCheckState::CreateRaw(this, &FRewindDebuggerCamera::GetDrawViewsCheckState)),
		EUserInterfaceActionType::ToggleButton);

	PreviewSection.AddMenuEntry("DrawCameraTrail",
		LOCTEXT("DrawCameraTrailLabel", "View Path Trail"),
		FText::Format(LOCTEXT("DrawCameraTrailTooltip", "Also draw each recorded camera's path over the {0} seconds before the current time"),
			FText::AsNumber(UE::RewindDebuggerCamera::Private::TrailSeconds)),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateRaw(this, &FRewindDebuggerCamera::ToggleDrawTrail),
			FCanExecuteAction::CreateRaw(this, &FRewindDebuggerCamera::CanToggleDrawTrail),
			FGetActionCheckState::CreateRaw(this, &FRewindDebuggerCamera::GetDrawTrailCheckState)),
		EUserInterfaceActionType::ToggleButton);
}

void FRewindDebuggerCamera::Shutdown()
{
	SetDebugDrawRegistered(false);

	for (IConsoleObject* ConsoleObject : ConsoleObjects)
	{
		IConsoleManager::Get().UnregisterConsoleObject(ConsoleObject);
	}
	ConsoleObjects.Reset();

	if (UToolMenus* Menus = UToolMenus::TryGet())
	{
		if (UToolMenu* PreviewMenu = Menus->FindMenu(FRewindDebuggerModule::PreviewMenuName))
		{
			PreviewMenu->RemoveSection("PreviewCameras");
		}
	}
}

void FRewindDebuggerCamera::MakeCameraModeMenu(UToolMenu* InMenu)
{
	FToolMenuSection& Section = InMenu->FindOrAddSection("CameraMode", LOCTEXT("CameraModeLabel", "Camera Mode"));

	Section.AddEntry(FToolMenuEntry::InitMenuEntry("CameraModeDisabled",
		LOCTEXT("Camera Mode Disabled", "Disabled"),
		LOCTEXT("CameraModeDisabledTooltip", "Camera moves freely, no automatic tracking"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateRaw(this, &FRewindDebuggerCamera::SetCameraMode, ERewindDebuggerCameraMode::Disabled),
			FCanExecuteAction(),
			FGetActionCheckState::CreateLambda([this]
				{
					return CameraMode() == ERewindDebuggerCameraMode::Disabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				}
			)
		),
		EUserInterfaceActionType::Check
	));

	Section.AddEntry(FToolMenuEntry::InitMenuEntry("CameraModeFollow",
		LOCTEXT("Camera Mode Follow", "Follow Target Actor"),
		LOCTEXT("CameraModeFollowTooltip", "Camera offset stays fixed relative to the selected actor as it moves through the recording"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateRaw(this, &FRewindDebuggerCamera::SetCameraMode, ERewindDebuggerCameraMode::FollowTargetActor),
			FCanExecuteAction(),
			FGetActionCheckState::CreateLambda([this]
				{
					return CameraMode() == ERewindDebuggerCameraMode::FollowTargetActor ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				}
			)
		),
		EUserInterfaceActionType::Check
	));

	Section.AddEntry(FToolMenuEntry::InitMenuEntry("CameraModeReplay",
		LOCTEXT("Camera Mode Recorded", "Replay Recorded Camera"),
		LOCTEXT("CameraModeReplayTooltip", "Locks the viewport to the recorded in-game camera, replaying its exact position and rotation"),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateRaw(this, &FRewindDebuggerCamera::SetCameraMode, ERewindDebuggerCameraMode::Replay),
			FCanExecuteAction(),
			FGetActionCheckState::CreateLambda([this]
				{
					return CameraMode() == ERewindDebuggerCameraMode::Replay ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				}
			)
		),
		EUserInterfaceActionType::Check
	));

	// Splitscreen and multi-client PIE trace one view per local player; pick which one the replay follows.
	UE::RewindDebuggerCamera::Private::RefreshViewPlayers(IRewindDebugger::Instance(), ViewPlayers);
	if (ViewPlayers.PlayerIds.Num() > 1)
	{
		FToolMenuSection& PlayerSection = InMenu->FindOrAddSection("ReplayPlayer", LOCTEXT("ReplayPlayerLabel", "Recorded Player"));
		for (int32 PlayerIndex = 0; PlayerIndex < ViewPlayers.PlayerIds.Num(); ++PlayerIndex)
		{
			const uint64 PlayerId = ViewPlayers.PlayerIds[PlayerIndex];
			PlayerSection.AddEntry(FToolMenuEntry::InitMenuEntry(FName(*FString::Printf(TEXT("ReplayPlayer%llu"), PlayerId)),
				FText::Format(LOCTEXT("ReplayPlayerEntry", "Player {0} ({1})"), FText::AsNumber(PlayerIndex + 1), FRewindDebuggerViewPlayers::GetPlayerColorName(PlayerIndex)),
				FText::Format(LOCTEXT("ReplayPlayerEntryTooltip", "Replay the camera recorded for traced player id {0}"), FText::FromString(LexToString(PlayerId))),
				FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateRaw(this, &FRewindDebuggerCamera::SetReplayPlayerId, PlayerId),
					FCanExecuteAction(),
					FGetActionCheckState::CreateRaw(this, &FRewindDebuggerCamera::GetReplayPlayerCheckState, PlayerId)
				),
				EUserInterfaceActionType::Check
			));
		}
	}
}

void FRewindDebuggerCamera::SetReplayPlayerId(const uint64 InPlayerId)
{
	ReplayPlayerId = InPlayerId;
	LastCameraScrubTime = -1.0;
}

ECheckBoxState FRewindDebuggerCamera::GetReplayPlayerCheckState(const uint64 InPlayerId) const
{
	return ResolveReplayPlayerId() == InPlayerId ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

uint64 FRewindDebuggerCamera::ResolveReplayPlayerId() const
{
	if (ReplayPlayerId.IsSet() && ViewPlayers.PlayerIds.Contains(ReplayPlayerId.GetValue()))
	{
		return ReplayPlayerId.GetValue();
	}
	return ViewPlayers.PlayerIds.IsEmpty() ? 0 : ViewPlayers.PlayerIds[0];
}

void FRewindDebuggerCamera::Clear(IRewindDebugger* RewindDebugger)
{
	bLastPositionValid = false;
	LastCameraScrubTime = -1.0;
	// ReplayPlayerId is kept: Clear also runs on a display world switch, and ResolveReplayPlayerId falls back when the id is gone.
	ViewPlayers.Reset();
	ResetDrawState();
}

ERewindDebuggerCameraMode FRewindDebuggerCamera::CameraMode() const
{
	return URewindDebuggerSettings::Get().CameraMode;
}

void FRewindDebuggerCamera::SetCameraMode(ERewindDebuggerCameraMode InMode)
{
	FLevelEditorModule& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
	SLevelViewport* LevelViewport = LevelEditor.GetFirstActiveLevelViewport().Get();
	FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();

	URewindDebuggerSettings& RewindDebuggerSettings = URewindDebuggerSettings::Get();
	
	if (RewindDebuggerSettings.CameraMode == ERewindDebuggerCameraMode::Replay && InMode != ERewindDebuggerCameraMode::Replay)
	{
		LevelViewportClient.SetActorLock(nullptr);
	}
	else if (RewindDebuggerSettings.CameraMode == ERewindDebuggerCameraMode::Replay)
	{
		if (CameraActor.IsValid())
		{
			LevelViewportClient.SetActorLock(CameraActor.Get());
		}
	}
	
	RewindDebuggerSettings.CameraMode = InMode;
	RewindDebuggerSettings.Modify();
	RewindDebuggerSettings.SaveConfig();
}

void FRewindDebuggerCamera::Update(float DeltaTime, IRewindDebugger* RewindDebugger)
{
	if (RewindDebugger->IsPIESimulating() || RewindDebugger->GetRecordingDuration() == 0.0)
	{
		bLastPositionValid = false;
		ResetDrawState();
		return;
	}

	UpdateViewDraw(RewindDebugger);

	if (const TraceServices::IAnalysisSession* Session = RewindDebugger->GetAnalysisSession())
	{
		const double CurrentTraceTime = RewindDebugger->CurrentTraceTime();

		if (CurrentTraceTime != LastCameraScrubTime)
		{
			bool bCameraTraceDataFound = false;

			FLevelEditorModule& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
			if (SLevelViewport* LevelViewport = LevelEditor.GetFirstActiveLevelViewport().Get())
			{
				FLevelEditorViewportClient& LevelViewportClient = LevelViewport->GetLevelViewportClient();

				FVector TargetActorPosition;
				const bool bTargetActorPositionValid = RewindDebugger->GetRootObjectPosition(TargetActorPosition);

				if (CameraMode() == ERewindDebuggerCameraMode::FollowTargetActor)
				{
					// Follow Actor mode: apply position changes from the target actor to the camera
					if (bTargetActorPositionValid)
					{
						if(bLastPositionValid)
						{
							LevelViewportClient.SetViewLocation(LevelViewportClient.GetViewLocation() + TargetActorPosition - LastPosition);
						}
					}
				}

				// always update the camera actor to the replay values even if it isn't locked
				if (const IGameplayProvider* GameplayProvider = Session->ReadProvider<IGameplayProvider>("GameplayProvider"))
				{
					TraceServices::FProviderReadScopeLock ProviderReadScope(*GameplayProvider);
					GameplayProvider->ReadViewTimeline([&bCameraTraceDataFound, this, RewindDebugger, CurrentTraceTime, Session](const IGameplayProvider::ViewTimeline& TimelineData)
					{
						ViewPlayers.Update(TimelineData);
						const uint64 PlayerId = ResolveReplayPlayerId();

						bool bFrameFound;
						TraceServices::FFrame Frame;
						{
							TraceServices::FAnalysisSessionReadScope SessionReadScope(*Session);
							const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*Session);
							bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, CurrentTraceTime, Frame);
						}

						if (bFrameFound)
						{
							TimelineData.EnumerateEvents(Frame.StartTime, Frame.EndTime,
								[&bCameraTraceDataFound, this, RewindDebugger, PlayerId](double InStartTime, double InEndTime, uint32 InDepth, const FViewMessage& ViewMessage)
								{
									if (ViewMessage.PlayerId != PlayerId)
									{
										return TraceServices::EEventEnumerate::Continue;
									}

									if (!CameraActor.IsValid())
									{
										FActorSpawnParameters SpawnParameters;
										SpawnParameters.ObjectFlags |= RF_Transient;
										if (UWorld* World = RewindDebugger->GetWorldToVisualize())
										{
											CameraActor = World->SpawnActor<ACameraActor>(ViewMessage.Position, ViewMessage.Rotation, SpawnParameters);
											CameraActor->SetActorLabel("RewindDebuggerCamera");
										}
									}

									if (CameraActor.IsValid())
									{
										UCameraComponent* Camera = CameraActor->GetCameraComponent();
										Camera->SetWorldLocationAndRotation(ViewMessage.Position, ViewMessage.Rotation);
										Camera->SetFieldOfView(ViewMessage.Fov);
										Camera->SetAspectRatio(ViewMessage.AspectRatio);
									}

									bCameraTraceDataFound = true;

									return TraceServices::EEventEnumerate::Stop;
								});
						}
					});
				}

				if (CameraMode() == ERewindDebuggerCameraMode::Replay)
				{
					if (CameraActor.IsValid())
					{
						LevelViewportClient.SetActorLock(CameraActor.Get());
					}
				}

				LastPosition = TargetActorPosition;
				bLastPositionValid = bTargetActorPositionValid;

				if (bCameraTraceDataFound) // don't update this if there was no trace data found, because when first pausing, it can take a few frames for latest data to get processed
				{
					// only update camera in playback or scrubbing when the time has changed (allow free movement when paused)
					LastCameraScrubTime = CurrentTraceTime;
				}
			}
		}
	}
}

void FRewindDebuggerCamera::ToggleDrawViews()
{
	bDrawViews = !bDrawViews;
}

void FRewindDebuggerCamera::ToggleDrawTrail()
{
	bDrawTrail = !bDrawTrail;
}

ECheckBoxState FRewindDebuggerCamera::GetDrawViewsCheckState() const
{
	return bDrawViews ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

ECheckBoxState FRewindDebuggerCamera::GetDrawTrailCheckState() const
{
	return bDrawTrail ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

bool FRewindDebuggerCamera::CanToggleDrawTrail() const
{
	return bDrawViews;
}

void FRewindDebuggerCamera::UpdateViewDraw(IRewindDebugger* RewindDebugger)
{
	using namespace UE::RewindDebuggerCamera::Private;

	if (!bDrawViews)
	{
		ResetDrawState();
		return;
	}

	const TraceServices::IAnalysisSession* Session = RewindDebugger->GetAnalysisSession();
	const IGameplayProvider* GameplayProvider = Session ? Session->ReadProvider<IGameplayProvider>("GameplayProvider") : nullptr;
	if (GameplayProvider == nullptr)
	{
		ResetDrawState();
		return;
	}

	WorldToVisualize = RewindDebugger->GetWorldToVisualize();
	SetDebugDrawRegistered(true);

	uint64 NumViewEvents = 0;
	{
		TraceServices::FProviderReadScopeLock CountReadScope(*GameplayProvider);
		GameplayProvider->ReadViewTimeline([&NumViewEvents](const IGameplayProvider::ViewTimeline& TimelineData)
		{
			NumViewEvents = TimelineData.GetEventCount();
		});
	}

	const double CurrentTraceTime = RewindDebugger->CurrentTraceTime();
	if (CurrentTraceTime == LastDrawTraceTime && bDrawTrail == bLastReadHadTrail && NumViewEvents == LastViewEventCount)
	{
		return;
	}
	LastViewEventCount = NumViewEvents;
	// PlayerViews is about to be overwritten, so the cached time no longer describes it until the read completes.
	LastDrawTraceTime = -1.0;
	if (CurrentTraceTime != RetryTraceTime || bDrawTrail != bLastReadHadTrail)
	{
		RetryTraceTime = CurrentTraceTime;
		LateDataRetries = 0;
	}
	bLastReadHadTrail = bDrawTrail;

	TraceServices::FFrame Frame;
	bool bFrameFound;
	{
		TraceServices::FAnalysisSessionReadScope SessionReadScope(*Session);
		bFrameFound = TraceServices::ReadFrameProvider(*Session).GetFrameFromTime(TraceFrameType_Game, CurrentTraceTime, Frame);
	}

	TraceServices::FProviderReadScopeLock ProviderReadScope(*GameplayProvider);
	GameplayProvider->ReadViewTimeline([this, bFrameFound, CurrentTraceTime, &Frame](const IGameplayProvider::ViewTimeline& TimelineData)
	{
		ViewPlayers.Update(TimelineData);

		PlayerViews.SetNum(ViewPlayers.PlayerIds.Num());
		for (FPlayerView& PlayerView : PlayerViews)
		{
			PlayerView.bHasView = false;
			PlayerView.Trail.Reset();
		}

		if (!bFrameFound)
		{
			return;
		}

		TimelineData.EnumerateEvents(Frame.StartTime, Frame.EndTime,
			[this](double InStartTime, double InEndTime, uint32 InDepth, const FViewMessage& ViewMessage)
			{
				const int32 PlayerIndex = ViewPlayers.PlayerIds.IndexOfByKey(ViewMessage.PlayerId);
				if (PlayerViews.IsValidIndex(PlayerIndex) && !PlayerViews[PlayerIndex].bHasView)
				{
					PlayerViews[PlayerIndex].View = ViewMessage;
					PlayerViews[PlayerIndex].bHasView = true;
				}
				return TraceServices::EEventEnumerate::Continue;
			});

		if (bDrawTrail)
		{
			TimelineData.EnumerateEvents(CurrentTraceTime - TrailSeconds, CurrentTraceTime,
				[this](double InStartTime, double InEndTime, uint32 InDepth, const FViewMessage& ViewMessage)
				{
					const int32 PlayerIndex = ViewPlayers.PlayerIds.IndexOfByKey(ViewMessage.PlayerId);
					if (PlayerViews.IsValidIndex(PlayerIndex))
					{
						PlayerViews[PlayerIndex].Trail.Add(ViewMessage.Position);
					}
					return TraceServices::EEventEnumerate::Continue;
				});
		}
	});

	// Data for the newest frames can arrive a few ticks late, so keep re-reading until every tracked player has a view at this time. A player that
	// never has a view here (left the game, idle) would re-read forever, so give up after a bounded number of ticks.
	const bool bAllPlayersHaveView = PlayerViews.Num() > 0 && !PlayerViews.ContainsByPredicate([](const FPlayerView& PlayerView) { return !PlayerView.bHasView; });
	if (bAllPlayersHaveView || ++LateDataRetries >= MaxLateDataRetries)
	{
		LastDrawTraceTime = CurrentTraceTime;
	}
}

void FRewindDebuggerCamera::ResetDrawState()
{
	SetDebugDrawRegistered(false);
	WorldToVisualize = nullptr;
	PlayerViews.Reset();
	LastDrawTraceTime = -1.0;
	RetryTraceTime = -1.0;
	LateDataRetries = 0;
	LastViewEventCount = 0;
}

void FRewindDebuggerCamera::SetDebugDrawRegistered(const bool bRegistered)
{
	if (bRegistered && !DebugDrawDelegateHandle.IsValid())
	{
		DebugDrawDelegateHandle = UDebugDrawService::Register(TEXT("GameplayDebug"),
			FDebugDrawDelegate::CreateRaw(this, &FRewindDebuggerCamera::DebugDraw));
	}
	else if (!bRegistered && DebugDrawDelegateHandle.IsValid())
	{
		UDebugDrawService::Unregister(DebugDrawDelegateHandle);
		DebugDrawDelegateHandle.Reset();
	}
}

void FRewindDebuggerCamera::DebugDraw(UCanvas* Canvas, APlayerController* PlayerController) const
{
	const UWorld* World = WorldToVisualize.Get();
	if (World == nullptr || LastDrawFrame == GFrameCounter)
	{
		return;
	}
	LastDrawFrame = GFrameCounter;

	for (int32 PlayerIndex = 0; PlayerIndex < PlayerViews.Num(); ++PlayerIndex)
	{
		const FPlayerView& PlayerView = PlayerViews[PlayerIndex];
		const FColor Color = FRewindDebuggerViewPlayers::GetPlayerColor(PlayerIndex);

		if (PlayerView.bHasView)
		{
			UE::RewindDebuggerCamera::Private::DrawViewFrustum(World, PlayerView.View, Color);
		}

		if (bDrawTrail)
		{
			UE::RewindDebuggerCamera::Private::DrawTrail(World, PlayerView.Trail, Color);
		}
	}
}

#undef LOCTEXT_NAMESPACE