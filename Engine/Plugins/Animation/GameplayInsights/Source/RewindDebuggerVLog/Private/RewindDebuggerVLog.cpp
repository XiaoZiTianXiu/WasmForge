// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerVLog.h"

#include "Application/ThrottleManager.h"
#include "Common/ProviderLock.h"
#include "Debug/DebugDrawService.h"
#include "Editor/EditorEngine.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "FindInBlueprintManager.h"
#include "HAL/IConsoleManager.h"
#include "IRewindDebugger.h"
#include "IVisualLoggerProvider.h"
#include "ObjectTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RewindDebuggerVLogSettings.h"
#include "ToolMenus.h"
#include "TraceServices/Model/Frames.h"
#include "Templates/UniquePtr.h"
#include "VisualLogEntryRenderer.h"
#include "VisualLogger/VisualLogger.h"
#include "VisualLogger/VisualLoggerSettings.h"
#include "VisualLogger/VisualLoggerTypes.h"
#include "VisualLogger/VisualLoggerUserSettings.h"
#include "VLogRenderingActor.h"
#include "Widgets/LogCategoryVerbositySelector.h"

#define LOCTEXT_NAMESPACE "RewindDebuggerVLog"

namespace UE::RewindDebugger::VLog
{
const FName MenuSectionName("Visual Logger");
const FName CategoriesMenuName("RewindDebugger.CategoriesMenu");

TAutoConsoleVariable<int32> CVarRewindDebuggerVLogRenderUseActor(TEXT("RewindDebugger.DebugRender.UseVLogActor")
	, 0
	, TEXT("Use actor based debug renderer for visual logs (legacy)"));

/**
 * RAII Slate-throttle bracket scoped to a widget's lifetime.
 * Wrap any menu content whose interactive controls drive runtime state outside the menu
 * (here, the level viewport's debug-draw output) so the editor keeps redrawing while the user adjusts those controls.
 * Construct disables the throttle; destructor restores it.
 *
 * Lifetime caveat: Slate widget destruction is tied to the deferred-cleanup pipeline, not the menu close event itself.
 * The throttle is therefore disabled from "menu open" until "Slate frees the widget"
 * - viewport keeps redrawing for a brief tail after the menu closes, then settles back to throttled.
 * Reentrant DisableThrottle calls are safely refcounted by FSlateThrottleManager, so overlapping menu lifetimes do not strand the throttle in the wrong state.
 */
class SMenuThrottleGuard : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMenuThrottleGuard) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		FSlateThrottleManager::Get().DisableThrottle(true);
		ChildSlot
		[
			InArgs._Content.Widget
		];
	}

	virtual ~SMenuThrottleGuard() override
	{
		FSlateThrottleManager::Get().DisableThrottle(false);
	}
};

#if UE_DEBUG_RECORDING_USING_VLOG

// LogLines only: shapes go through IVisualLoggerImmediateRenderSink and would double-draw if captured here.
struct FVLogCanvasEchoPayload
{
	TArray<FVisualLogLine> LogLines;
};

// Restores the canvas-text echo path lost in the migration to IVisualLoggerImmediateRenderSink that covered only shapes.
// Single-producer (FVisualLogger::Flush, game-thread) / single-consumer (OnShowDebugInfo, game-thread), so no locking.
class FVLogCanvasEchoDevice : public FVisualLogDevice
{
public:
	virtual void Serialize(const UObject*, const FName&, const FName&, const FName&, const FVisualLogEntry& InLogEntry) override
	{
		// Per-frame reset bounds Queue when OnShowDebugInfo cannot drain it (no primary view, headless context, etc.).
		// Flush runs once per game-thread frame, so a GFrameCounter delta detected here is sufficient to drop stale entries.
		if (LastSerializeFrame != GFrameCounter)
		{
			Queue.Reset();
			LastSerializeFrame = GFrameCounter;
		}

		if (InLogEntry.LogLines.IsEmpty())
		{
			return;
		}
		Queue.Emplace_GetRef().LogLines = InLogEntry.LogLines;
	}

	TArray<FVLogCanvasEchoPayload> Queue;
	uint64 LastSerializeFrame = 0;
};

static TUniquePtr<FVLogCanvasEchoDevice> GCanvasEchoDevice;

#endif // UE_DEBUG_RECORDING_USING_VLOG

} // UE::RewindDebugger::VLog

bool MatchCategoryFilters(const FName& CategoryName, const ELogVerbosity::Type Verbosity)
{
#if UE_DEBUG_RENDERING_ENABLED
	// Primary "Use display filters" toggle (FVisualLogger::bUseVerbosityFilterWhenRendering) is the process-wide kill-switch for the display side.
	// When false, every per-category gate is bypassed and the trace-replay path renders everything
	if (!FVisualLogger::IsUsingVerbosityFilterWhenRendering())
	{
		return true;
	}
#endif // UE_DEBUG_RENDERING_ENABLED
	if (const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(CategoryName))
	{
		return State->bShouldRender && Verbosity <= State->GetRenderingMaxVerbosity();
	}
	return false;
}

void FRewindDebuggerVLog::OnShowDebugInfo(UCanvas* Canvas, APlayerController* Player)
{
	using namespace UE::RewindDebugger::VLog;
	TRACE_CPUPROFILER_EVENT_SCOPE(VLogPerf_OnShowDebugInfo);
	ScreenTextY = 60;
	if (IRewindDebugger* RewindDebugger = IRewindDebugger::Instance())
	{
		if (RewindDebugger->IsPIESimulating())
		{
#if UE_DEBUG_RECORDING_USING_VLOG
			// Drain the canvas-text echo queue (see FVLogCanvasEchoDevice).
			// ViewActor guard ensures only the primary view drains, so secondary editor viewports do not steal the queue.
			if (GCanvasEchoDevice.IsValid()
				&& Canvas != nullptr
				&& Canvas->SceneView != nullptr
				&& Canvas->SceneView->ViewActor != nullptr)
			{
				// Same HUD-text gate the trace-replay path honors (URewindDebuggerVLogSettings::bDrawLogEntriesOnHUD) so the SLogCategoryFilter toggle covers both live and replay paths.
				const bool bDrawLogEntriesOnHUD = URewindDebuggerVLogSettings::Get()->bDrawLogEntriesOnHUD;
				if (bDrawLogEntriesOnHUD)
				{
					const float InverseDPI = 1.f / Canvas->GetDPIScale();
					UFont* DefaultFont = GEngine->GetMediumFont();
					UFont* Monospace = MonospaceFont.Get();
					for (const FVLogCanvasEchoPayload& Payload : GCanvasEchoDevice->Queue)
					{
						for (const FVisualLogLine& LogLine : Payload.LogLines)
						{
							// Reuses the same display-side filter the trace-replay path uses on pause, so the SLogCategoryFilter UI gates both arms consistently.
							if (!MatchCategoryFilters(LogLine.Category, LogLine.Verbosity))
							{
								continue;
							}
							UFont* Font = (LogLine.bMonospace && Monospace != nullptr) ? Monospace : DefaultFont;
							ScreenTextY += Canvas->Canvas->DrawShadowedString(20, ScreenTextY, LogLine.Line, Font, LogLine.Color) * InverseDPI;
						}
					}
				}

				// Drain on this render pass even if the HUD gate was off, so the queue does not grow until the next gate-on frame.
				// (FVLogCanvasEchoDevice::Serialize bounds it further via its own GFrameCounter-based reset.)
				// Consequence: toggling bDrawLogEntriesOnHUD on mid-frame will not display the prior frame's queued entries - they were already dropped here.
				// Acceptable for a HUD toggle.
				GCanvasEchoDevice->Queue.Reset();
			}
#endif // UE_DEBUG_RECORDING_USING_VLOG
		}
		else
		{
			ObjectsVisited.Empty();
			if (const TraceServices::IAnalysisSession* Session = RewindDebugger->GetAnalysisSession())
			{
				const double CurrentTraceTime = RewindDebugger->CurrentTraceTime();

				bool bFrameFound;
				TraceServices::FFrame CurrentFrame;
				{
					TraceServices::FAnalysisSessionReadScope SessionReadScope(*Session);
					const TraceServices::IFrameProvider& FrameProvider = TraceServices::ReadFrameProvider(*Session);
					bFrameFound = FrameProvider.GetFrameFromTime(TraceFrameType_Game, CurrentTraceTime, CurrentFrame);
				}

				if (bFrameFound)
				{
					if (const IVisualLoggerProvider* VisualLoggerProvider = Session->ReadProvider<IVisualLoggerProvider>("VisualLoggerProvider"))
					{
						TraceServices::FProviderReadScopeLock ProviderReadScope(*VisualLoggerProvider);
						AddLogEntries(RewindDebugger->GetDebuggedObjects(), CurrentFrame.StartTime, CurrentFrame.EndTime, VisualLoggerProvider, Canvas);
					}
				}
			}
		}
	}
}

FRewindDebuggerVLog::~FRewindDebuggerVLog()
{
	using namespace UE::RewindDebugger::VLog;
	UDebugDrawService::Unregister(DelegateHandle);

#if UE_DEBUG_RECORDING_USING_VLOG
	if (GCanvasEchoDevice.IsValid())
	{
		FVisualLogger::Get().RemoveDevice(GCanvasEchoDevice.Get());
		GCanvasEchoDevice.Reset();
	}
#endif // UE_DEBUG_RECORDING_USING_VLOG

	if (UToolMenus* Menus = UToolMenus::Get())
	{
		if (UToolMenu* CategoriesMenu = Menus->FindMenu(CategoriesMenuName))
		{
			CategoriesMenu->RemoveSection(MenuSectionName);
		}
	}

	if (ToolMenuRegistrationHandle.IsValid())
	{
		UToolMenus::UnRegisterStartupCallback(ToolMenuRegistrationHandle);
	}
}

void FRewindDebuggerVLog::Initialize()
{
	using namespace UE::RewindDebugger::VLog;
	ToolMenuRegistrationHandle = UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([this]()
		{
			LogCategoryFilterWidget = SNew(UE::RewindDebugger::SLogCategoryFilter);

			UToolMenu* CategoriesMenu = UToolMenus::Get()->ExtendMenu(CategoriesMenuName);
			TWeakPtr<UE::RewindDebugger::SLogCategoryFilter> WeakFilter = LogCategoryFilterWidget;
			CategoriesMenu->AddDynamicSection("Visual Logger", FNewToolMenuDelegate::CreateLambda([WeakFilter](UToolMenu* InMenu)
				{
					if (const TSharedPtr<UE::RewindDebugger::SLogCategoryFilter> Filter = WeakFilter.Pin())
					{
						Filter->RefreshCategoryList();

						FToolMenuSection& Section = InMenu->AddSection("Visual Logger");

						// Wrap the filter widget in SMenuThrottleGuard so Slate's idle throttle is disabled for the open-to-close lifetime of the menu.
						// This lets the editor viewport redraw at full FPS while the user drags sliders / toggles checkboxes and see live debug-draw updates.
						Section.AddEntry(FToolMenuEntry::InitWidget(
							"VLog Category Filter",
							SNew(SMenuThrottleGuard)
							[
								Filter.ToSharedRef()
							],
							FText::GetEmpty(),
							true,
							true,
							true));
					}
				})
			);
		})
	);

	// Same show flag as the SVisualLogger canvas delegate and the shader-pipeline timeline dispatch, so every VLog draw surface shares one viewport toggle.
	DelegateHandle = UDebugDrawService::Register(TEXT("VisLog"), FDebugDrawDelegate::CreateRaw(this, &FRewindDebuggerVLog::OnShowDebugInfo));

	MonospaceFont = TStrongObjectPtr<UFont>(NewObject<UFont>(GetTransientPackage(), NAME_None, RF_Transient));
	MonospaceFont->FontCacheType = EFontCacheType::Runtime;
	MonospaceFont->RuntimeFontSource = ERuntimeFontSource::CoreStyleDefault;
	MonospaceFont->LegacyFontName = FName("Mono");
	MonospaceFont->LegacyFontSize = 9;

#if UE_DEBUG_RECORDING_USING_VLOG
	// Always-registered: Flush short-circuits while recording is off so Serialize is never invoked then.
	GCanvasEchoDevice = MakeUnique<FVLogCanvasEchoDevice>();
	FVisualLogger::Get().AddDevice(GCanvasEchoDevice.Get());
#endif // UE_DEBUG_RECORDING_USING_VLOG
}

// Per-category gate for the formatted-label (description) text rendered alongside each shape during trace replay.
// False suppresses the description; the shape itself still renders.
// Categories absent from UVisualLoggerUserSettings::DisplayCategoryStates default to no label (matches the "missing-entry = off" semantics used everywhere else in the display side).
bool ShouldRenderLabelForCategory(const FName& CategoryName)
{
#if UE_DEBUG_RENDERING_ENABLED
	// Same primary-toggle bypass as MatchCategoryFilters: when the display side is disabled wholesale, labels are part of "everything" that gets rendered.
	if (!FVisualLogger::IsUsingVerbosityFilterWhenRendering())
	{
		return true;
	}
#endif // UE_DEBUG_RENDERING_ENABLED
	const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(CategoryName);
	return State != nullptr && State->bRenderLabel;
}

void FRewindDebuggerVLog::RenderLogEntry(const FVisualLogEntry& Entry, UCanvas* Canvas)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VLogPerf_RenderLogEntry);
	if (UE::RewindDebugger::VLog::CVarRewindDebuggerVLogRenderUseActor.GetValueOnAnyThread())
	{
		// old actor based code path
		if (AVLogRenderingActor* RenderingActor = GetRenderingActor())
		{
			RenderingActor->AddLogEntry(Entry);
		}
	}
	else if (const IRewindDebugger* RewindDebugger = IRewindDebugger::Instance())
	{
		UWorld* World = RewindDebugger->GetWorldToVisualize();
		const bool bRenderLogLines = URewindDebuggerVLogSettings::Get()->bDrawLogEntriesOnHUD;
		FVisualLogEntryRenderer::RenderLogEntry(World, Entry, &MatchCategoryFilters, &ShouldRenderLabelForCategory, bRenderLogLines, Canvas, GEngine->GetMediumFont(), MonospaceFont.Get(), ScreenTextY);
	}
}

bool FRewindDebuggerVLog::IsCategoryActive(const FName& Category)
{
	const FVisualLoggerCategoryDisplayState* State = GetDefault<UVisualLoggerUserSettings>()->FindCategoryDisplayState(Category);
	return State != nullptr && State->bShouldRender;
}

void FRewindDebuggerVLog::ToggleCategory(const FName& Category)
{
	UVisualLoggerUserSettings* VisLogSettings = GetMutableDefault<UVisualLoggerUserSettings>();
	bool bCurrentShouldRender = false;
	if (const FVisualLoggerCategoryDisplayState* State = VisLogSettings->FindCategoryDisplayState(Category))
	{
		bCurrentShouldRender = State->bShouldRender;
	}
	VisLogSettings->SetCategoryShouldRender(Category, !bCurrentShouldRender);
}

void FRewindDebuggerVLog::AddLogEntries(const TArray<TSharedPtr<FDebugObjectInfo>>& Components, float StartTime, float EndTime, const IVisualLoggerProvider* VisualLoggerProvider, UCanvas* Canvas)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VLogPerf_AddLogEntries);

	// Render all entries when the selection filter is off.
	if (!URewindDebuggerVLogSettings::Get()->bSelectedObjectsOnly)
	{
		VisualLoggerProvider->ReadVisualLogEntryTimelines([this, StartTime, EndTime, Canvas](const IVisualLoggerProvider::VisualLogEntryTimeline& TimelineData)
			{
				TimelineData.EnumerateEvents(StartTime, EndTime, [this, StartTime, EndTime, Canvas](const double InStartTime, double InEndTime, uint32 InDepth, const FVisualLogEntry& LogEntry)
					{
						if (InStartTime >= StartTime && InStartTime <= EndTime)
						{
							RenderLogEntry(LogEntry, Canvas);
						}
						return TraceServices::EEventEnumerate::Continue;
					});
				return TraceServices::EEventEnumerate::Continue;
			});
		return;
	}

	// Render only entries associated to the object in the active track hierarchy
	for (const TSharedPtr<FDebugObjectInfo>& ComponentInfo : Components)
	{
		const uint64 ObjectId = ComponentInfo->GetUObjectId();
		if (!ObjectsVisited.Contains(ObjectId))
		{
			ObjectsVisited.Add(ObjectId);
			VisualLoggerProvider->ReadVisualLogEntryTimeline(ObjectId, [this, StartTime, EndTime, Canvas](const IVisualLoggerProvider::VisualLogEntryTimeline& TimelineData)
				{
					TimelineData.EnumerateEvents(StartTime, EndTime, [this, StartTime, EndTime, Canvas](double InStartTime, double InEndTime, uint32 InDepth, const FVisualLogEntry& LogEntry)
						{
							if (InStartTime >= StartTime && InStartTime <= EndTime)
							{
								RenderLogEntry(LogEntry, Canvas);
							}
							return TraceServices::EEventEnumerate::Continue;
						});
				});
		}

		AddLogEntries(ComponentInfo->Children, StartTime, EndTime, VisualLoggerProvider, Canvas);
	}
}

AVLogRenderingActor* FRewindDebuggerVLog::GetRenderingActor()
{
	if (!VLogActor.IsValid())
	{
		UEditorEngine* EditorEngine = Cast<UEditorEngine>(GEngine);
		if (GIsEditor && EditorEngine && EditorEngine->PlayWorld)
		{
			FActorSpawnParameters SpawnParameters;
			SpawnParameters.ObjectFlags |= RF_Transient;
			VLogActor = EditorEngine->PlayWorld->SpawnActor<AVLogRenderingActor>(SpawnParameters);
		}
	}
	return VLogActor.Get();
}

void FRewindDebuggerVLog::Update(float DeltaTime, IRewindDebugger* RewindDebugger)
{
}

void FRewindDebuggerVLog::CollectDebuggedObjectIds(const TArray<TSharedPtr<FDebugObjectInfo>>& Objects)
{
	for (const TSharedPtr<FDebugObjectInfo>& Object : Objects)
	{
		if (Object->Id.IsSet())
		{
			DebuggedObjectIds.Push(Object->GetUObjectId());
		}
		CollectDebuggedObjectIds(Object->Children);
	}
}

void FRewindDebuggerVLog::OnTrackListChanged(IRewindDebugger* RewindDebugger)
{
	DebuggedObjectIds.Reset();
	CollectDebuggedObjectIds(RewindDebugger->GetDebuggedObjects());
}

#undef LOCTEXT_NAMESPACE
