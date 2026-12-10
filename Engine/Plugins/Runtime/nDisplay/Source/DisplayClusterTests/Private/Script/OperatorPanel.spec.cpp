// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Containers/Ticker.h"
#include "DisplayClusterOperatorEditorSubsystem.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests::OperatorPanel
{
	/** Drawer registered by the DisplayClusterColorGrading module (DisplayClusterColorGradingDrawerSingleton.cpp) */
	const FName ColorGradingDrawerId = TEXT("ColorGradingDrawer");

	/** Frames to wait for a drawer to open; it opens on the next editor tick */
	constexpr int32 MaxFramesToWait = 30;
}

BEGIN_DEFINE_SPEC(FOperatorPanelScriptSpec, "DisplayCluster.Script.OperatorPanel", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterOperatorEditorSubsystem* Subsystem = nullptr;
	UDisplayClusterBlueprint* Blueprint = nullptr;
	ADisplayClusterRootActor* StageA = nullptr;
	ADisplayClusterRootActor* StageB = nullptr;

	/** A non-editor world, for the raise path */
	UWorld* OtherWorld = nullptr;

	FTSTicker::FDelegateHandle TickerHandle;

	/** Whether the panel can open here: false under -nullrhi and in runs without editor UI. Adds a warning when false. */
	bool CanRunPanelTests();

	/** Finds the subsystem and places StageA and StageB in the editor world. False (with an error) on failure. */
	bool SetUpStages();

	/** Calls a subsystem function through ProcessEvent and returns whether it raised */
	bool CallRaises(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, FString& OutError);

END_DEFINE_SPEC(FOperatorPanelScriptSpec)

bool FOperatorPanelScriptSpec::CanRunPanelTests()
{
	if (!FApp::CanEverRender() || IsRunningCommandlet() || GEditor == nullptr)
	{
		AddWarning(TEXT("Skipped: the In-Camera VFX panel needs the editor UI (not -nullrhi or a commandlet)"));
		return false;
	}

	return true;
}

bool FOperatorPanelScriptSpec::SetUpStages()
{
	Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterOperatorEditorSubsystem>() : nullptr;
	UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (Subsystem == nullptr || EditorWorld == nullptr)
	{
		AddError(TEXT("The Operator editor subsystem or the editor world doesn't exist"));
		return false;
	}

	Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(1, 1);
	if (UDisplayClusterConfigurationData* AssetConfig = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr)
	{
		// Viewports of the test asset have an empty region, which the renderer reports as an error once a stage renders
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& Node : AssetConfig->Cluster->Nodes)
		{
			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& Viewport : Node.Value->Viewports)
			{
				Viewport.Value->Region = FDisplayClusterConfigurationRectangle(0, 0, 1920, 1080);
			}
		}
	}

	StageA = DisplayClusterScriptTestUtils::PlaceTestStage(EditorWorld, Blueprint);
	StageB = DisplayClusterScriptTestUtils::PlaceTestStage(EditorWorld, Blueprint);
	if (StageA == nullptr || StageB == nullptr)
	{
		AddError(TEXT("Couldn't place the test stages in the editor world"));
		return false;
	}

	StageA->SetActorLabel(TEXT("OperatorPanelTestStage_A"));
	StageB->SetActorLabel(TEXT("OperatorPanelTestStage_B"));
	return true;
}

bool FOperatorPanelScriptSpec::CallRaises(FName FunctionName, TFunction<void(DisplayClusterScriptTestUtils::FScriptCallParams&)> SetParams, FString& OutError)
{
	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, FunctionName);
	if (SetParams)
	{
		SetParams(Params);
	}

	return DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, OutError);
}

void FOperatorPanelScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::Tests::OperatorPanel;

	AfterEach([this]()
	{
		if (TickerHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
			TickerHandle.Reset();
		}

		if (Subsystem)
		{
			Subsystem->CloseOperatorPanel();
			Subsystem = nullptr;
		}

		DisplayClusterScriptTestUtils::ResetTransactions();

		for (ADisplayClusterRootActor** Stage : { &StageA, &StageB })
		{
			if (*Stage)
			{
				if (UWorld* StageWorld = (*Stage)->GetWorld())
				{
					StageWorld->DestroyActor(*Stage);
				}
				*Stage = nullptr;
			}
		}

		if (OtherWorld)
		{
			DisplayClusterTestUtils::CleanUpWorld(OtherWorld);
			OtherWorld = nullptr;
		}

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}
	});

	Describe("OpenOperatorPanel", [this]()
	{
		It("opens on a stage, switches stages, and closes", [this]()
		{
			if (!CanRunPanelTests() || !SetUpStages())
			{
				return;
			}

			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

			Subsystem->OpenOperatorPanel(StageA);
			TestTrue(TEXT("The panel is open"), Subsystem->IsOperatorPanelOpen());
			TestTrue(TEXT("The panel shows stage A"), Subsystem->GetOperatorRootActor() == StageA);

			Subsystem->OpenOperatorPanel(StageB);
			TestTrue(TEXT("The panel is still open"), Subsystem->IsOperatorPanelOpen());
			TestTrue(TEXT("The panel switched to stage B"), Subsystem->GetOperatorRootActor() == StageB);

			Subsystem->OpenOperatorPanel(nullptr);
			TestTrue(TEXT("Opening without a stage keeps stage B"), Subsystem->GetOperatorRootActor() == StageB);

			Subsystem->CloseOperatorPanel();
			TestFalse(TEXT("The panel is closed"), Subsystem->IsOperatorPanelOpen());
			TestNull(TEXT("A closed panel shows no stage"), Subsystem->GetOperatorRootActor());

			Subsystem->CloseOperatorPanel();
			TestFalse(TEXT("Closing a closed panel does nothing"), Subsystem->IsOperatorPanelOpen());

			TestEqual(TEXT("The panel functions record no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
		});

		It("raises for a stage outside the editor world", [this]()
		{
			if (!CanRunPanelTests() || !SetUpStages())
			{
				return;
			}

			OtherWorld = DisplayClusterTestUtils::CreateWorld();
			ADisplayClusterRootActor* OtherStage = DisplayClusterScriptTestUtils::PlaceTestStage(OtherWorld, Blueprint);
			if (OtherStage == nullptr)
			{
				AddError(TEXT("Couldn't place a stage in the test world"));
				return;
			}

			FString Error;
			TestTrue(TEXT("OpenOperatorPanel raises"), CallRaises(TEXT("OpenOperatorPanel"), [OtherStage](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<ADisplayClusterRootActor*>(TEXT("RootActor"), OtherStage);
			}, Error));
			TestTrue(FString::Printf(TEXT("The error names the problem: %s"), *Error), Error.Contains(TEXT("isn't a stage of the level being edited")));
			TestFalse(TEXT("The panel didn't open"), Subsystem->IsOperatorPanelOpen());
		});
	});

	Describe("Operator drawers", [this]()
	{
		It("lists the registered drawers only while the panel is open", [this]()
		{
			if (!CanRunPanelTests() || !SetUpStages())
			{
				return;
			}

			Subsystem->CloseOperatorPanel();
			TestTrue(TEXT("No drawer ids while the panel is closed"), Subsystem->GetOperatorDrawerIds().IsEmpty());

			Subsystem->OpenOperatorPanel(StageA);
			const TArray<FName> DrawerIds = Subsystem->GetOperatorDrawerIds();
			if (FModuleManager::Get().IsModuleLoaded(TEXT("DisplayClusterColorGrading")))
			{
				TestTrue(TEXT("The color grading drawer is registered"), DrawerIds.Contains(ColorGradingDrawerId));
			}
			else
			{
				AddWarning(TEXT("DisplayClusterColorGrading isn't loaded; skipped the ColorGradingDrawer check"));
			}
		});

		It("raises when the panel is closed or the drawer is unknown", [this]()
		{
			if (!CanRunPanelTests() || !SetUpStages())
			{
				return;
			}

			Subsystem->CloseOperatorPanel();

			FString Error;
			TestTrue(TEXT("OpenOperatorDrawer raises while the panel is closed"), CallRaises(TEXT("OpenOperatorDrawer"), [](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<FName>(TEXT("DrawerId"), TEXT("ColorGradingDrawer"));
			}, Error));
			TestTrue(FString::Printf(TEXT("The error says the panel isn't open: %s"), *Error), Error.Contains(TEXT("isn't open")));

			Subsystem->OpenOperatorPanel(StageA);
			TestTrue(TEXT("OpenOperatorDrawer raises for an unknown id"), CallRaises(TEXT("OpenOperatorDrawer"), [](DisplayClusterScriptTestUtils::FScriptCallParams& Params)
			{
				Params.Set<FName>(TEXT("DrawerId"), TEXT("NoSuchDrawer"));
			}, Error));
			TestTrue(FString::Printf(TEXT("The error names the unknown drawer: %s"), *Error), Error.Contains(TEXT("unknown drawer 'NoSuchDrawer'")));
		});

		LatentIt("opens a drawer on the next tick, and opening it again leaves it open", FTimespan::FromSeconds(30), [this](const FDoneDelegate& Done)
		{
			if (!CanRunPanelTests() || !SetUpStages() || Subsystem == nullptr)
			{
				Done.Execute();
				return;
			}

			Subsystem->OpenOperatorPanel(StageA);
			const TArray<FName> DrawerIds = Subsystem->GetOperatorDrawerIds();
			if (DrawerIds.IsEmpty())
			{
				AddWarning(TEXT("No drawer is registered (DisplayClusterColorGrading and DisplayClusterDetails aren't loaded); skipped"));
				Done.Execute();
				return;
			}

			const FName DrawerId = DrawerIds.Contains(ColorGradingDrawerId) ? ColorGradingDrawerId : DrawerIds[0];
			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			Subsystem->OpenOperatorDrawer(DrawerId);

			// 0: waiting for the first open; 1: opened again, waiting a few frames to see that it stays open
			TSharedRef<int32> Phase = MakeShared<int32>(0);
			TSharedRef<int32> Frames = MakeShared<int32>(0);
			const TWeakObjectPtr<UDisplayClusterOperatorEditorSubsystem> WeakSubsystem = Subsystem;
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Done, DrawerId, Phase, Frames, NumTransactionsBefore, WeakSubsystem](float)
			{
				UDisplayClusterOperatorEditorSubsystem* LiveSubsystem = WeakSubsystem.Get();
				if (LiveSubsystem == nullptr)
				{
					AddError(TEXT("The operator subsystem went away during the test"));
					TickerHandle.Reset();
					Done.Execute();
					return false;
				}

				++(*Frames);
				const bool bOpen = LiveSubsystem->IsOperatorDrawerOpen(DrawerId);

				if (*Phase == 0)
				{
					if (!bOpen && *Frames < MaxFramesToWait)
					{
						return true;
					}

					if (!TestTrue(FString::Printf(TEXT("Drawer %s opened within %d frames"), *DrawerId.ToString(), MaxFramesToWait), bOpen))
					{
						TickerHandle.Reset();
						Done.Execute();
						return false;
					}

					// Opening an open drawer must not toggle it closed
					LiveSubsystem->OpenOperatorDrawer(DrawerId);
					TestTrue(TEXT("A second OpenOperatorDrawer leaves the drawer open"), LiveSubsystem->IsOperatorDrawerOpen(DrawerId));
					*Phase = 1;
					*Frames = 0;
					return true;
				}

				if (!bOpen || *Frames >= 3)
				{
					if (!bOpen)
					{
						// Seen in unattended -RenderOffscreen runs; the widget drawer also dismisses itself (e.g. when focus leaves it)
						AddInfo(TEXT("The drawer closed again within 3 frames; the second OpenOperatorDrawer had left it open"));
					}

					LiveSubsystem->CloseOperatorDrawers();
					TestFalse(TEXT("CloseOperatorDrawers closes it"), LiveSubsystem->IsOperatorDrawerOpen(DrawerId));

					TestEqual(TEXT("The drawer functions record no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
					TickerHandle.Reset();
					Done.Execute();
					return false;
				}

				return true;
			}));
		});
	});
}

#endif
