// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The look camera driver: fixed views with settle frames and frozen time, for comparing renders across platforms.
//
//   Look.Run <views.json>                 (console command, in a running game)
//   -LookActors=<name>[+<name>...] [-LookCapture=page|engine|both] [-LookSettle=<frames>] [-LookExit]   (level actors)
//   -LookViews=<views.json> [-LookExit]   (command line: runs once the first game world has begun play; the value may be
//                                          the JSON itself, starting with "{", for the web where no local file exists)
//
// views.json:
//   { "pause": true, "capture": "both", "settle_frames": 30, "hold_frames": 20, "start_delay_s": 1.0, "exit": false,
//     "cvars": { "r.Tonemapper.Sharpen": "0" },
//     "views": [ { "name": "view0", "loc": [-600, -250, 250], "rot": [-15, 22, 0], "fov": 90, "settle_frames": 60,
//                  "cvars": { } },
//                { "name": "shotcam", "actor": "ShotCamera" } ] }
// Each view: the player's view moves to a camera at loc/rot (pitch, yaw, roll in degrees) with fov, or to an actor of the
// level whose name or tag matches "actor"; the view's cvars apply; after settle_frames the view is captured ("engine": a
// screenshot to <Saved>/Screenshots/<name>.png; "page": the line `HARNESS SHOT <name>`, which the web harness's run_page.py
// answers with a page screenshot; "both"), held hold_frames, then the next view. Markers:
// `UE_RUN LOOK_SHOT <name> <file>` per view, `UE_RUN LOOK_DONE <count>` at the end, and with "exit" (or -LookExit)
// `UE_RUN DONE 0` before the process exits. Default capture: "page" on Wasm (no readback needed), "engine" elsewhere.

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tickable.h"
#include "UnrealClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogAgentLook, Log, All);

namespace UE::AgentLook
{
	struct FView
	{
		FString Name;
		FString ActorName;
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float Fov = 90.0f;
		int32 SettleFrames = -1;
		TMap<FString, FString> CVars;
	};

	struct FPlan
	{
		TArray<FView> Views;
		TMap<FString, FString> CVars;
		FString Capture;
		int32 SettleFrames = 30;
		int32 HoldFrames = 20;
		double StartDelaySeconds = 1.0;
		bool bPause = true;
		bool bExit = false;
	};

	static void ReadCVars(const TSharedPtr<FJsonObject>& Object, TMap<FString, FString>& Out)
	{
		const TSharedPtr<FJsonObject>* CVars = nullptr;
		if (Object.IsValid() && Object->TryGetObjectField(TEXT("cvars"), CVars) && CVars)
		{
			for (const auto& Pair : (*CVars)->Values)  // the key type is a shared string in 5.8's FJsonObject
			{
				Out.Add(FString(*Pair.Key), Pair.Value.IsValid() ? Pair.Value->AsString() : FString());
			}
		}
	}

	static bool ReadVector(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, double Out[3])
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(Field, Values) || !Values || Values->Num() != 3)
		{
			return false;
		}
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Out[Index] = (*Values)[Index]->AsNumber();
		}
		return true;
	}

	static bool LoadPlan(const FString& Path, FPlan& Plan, FString& Error)
	{
		// The plan inline ("{...}": the web page's ?args= cannot point at a local file) or a file path
		FString Text = Path.TrimStartAndEnd();
		if (!Text.StartsWith(TEXT("{")) && !FFileHelper::LoadFileToString(Text, *Path))
		{
			Error = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			Error = FString::Printf(TEXT("%s is not a JSON object"), *Path);
			return false;
		}
		Root->TryGetBoolField(TEXT("pause"), Plan.bPause);
		Root->TryGetBoolField(TEXT("exit"), Plan.bExit);
		Root->TryGetNumberField(TEXT("settle_frames"), Plan.SettleFrames);
		Root->TryGetNumberField(TEXT("hold_frames"), Plan.HoldFrames);
		Root->TryGetNumberField(TEXT("start_delay_s"), Plan.StartDelaySeconds);
		Root->TryGetStringField(TEXT("capture"), Plan.Capture);
		ReadCVars(Root, Plan.CVars);
		const TArray<TSharedPtr<FJsonValue>>* Views = nullptr;
		if (!Root->TryGetArrayField(TEXT("views"), Views) || !Views || Views->Num() == 0)
		{
			Error = TEXT("no \"views\"");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Views)
		{
			const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!Object.IsValid())
			{
				continue;
			}
			FView View;
			View.Name = Object->GetStringField(TEXT("name"));
			Object->TryGetStringField(TEXT("actor"), View.ActorName);
			double Loc[3], Rot[3];
			if (ReadVector(Object, TEXT("loc"), Loc))
			{
				View.Location = FVector(Loc[0], Loc[1], Loc[2]);
			}
			if (ReadVector(Object, TEXT("rot"), Rot))
			{
				View.Rotation = FRotator(Rot[0], Rot[1], Rot[2]);  // pitch, yaw, roll
			}
			Object->TryGetNumberField(TEXT("fov"), View.Fov);
			Object->TryGetNumberField(TEXT("settle_frames"), View.SettleFrames);
			ReadCVars(Object, View.CVars);
			if (View.Name.IsEmpty())
			{
				View.Name = FString::Printf(TEXT("view%d"), Plan.Views.Num());
			}
			Plan.Views.Add(MoveTemp(View));
		}
		if (Plan.Capture.IsEmpty())
		{
			Plan.Capture = PLATFORM_WASM ? TEXT("page") : TEXT("engine");
		}
		return Plan.Views.Num() > 0;
	}

	static void ApplyCVars(const TMap<FString, FString>& CVars)
	{
		for (const TPair<FString, FString>& Pair : CVars)
		{
			if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(*Pair.Key))
			{
				Variable->Set(*Pair.Value, ECVF_SetByCode);
			}
			else
			{
				UE_LOGF(LogAgentLook, Warning, "Look: no console variable %ls", *Pair.Key);
			}
		}
	}

	/** Steps through the plan one game frame at a time; ticks while paused. */
	class FRunner final : public FTickableGameObject
	{
	public:
		explicit FRunner(FPlan&& InPlan) : Plan(MoveTemp(InPlan)) {}

		virtual void Tick(float DeltaTime) override
		{
			if (bFinished)
			{
				return;
			}
			UWorld* World = GameWorld();
			APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
			if (!World || !Controller || !World->HasBegunPlay())
			{
				return;
			}
			if (State == EState::Wait)
			{
				WaitedSeconds += DeltaTime;
				if (WaitedSeconds < Plan.StartDelaySeconds)
				{
					return;
				}
				ApplyCVars(Plan.CVars);
				if (Plan.bPause)
				{
					Controller->SetPause(true);
				}
				StartView(World, Controller);
				return;
			}
			const FView& View = Plan.Views[ViewIndex];
			++Frames;
			if (State == EState::Settle && Frames >= (View.SettleFrames >= 0 ? View.SettleFrames : Plan.SettleFrames))
			{
				Capture(View);
				State = EState::Hold;
				Frames = 0;
			}
			else if (State == EState::Hold && Frames >= Plan.HoldFrames && !FScreenshotRequest::IsScreenshotRequested())
			{
				UE_LOGF(LogAgentLook, Display, "UE_RUN LOOK_SHOT %ls %ls", *View.Name, ShotFile.IsEmpty() ? TEXT("page") : *ShotFile);
				if (++ViewIndex < Plan.Views.Num())
				{
					StartView(World, Controller);
				}
				else
				{
					Finish(World, Controller);
				}
			}
		}

		virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Always; }
		virtual bool IsTickableWhenPaused() const override { return true; }
		virtual bool IsTickableInEditor() const override { return false; }
		virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(FAgentLookRunner, STATGROUP_Tickables); }

		bool IsFinished() const { return bFinished; }

	private:
		enum class EState : uint8 { Wait, Settle, Hold };

		static UWorld* GameWorld()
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

		AActor* FindActor(UWorld* World, const FString& Name) const
		{
			const FName Tag(*Name);
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->GetName().Contains(Name) || It->ActorHasTag(Tag)
#if WITH_EDITOR
					|| It->GetActorLabel() == Name
#endif
				)
				{
					return *It;
				}
			}
			return nullptr;
		}

		void StartView(UWorld* World, APlayerController* Controller)
		{
			const FView& View = Plan.Views[ViewIndex];
			ApplyCVars(View.CVars);
			AActor* Target = nullptr;
			if (!View.ActorName.IsEmpty())
			{
				Target = FindActor(World, View.ActorName);
				if (!Target)
				{
					UE_LOGF(LogAgentLook, Error, "UE_RUN ERROR {\"kind\":\"look\",\"message\":\"no actor %ls for view %ls\"}", *View.ActorName, *View.Name);
				}
			}
			if (!Target)
			{
				if (!Camera.IsValid())
				{
					FActorSpawnParameters Params;
					Params.ObjectFlags |= RF_Transient;
					Camera = World->SpawnActor<ACameraActor>(View.Location, View.Rotation, Params);
				}
				if (ACameraActor* CameraActor = Camera.Get())
				{
					CameraActor->SetActorLocationAndRotation(View.Location, View.Rotation);
					CameraActor->GetCameraComponent()->SetFieldOfView(View.Fov);
					Target = CameraActor;
				}
			}
			if (Target)
			{
				Controller->SetViewTargetWithBlend(Target, 0.0f);
			}
			State = EState::Settle;
			Frames = 0;
			ShotFile.Reset();
		}

		void Capture(const FView& View)
		{
			const bool bEngine = Plan.Capture == TEXT("engine") || Plan.Capture == TEXT("both");
			const bool bPage = Plan.Capture == TEXT("page") || Plan.Capture == TEXT("both");
			if (bEngine)
			{
				ShotFile = FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir() / (View.Name + TEXT(".png")));
				FScreenshotRequest::RequestScreenshot(ShotFile, false, false);
			}
			if (bPage)
			{
				UE_LOGF(LogAgentLook, Display, "HARNESS SHOT %ls", *View.Name);  // run_page.py takes the page screenshot
			}
		}

		void Finish(UWorld* World, APlayerController* Controller)
		{
			bFinished = true;
			if (Plan.bPause)
			{
				Controller->SetPause(false);
			}
			if (ACameraActor* CameraActor = Camera.Get())
			{
				CameraActor->Destroy();
			}
			UE_LOGF(LogAgentLook, Display, "UE_RUN LOOK_DONE %d", Plan.Views.Num());
			if (Plan.bExit || FParse::Param(FCommandLine::Get(), TEXT("LookExit")))
			{
				UE_LOGF(LogAgentLook, Display, "UE_RUN DONE 0");
				FPlatformMisc::RequestExit(false, TEXT("Look.Run"));
			}
		}

		FPlan Plan;
		EState State = EState::Wait;
		int32 ViewIndex = 0;
		int32 Frames = 0;
		double WaitedSeconds = 0.0;
		bool bFinished = false;
		FString ShotFile;
		TWeakObjectPtr<ACameraActor> Camera;
	};
}

class FAgentLookModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		Command = IConsoleManager::Get().RegisterConsoleCommand(TEXT("Look.Run"),
			TEXT("Look.Run <views.json>: capture each listed view (see AgentLookModule.cpp)."),
			FConsoleCommandWithArgsDelegate::CreateRaw(this, &FAgentLookModule::Run), ECVF_Default);
		FString Views, Actors;
		if (FParse::Value(FCommandLine::Get(), TEXT("-LookViews="), Views))
		{
			Run({ Views });
		}
		else if (FParse::Value(FCommandLine::Get(), TEXT("-LookActors="), Actors))
		{
			// The command-line form without a file or JSON (the web page's ?args= keeps neither spaces nor quotes):
			// -LookActors=ShotCamera+OtherCamera [-LookCapture=page|engine|both] [-LookSettle=<frames>] [-LookExit]
			UE::AgentLook::FPlan Plan;
			TArray<FString> Names;
			Actors.ParseIntoArray(Names, TEXT("+"));
			for (const FString& Name : Names)
			{
				UE::AgentLook::FView View;
				View.Name = Name;
				View.ActorName = Name;
				Plan.Views.Add(MoveTemp(View));
			}
			FParse::Value(FCommandLine::Get(), TEXT("-LookCapture="), Plan.Capture);
			FParse::Value(FCommandLine::Get(), TEXT("-LookSettle="), Plan.SettleFrames);
			if (Plan.Capture.IsEmpty())
			{
				Plan.Capture = PLATFORM_WASM ? TEXT("page") : TEXT("engine");
			}
			Start(MoveTemp(Plan), TEXT("-LookActors"));
		}
	}

	virtual void ShutdownModule() override
	{
		if (Command)
		{
			IConsoleManager::Get().UnregisterConsoleObject(Command);
			Command = nullptr;
		}
		Runner.Reset();
	}

private:
	void Run(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOGF(LogAgentLook, Error, "Look.Run <views.json>");
			return;
		}
		if (Runner.IsValid() && !Runner->IsFinished())
		{
			UE_LOGF(LogAgentLook, Warning, "Look.Run: a run is already going");
			return;
		}
		UE::AgentLook::FPlan Plan;
		FString Error;
		if (!UE::AgentLook::LoadPlan(Args[0], Plan, Error))
		{
			UE_LOGF(LogAgentLook, Error, "UE_RUN ERROR {\"kind\":\"look\",\"message\":\"%ls\"}", *Error.ReplaceCharWithEscapedChar());
			return;
		}
		Start(MoveTemp(Plan), Args[0]);
	}

	void Start(UE::AgentLook::FPlan&& Plan, const FString& Source)
	{
		if (Plan.Views.Num() == 0)
		{
			UE_LOGF(LogAgentLook, Error, "UE_RUN ERROR {\"kind\":\"look\",\"message\":\"no views\"}");
			return;
		}
		UE_LOGF(LogAgentLook, Display, "Look.Run: %d views from %ls, capture %ls", Plan.Views.Num(), *Source, *Plan.Capture);
		Runner = MakeUnique<UE::AgentLook::FRunner>(MoveTemp(Plan));
	}

	IConsoleObject* Command = nullptr;
	TUniquePtr<UE::AgentLook::FRunner> Runner;
};

IMPLEMENT_MODULE(FAgentLookModule, AgentLook);
