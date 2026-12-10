// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9: look and perf capture from the command line, for agents.
//
//   -AgentCapture=<name>          after the map loads: freeze world time (time dilation), finish async work (the async barrier, Agent.WaitForAsync),
//                                 wait -AgentCaptureFrames=<n> (default 30) stable frames, then write
//                                 <Project>/Saved/Agent/<name>.png and <name>.json (back buffer and view size, RHI, feature
//                                 level, scalability, vsync and frame limiter, anti-aliasing, camera, map, game mode, build).
//   -AgentPerf=<seconds>          then record that many seconds of frames: frame, game, render and GPU times (ms) with
//                                 avg/p50/p95/p99/max into <Project>/Saved/Agent/<name or perf>.perf.json; time keeps running.
//   -AgentCaptureExit             quit when done (exit 0; exit 1 when the screenshot was not written).
// Console: `Agent.Capture <name> [frames]` and `Agent.PerfCapture <seconds> [name]` do the same in a running game or PIE.
// Each finished step prints a `UE_RUN CAPTURE` or `UE_RUN PERF` marker with its JSON. Nothing runs without these switches.

#include "AgentAsyncBarrier.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Logging/LogMacros.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/RunResult.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "RHIGlobals.h"
#include "DynamicRHI.h"
#include "Scalability.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogAgentCapture, Log, All);

namespace UE::AgentCapture
{
	static UWorld* FindGameWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if ((Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE) && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	static FString OutDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Agent")));
	}

	static FString JsonEscape(const FString& In)
	{
		// JSON string escaping (ReplaceCharWithEscapedChar also writes \' for an apostrophe, which is not valid JSON)
		FString Out;
		Out.Reserve(In.Len() + 8);
		for (const TCHAR C : In)
		{
			switch (C)
			{
			case TEXT('"'): Out += TEXT("\\\""); break;
			case TEXT('\\'): Out += TEXT("\\\\"); break;
			case TEXT('\n'): Out += TEXT("\\n"); break;
			case TEXT('\r'): Out += TEXT("\\r"); break;
			case TEXT('\t'): Out += TEXT("\\t"); break;
			default:
				if (C < 0x20)
				{
					Out += FString::Printf(TEXT("\\u%04x"), int32(C));
				}
				else
				{
					Out.AppendChar(C);
				}
			}
		}
		return Out;
	}

	static FString CVarString(const TCHAR* Name)
	{
		IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name, false);
		return Var ? Var->GetString() : FString(TEXT(""));
	}

	static FString Sidecar(UWorld* World, const FString& Name, const FString& Png)
	{
		FIntPoint Size(0, 0);
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
		{
			Size = GEngine->GameViewport->Viewport->GetSizeXY();
		}
		FString FeatureLevel;
		GetFeatureLevelName(GMaxRHIFeatureLevel, FeatureLevel);
		const Scalability::FQualityLevels Q = Scalability::GetQualityLevels();
		FVector CameraLocation = FVector::ZeroVector;
		FRotator CameraRotation = FRotator::ZeroRotator;
		if (APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr)
		{
			PC->GetPlayerViewPoint(CameraLocation, CameraRotation);
		}
		const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
		return FString::Printf(TEXT("{\"name\": \"%s\", \"png\": \"%s\", \"back_buffer\": [%d, %d], \"rhi\": \"%s\", \"feature_level\": \"%s\", ")
			TEXT("\"scalability\": {\"resolution\": %.0f, \"view_distance\": %d, \"anti_aliasing\": %d, \"shadow\": %d, \"gi\": %d, \"reflection\": %d, \"post_process\": %d, \"texture\": %d, \"effects\": %d, \"foliage\": %d, \"shading\": %d}, ")
			TEXT("\"cvars\": {\"r.VSync\": \"%s\", \"t.MaxFPS\": \"%s\", \"r.AntiAliasingMethod\": \"%s\", \"r.ScreenPercentage\": \"%s\"}, ")
			TEXT("\"camera\": {\"location\": [%.1f, %.1f, %.1f], \"rotation\": [%.2f, %.2f, %.2f]}, \"map\": \"%s\", \"game_mode\": \"%s\", \"build\": \"%s %s\"}"),
			*JsonEscape(Name), *JsonEscape(Png), Size.X, Size.Y, GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none"), *FeatureLevel,
			Q.ResolutionQuality, Q.ViewDistanceQuality, Q.AntiAliasingQuality, Q.ShadowQuality, Q.GlobalIlluminationQuality, Q.ReflectionQuality,
			Q.PostProcessQuality, Q.TextureQuality, Q.EffectsQuality, Q.FoliageQuality, Q.ShadingQuality,
			*CVarString(TEXT("r.VSync")), *CVarString(TEXT("t.MaxFPS")), *CVarString(TEXT("r.AntiAliasingMethod")), *CVarString(TEXT("r.ScreenPercentage")),
			CameraLocation.X, CameraLocation.Y, CameraLocation.Z, CameraRotation.Pitch, CameraRotation.Yaw, CameraRotation.Roll,
			World ? *JsonEscape(World->GetMapName()) : TEXT(""), GameMode ? *JsonEscape(GameMode->GetClass()->GetName()) : TEXT(""),
			*FEngineVersion::Current().ToString(), LexToString(FApp::GetBuildConfiguration()));
	}

	/** One capture-then-perf run, driven by the core ticker so it works in -game without any game code. */
	struct FRun : public TSharedFromThis<FRun>
	{
		enum class EStep { WaitWorld, Barrier, Settle, Shot, WaitShot, Perf, Done };
		FString Name;
		int32 SettleFrames = 30;
		double PerfSeconds = 0.0;
		bool bCapture = true;
		bool bExitWhenDone = false;
		EStep Step = EStep::WaitWorld;
		int32 Frames = 0;
		double StepStart = 0.0;
		FString PngPath;
		bool bShotWritten = false;
		TArray<double> FrameMs, GameMs, RenderMs, GpuMs;

		bool Tick(float DeltaTime)
		{
			UWorld* World = FindGameWorld();
			switch (Step)
			{
			case EStep::WaitWorld:
				if (World && World->HasBegunPlay())
				{
					Step = bCapture ? EStep::Barrier : EStep::Perf;
					StepStart = FPlatformTime::Seconds();
				}
				else if (++Frames > 3000)
				{
					UE_LOGF(LogAgentCapture, Error, "Agent capture: no game world began play after 3000 frames");
					return Finish(false);
				}
				return true;
			case EStep::Barrier:
				UGameplayStatics::SetGlobalTimeDilation(World, 0.0001f); // freeze the world; the camera and the frame keep running
				UE::AgentMode::WaitForAsyncWork(300.0);
				Step = EStep::Settle;
				Frames = 0;
				return true;
			case EStep::Settle:
				if (++Frames >= SettleFrames)
				{
					Step = EStep::Shot;
				}
				return true;
			case EStep::Shot:
			{
				IFileManager::Get().MakeDirectory(*OutDir(), true);
				PngPath = FPaths::Combine(OutDir(), Name + TEXT(".png"));
				IFileManager::Get().Delete(*PngPath, false, true, true);
				FScreenshotRequest::RequestScreenshot(PngPath, /*bShowUI*/ false, /*bAddFilenameSuffix*/ false);
				Step = EStep::WaitShot;
				Frames = 0;
				return true;
			}
			case EStep::WaitShot:
				if (IFileManager::Get().FileSize(*PngPath) > 0 || ++Frames > 300)
				{
					bShotWritten = IFileManager::Get().FileSize(*PngPath) > 0;
					const FString Json = Sidecar(World, Name, bShotWritten ? PngPath : FString());
					FFileHelper::SaveStringToFile(Json, *FPaths::Combine(OutDir(), Name + TEXT(".json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
					UE::RunResult::Marker(TEXT("CAPTURE"), Json);
					UE_LOGF(LogAgentCapture, Display, "Agent capture %ls: %ls", *Name, bShotWritten ? *PngPath : TEXT("NOT WRITTEN"));
					UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
					if (PerfSeconds > 0.0)
					{
						Step = EStep::Perf;
						StepStart = FPlatformTime::Seconds();
						Frames = 0;
						return true;
					}
					return Finish(bShotWritten);
				}
				return true;
			case EStep::Perf:
				if (++Frames <= 3 && bCapture)
				{
					StepStart = FPlatformTime::Seconds(); // the first frames after the capture carry its hitch (WARP run: one 50 s frame)
					return true;
				}
				FrameMs.Add(double(DeltaTime) * 1000.0);
				GameMs.Add(FPlatformTime::ToMilliseconds(GGameThreadTime));
				RenderMs.Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
				GpuMs.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
				if (FPlatformTime::Seconds() - StepStart >= PerfSeconds)
				{
					WritePerf();
					return Finish(!bCapture || bShotWritten);
				}
				return true;
			default:
				return false;
			}
		}

		static FString Stats(TArray<double> Values)
		{
			if (Values.Num() == 0)
			{
				return TEXT("null");
			}
			Values.Sort();
			double Sum = 0.0;
			for (double V : Values)
			{
				Sum += V;
			}
			auto Pct = [&Values](double P) { return Values[FMath::Clamp(int32(P * (Values.Num() - 1) + 0.5), 0, Values.Num() - 1)]; };
			return FString::Printf(TEXT("{\"avg\": %.3f, \"p50\": %.3f, \"p95\": %.3f, \"p99\": %.3f, \"max\": %.3f}"), Sum / Values.Num(), Pct(0.5), Pct(0.95), Pct(0.99), Values.Last());
		}

		void WritePerf()
		{
			UWorld* World = FindGameWorld();
			const FString Json = FString::Printf(TEXT("{\"name\": \"%s\", \"seconds\": %.2f, \"frames\": %d, \"frame_ms\": %s, \"game_ms\": %s, \"render_ms\": %s, \"gpu_ms\": %s, \"context\": %s}"),
				*JsonEscape(Name), FPlatformTime::Seconds() - StepStart, FrameMs.Num(), *Stats(FrameMs), *Stats(GameMs), *Stats(RenderMs), *Stats(GpuMs),
				*Sidecar(World, Name, PngPath));
			IFileManager::Get().MakeDirectory(*OutDir(), true);
			FFileHelper::SaveStringToFile(Json, *FPaths::Combine(OutDir(), Name + TEXT(".perf.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			UE::RunResult::Marker(TEXT("PERF"), Json);
			UE_LOGF(LogAgentCapture, Display, "Agent perf %ls: %d frames", *Name, FrameMs.Num());
		}

		bool Finish(bool bOk)
		{
			Step = EStep::Done;
			if (bExitWhenDone)
			{
				if (!bOk)
				{
					UE::RunResult::NoteExitRequest(1, TEXT("AgentCapture: the screenshot was not written"));
				}
				FPlatformMisc::RequestExitWithStatus(false, bOk ? 0 : 1, TEXT("AgentCapture"));
			}
			return false;
		}
	};

	/** The name becomes a file name under Saved/Agent: keep [A-Za-z0-9_.-], so "..\..\Config\X" cannot leave that folder. */
	static FString SafeFileName(const FString& Name)
	{
		FString Out;
		for (TCHAR C : Name)
		{
			Out.AppendChar(FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-') || C == TEXT('.') ? C : TEXT('_'));
		}
		while (Out.StartsWith(TEXT(".")))
		{
			Out.RightChopInline(1);
		}
		return Out.IsEmpty() ? FString(TEXT("capture")) : Out.Left(96);
	}

	static void Start(const FString& Name, bool bCapture, int32 SettleFrames, double PerfSeconds, bool bExit)
	{
		TSharedRef<FRun> Run = MakeShared<FRun>();
		Run->Name = SafeFileName(Name);
		if (Run->Name != Name)
		{
			UE_LOGF(LogAgentCapture, Warning, "Agent capture name '%ls' written as '%ls' (only letters, digits, _ . - under Saved/Agent)", *Name, *Run->Name);
		}
		Run->bCapture = bCapture;
		Run->SettleFrames = FMath::Max(SettleFrames, 1);
		Run->PerfSeconds = PerfSeconds;
		Run->bExitWhenDone = bExit;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float DeltaTime) { return Run->Tick(DeltaTime); }));
	}
}

static FDelayedAutoRegisterHelper GAgentCaptureFromCommandLine(EDelayedRegisterRunPhase::EndOfEngineInit, []()
{
	FString Name;
	double PerfSeconds = 0.0;
	const bool bCapture = FParse::Value(FCommandLine::Get(), TEXT("AgentCapture="), Name) && !Name.IsEmpty();
	FParse::Value(FCommandLine::Get(), TEXT("AgentPerf="), PerfSeconds);
	if (!bCapture && PerfSeconds <= 0.0)
	{
		return;
	}
	int32 Frames = 30;
	FParse::Value(FCommandLine::Get(), TEXT("AgentCaptureFrames="), Frames);
	UE::AgentCapture::Start(bCapture ? Name : FString(TEXT("perf")), bCapture, Frames, PerfSeconds, FParse::Param(FCommandLine::Get(), TEXT("AgentCaptureExit")));
});

static FAutoConsoleCommand GAgentCaptureCommand(
	TEXT("Agent.Capture"),
	TEXT("UE 5.9: Agent.Capture <name> [settle frames]: freeze world time, finish async work, wait, then write Saved/Agent/<name>.png and <name>.json."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		UE::AgentCapture::Start(Args.Num() > 0 ? Args[0] : FString(TEXT("capture")), true, Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 30, 0.0, false);
	}));

static FAutoConsoleCommand GAgentPerfCommand(
	TEXT("Agent.PerfCapture"),
	TEXT("UE 5.9: Agent.PerfCapture <seconds> [name]: record frame, game, render and GPU times into Saved/Agent/<name>.perf.json."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		const double Seconds = Args.Num() > 0 ? FCString::Atod(*Args[0]) : 10.0;
		UE::AgentCapture::Start(Args.Num() > 1 ? Args[1] : FString(TEXT("perf")), false, 1, Seconds > 0.0 ? Seconds : 10.0, false);
	}));
