// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerRecordingControls.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "RewindDebugger.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "RewindDebuggerEngineEditorBridge.h"
#include "RewindDebuggerModule.h"
#include "RewindDebuggerRemoteSessionsHandler.h"
#include "RewindDebuggerSettings.h"
#include "RewindDebuggerStyle.h"
#include "SessionInfo.h"
#include "Styling/StyleColors.h"
#include "Styling/ToolBarStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SComboButton.h"

#define LOCTEXT_NAMESPACE "RewindDebuggerRecordingControls"

namespace UE::RewindDebugger
{

const FName FDebuggerRecordingControls::RecordingOptionsMenuName = "RewindDebugger.RecordingOptions";

FDebuggerRecordingControls::FDebuggerRecordingControls(const FName& InStatusBarId
	, const TSharedRef<TraceBasedDebuggers::FRemoteSessionsManager>& InRemoteSessionManager
	, const FGuid& InDebuggerId
	, const FLogCategoryBase& InLogCategory)
	: FRecordingControls(InStatusBarId, InRemoteSessionManager, InDebuggerId, InLogCategory)
{
	StartRecordingBrush = FRewindDebuggerStyle::Get().GetBrush("RewindDebugger.StartRecording");
	StopRecordingBrush = FRewindDebuggerStyle::Get().GetBrush("RewindDebugger.StopRecording");
	StatusBarRecordingBrush = FRewindDebuggerStyle::Get().GetBrush("RewindDebugger.StartRecording.StatusBar");
	RecordingSessionIcon = FSlateIcon("RewindDebuggerStyle", FName("RewindDebugger.StartRecording"), FName("RewindDebugger.StartRecording"));

#if WITH_TRACE_BASED_DEBUGGERS
	TraceRelayTransportInstanceWeakPtr = FRewindDebuggerEngineEditorBridge::Get().GetTraceRelayTransportInstance().ToWeakPtr();
#endif

	// Register the recording options menu
	if (!UToolMenus::Get()->IsMenuRegistered(RecordingOptionsMenuName))
	{
		UToolMenu* OptionsMenu = UToolMenus::Get()->RegisterMenu(RecordingOptionsMenuName, FRecordingControls::BaseRecordingOptionsMenuName);
		FToolMenuSection& ActionsSection = OptionsMenu->FindOrAddSection("FolderActions", LOCTEXT("FolderOptionsLabel", "Folder Actions"));
		ActionsSection.AddEntry(FToolMenuEntry::InitMenuEntry(
			"OpenRecordingsFolder",
			LOCTEXT("OpenRecordingsFolderLabel", "Open Recordings Folder"),
			LOCTEXT("OpenRecordingsFolderTooltip", "Open trace analysis recordings folder"),
			FSlateIcon("RewindDebuggerStyle", "RewindDebugger.OpenRecordingDirectory"),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				if (const TSharedPtr<UE::TraceBasedDebuggers::FTraceSessionsManager> TraceSessionsManager = FRewindDebuggerModule::Get().GetTraceSessionsManager())
				{
					FPlatformProcess::ExploreFolder(*TraceSessionsManager->GetSaveDirPath());
				}
			}))
		));
		ActionsSection.AddEntry(FToolMenuEntry::InitMenuEntry(
			"DeleteAllRecordings",
			LOCTEXT("DeleteAllRecordingsLabel", "Delete Old Recordings"),
			LOCTEXT("DeleteAllRecordingsTooltip", "Delete all old trace analysis files"),
			FSlateIcon("RewindDebuggerStyle", "RewindDebugger.DeleteOldTraces"),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				if (const TSharedPtr<UE::TraceBasedDebuggers::FTraceSessionsManager> TraceSessionsManager = FRewindDebuggerModule::Get().GetTraceSessionsManager())
				{
					const FString Dir = TraceSessionsManager->GetSaveDirPath();
					TArray<FString> Files;
					IFileManager::Get().FindFiles(Files, *Dir, TEXT("utrace"));
					for (const FString& File : Files)
					{
						IFileManager::Get().Delete(*FString::Printf(TEXT("%s/%s"), *Dir, *File));
					}
				}
			}))
		));
	}
}

bool FDebuggerRecordingControls::IsRecordingLocalSession() const
{
	using namespace UE::TraceBasedDebuggers;
	if (const TSharedPtr<FSessionInfo> SessionInfo = GetLocalSessionInfo())
	{
		return SessionInfo->IsRecording(DebuggerGuid);
	}

	return false;
}

bool FDebuggerRecordingControls::IsRecordingSession(const FGuid& InSessionId) const
{
	using namespace UE::TraceBasedDebuggers;
	if (const TSharedPtr<FRemoteSessionsManager> RemoteSessionManager = RemoteSessionManagerWeakPtr.Pin())
	{
		if (const TSharedPtr<FSessionInfo> SessionInfo = RemoteSessionManager->GetSessionInfo(InSessionId).Pin())
		{
			return SessionInfo->IsRecording(DebuggerGuid);
		}
	}

	return false;
}

TSharedPtr<TraceBasedDebuggers::FSessionInfo> FDebuggerRecordingControls::GetLocalSessionInfo() const
{
	using namespace UE::TraceBasedDebuggers;
	TSharedPtr<FSessionInfo> LocalSessionInfo;
	if (const TSharedPtr<FRemoteSessionsManager> RemoteSessionManager = RemoteSessionManagerWeakPtr.Pin())
	{
		RemoteSessionManager->EnumerateActiveSessions([&LocalSessionInfo](const TSharedRef<FSessionInfo>& InSessionInfoRef)
			{
				bool bKeepIterating = true;
				if (InSessionInfoRef->SessionName == FRemoteSessionsManager::LocalEditorSessionName)
				{
					LocalSessionInfo = InSessionInfoRef;
					bKeepIterating = false;
				}
				return bKeepIterating;
			});
	}

	return LocalSessionInfo;
}

TraceBasedDebuggers::FRecordingControlsConfig FDebuggerRecordingControls::GetControlsConfig() const
{
	// Dynamic icon: swap to the "multi" variant when remote / standalone / device sessions are discovered alongside the Local Editor.
	TAttribute<FSlateIcon> TargetSessionIconAttr = TAttribute<FSlateIcon>::CreateSPLambda(this, [this]() -> FSlateIcon
	{
		const FName BrushName = (GetVisibleSessionCount() > 1) ? FName("RewindDebugger.ConnectToSession.Multi") : FName("RewindDebugger.ConnectToSession");
		return FSlateIcon("RewindDebuggerStyle", BrushName);
	});

	return {
		.OptionsMenuName = RecordingOptionsMenuName,
		.bHasRecordingLabel = false,
		.SectionInsertPosition = FToolMenuInsert("PlaybackControls", EToolMenuInsertType::After),
		.TargetSessionIcon = MoveTemp(TargetSessionIconAttr),
	};
}

void FDebuggerRecordingControls::AddToMenuInternal(FToolMenuSection& InSection)
{
	FToolMenuEntry Separator = FToolMenuEntry::InitSeparator(NAME_None);
	Separator.InsertPosition = FToolMenuInsert("AvailableSessions", EToolMenuInsertType::Before);
	InSection.AddEntry(Separator);
}

TSharedRef<SWidget> FDebuggerRecordingControls::GenerateTargetSessionSelector()
{
	// Returns icon content only - no SComboButton frame, no down arrow.
	// The host (InitComboButton in AddToMenu) wraps this widget in its own combo button frame with a single down arrow.
	const FToolBarStyle& SlimToolBarStyle = FAppStyle::Get().GetWidgetStyle<FToolBarStyle>("SlimToolBar");
	return SNew(SBox)
		.WidthOverride(SlimToolBarStyle.IconSize.X)
		.HeightOverride(SlimToolBarStyle.IconSize.Y)
		[
			SNew(SImage)
			// Brush swaps to the "multi" variant when extra sessions are discovered, matching the InitComboButton's dynamic Icon attribute.
			.Image(MakeAttributeSPLambda(this, [this]() -> const FSlateBrush*
				{
					const FName BrushName = (GetVisibleSessionCount() > 1) ? FName("RewindDebugger.ConnectToSession.Multi") : FName("RewindDebugger.ConnectToSession");
					return FRewindDebuggerStyle::Get().GetBrush(BrushName);
				}))
			// Accent tint when the current target is non-Editor (standalone, game, device).
			// Independent signal from the brush swap: shape conveys "how many available", color conveys "is the active target remote".
			.ColorAndOpacity(MakeAttributeSPLambda(this, [this]() -> FSlateColor
				{
					if (const TSharedPtr<TraceBasedDebuggers::FSessionInfo> SessionInfo = GetCurrentSessionInfo())
					{
						if (SessionInfo->BuildTargetType != EBuildTargetType::Editor)
						{
							return FStyleColors::AccentBlue;
						}
					}
					return FSlateColor::UseStyle();
				}))
		];
}

FString FDebuggerRecordingControls::GetSaveDirPath() const
{
	if (const TSharedPtr<TraceBasedDebuggers::FTraceSessionsManager> TraceSessionsManager = FRewindDebuggerModule::Get().GetTraceSessionsManager())
	{
		return TraceSessionsManager->GetSaveDirPath();
	}
	return TEXT("");
}

bool FDebuggerRecordingControls::CanStartRecordingLocalSession() const
{
	using namespace UE::TraceBasedDebuggers;
	const TSharedPtr<FSessionInfo> LocalSessionInfo = GetLocalSessionInfo();
	return LocalSessionInfo
		&& !LocalSessionInfo->IsRecording(DebuggerGuid)
		&& IsRecordingAvailableForSessionInternal(LocalSessionInfo.ToSharedRef());
}

void FDebuggerRecordingControls::StartRecordingLocalSession()
{
	using namespace UE::TraceBasedDebuggers;
	if (const TSharedPtr<FSessionInfo> LocalSessionInfo = GetLocalSessionInfo())
	{
		if (!LocalSessionInfo->IsRecording(DebuggerGuid))
		{
			ToggleRecordingState(LocalSessionInfo.ToSharedRef());
		}

		SelectTargetSession(LocalSessionInfo->InstanceId);
	}
}

void FDebuggerRecordingControls::StopRecordingLocalSession()
{
	using namespace TraceBasedDebuggers;
	const TSharedPtr<FSessionInfo> LocalSessionInfo = GetLocalSessionInfo();
	if (LocalSessionInfo
		&& LocalSessionInfo->IsRecording(DebuggerGuid))
	{
		ToggleRecordingState(LocalSessionInfo.ToSharedRef());
	}
}

UE::TraceBasedDebuggers::ETraceTransportMode FDebuggerRecordingControls::GetTransportModeOverrideForTargetTypeInternal(const EBuildTargetType InBuildTarget) const
{
	return URewindDebuggerSettings::Get().GetTransportModeForTargetType(InBuildTarget);
}

bool FDebuggerRecordingControls::ConnectToLiveSession_RelayInternal(const FGuid& InSessionId)
{
#if UE_WITH_TRACE_BASED_DEBUGGERS_ANALYSIS
	return FRewindDebugger::Instance()->ConnectToLiveSession_Relay(InSessionId);
#else
	return false;
#endif
}

bool FDebuggerRecordingControls::ConnectToLiveSession_DirectInternal(const FGuid& InSessionId)
{
#if UE_WITH_TRACE_BASED_DEBUGGERS_ANALYSIS
	return FRewindDebugger::Instance()->ConnectToLiveSession_Direct(InSessionId);
#else
	return false;
#endif
}

bool FDebuggerRecordingControls::IsRecordingAvailableForSessionInternal(const TSharedRef<TraceBasedDebuggers::FSessionInfo>& InSessionInfo) const
{
	if (InSessionInfo->BuildTargetType != EBuildTargetType::Editor)
	{
		return true;
	}

	return FRewindDebugger::Instance()->IsPIEStarted()
		|| URewindDebuggerSettings::Get().bAllowRecordingWithoutPIE;
}

bool FDebuggerRecordingControls::ShouldFilterOutSessionInternal(const TSharedRef<TraceBasedDebuggers::FSessionInfo>& InSessionInfo) const
{
	// Do not allow users to see and start recordings in other Editor processes (locally or on the network)
	return (InSessionInfo->InstanceId != TraceBasedDebuggers::FRemoteSessionsManager::LocalEditorSessionID
		&& InSessionInfo->BuildTargetType == EBuildTargetType::Editor);
}

TNotNull<TUniquePtr<TraceBasedDebuggers::FStartRecordingCommandMessage>> FDebuggerRecordingControls::BuildStartRecordingParamsInternal()
{
	return MakeUnique<FStartRecordingCommand>();
}

void FDebuggerRecordingControls::SendStartRecordingCommandInternal(const FMessageAddress& InAddress, TUniquePtr<TraceBasedDebuggers::FStartRecordingCommandMessage> InStartRecordingCommand)
{
	if (const TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager> SessionsManager = RemoteSessionManagerWeakPtr.Pin())
	{
		const FStartRecordingCommand* StartRecordingCommand = static_cast<FStartRecordingCommand*>(InStartRecordingCommand.Get());
		SessionsManager->SendCommand(InAddress, *StartRecordingCommand);
	}
}

void FDebuggerRecordingControls::SendStopRecordingCommandInternal(const FMessageAddress& InAddress)
{
	if (const TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager> SessionsManager = RemoteSessionManagerWeakPtr.Pin())
	{
		SessionsManager->SendCommand(InAddress, FStopRecordingCommand{});
	}
}

void FDebuggerRecordingControls::OnToggleRecordingStateInternal(const TSharedRef<TraceBasedDebuggers::FSessionInfo>& InSessionInfo)
{
	ToggleSingleSessionRecordingState(InSessionInfo);
}

void FDebuggerRecordingControls::CloseSessionByRemoteSessionIDInternal(const FGuid& InSessionId)
{
#if UE_WITH_TRACE_BASED_DEBUGGERS_ANALYSIS
	FRewindDebugger::Instance()->ClearAnalysisSessionLinkedToRemoteSessionID(InSessionId);
#endif
}

const TraceBasedDebuggers::FTraceSessionDescriptor& FDebuggerRecordingControls::GetCurrentSessionDescriptorInternal()
{
#if UE_WITH_TRACE_BASED_DEBUGGERS_ANALYSIS
	return FRewindDebugger::Instance()->GetCurrentSessionDescriptor();
#endif
}

} // UE::RewindDebugger

#undef LOCTEXT_NAMESPACE