// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SwitchboardEditorSubsystem.h"

#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "SwitchboardEditorModule.h"
#include "SwitchboardEditorSettings.h"
#include "SwitchboardScriptInterop.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"

#if !PLATFORM_WINDOWS
#include <filesystem>
#include <system_error>
#endif

namespace UE::Switchboard::Private
{
	/** Raises a script error when called from script; logs it otherwise. */
	void RaiseError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			UE_LOGF(LogSwitchboardPlugin, Error, "%ls", *Message);
		}
	}

	/** Raises and returns false unless Switchboard's virtual environment passes Switchboard's own verification. */
	bool EnsureSwitchboardInstalled()
	{
		// Blocks until the verification finishes (at most ~10 s), as the toolbar's launch does
		const FSwitchboardVerifyResult& VerifyResult = FSwitchboardEditorModule::Get().GetVerifyResult().Get();
		if (VerifyResult.Summary != FSwitchboardVerifyResult::ESummary::Success)
		{
			RaiseError(FString::Printf(TEXT("Switchboard isn't installed in '%s' (verification result %d); install Switchboard from the Switchboard toolbar menu."),
				*GetDefault<USwitchboardEditorSettings>()->VirtualEnvironmentPath.Path, static_cast<int32>(VerifyResult.Summary)));
			return false;
		}

		return true;
	}

	/** Path of the Python interpreter Switchboard runs in for the current virtual environment setting. */
	FString GetSwitchboardInterpreterPath()
	{
		return FSwitchboardEditorModule::GetSbInterpreterPath(GetDefault<USwitchboardEditorSettings>()->VirtualEnvironmentPath.Path);
	}

	/** Normalized absolute path of an executable as process enumeration reports it (symlinks resolved outside Windows). */
	FString GetComparableExecutablePath(const FString& Path)
	{
		FString Result = FPaths::ConvertRelativePathToFull(Path);
#if !PLATFORM_WINDOWS
		std::error_code ErrorCode;
		const std::filesystem::path Canonical = std::filesystem::canonical(std::filesystem::path(TCHAR_TO_UTF8(*Result)), ErrorCode);
		if (!ErrorCode)
		{
			Result = UTF8_TO_TCHAR(Canonical.string().c_str());
		}
#endif
		FPaths::NormalizeFilename(Result);
		return Result;
	}

	/**
	 * Ids of the running processes that belong to Launches: a process whose id (or, with bMatchChildren, whose parent's id)
	 * is a launch's process id, and that runs that launch's executable. The executable check guards against reused ids.
	 * OutMatchedLaunchIds, when given, receives the process id of each launch that had a running process.
	 */
	TArray<uint32> FindLaunchedProcesses(TConstArrayView<FSwitchboardEditorModule::FLaunchedProcess> Launches, bool bMatchChildren, TSet<uint32>* OutMatchedLaunchIds = nullptr)
	{
		TArray<uint32> ProcessIds;
		FPlatformProcess::FProcEnumerator ProcessEnumerator;
		while (ProcessEnumerator.MoveNext())
		{
			const FPlatformProcess::FProcEnumInfo ProcessInfo = ProcessEnumerator.GetCurrent();
			const uint32 ProcessId = ProcessInfo.GetPID();
			const uint32 ParentId = ProcessInfo.GetParentPID();
			const FSwitchboardEditorModule::FLaunchedProcess* Launch = Launches.FindByPredicate(
				[ProcessId, ParentId, bMatchChildren](const FSwitchboardEditorModule::FLaunchedProcess& Candidate)
				{
					return Candidate.ProcessId == ProcessId || (bMatchChildren && Candidate.ProcessId == ParentId);
				});

			if (Launch == nullptr)
			{
				continue;
			}

			const FString ProcessPath = ProcessInfo.GetFullPath();
			if (!ProcessPath.IsEmpty() && GetComparableExecutablePath(ProcessPath).Equals(GetComparableExecutablePath(Launch->ExecutablePath), ESearchCase::IgnoreCase))
			{
				ProcessIds.Add(ProcessId);
				if (OutMatchedLaunchIds)
				{
					OutMatchedLaunchIds->Add(Launch->ProcessId);
				}
			}
		}

		return ProcessIds;
	}

	enum class ETerminateMode : uint8
	{
		/** Only the process: a listener's nDisplay nodes keep running. */
		ProcessOnly,
		/** The process and the processes it started: a virtual environment's pythonw.exe on Windows is a launcher whose child runs Switchboard. */
		ProcessTree,
	};

	/**
	 * Ends each process. The handles come from OpenProcess, which keeps no child-process state, so closing them never
	 * waits for the process.
	 */
	void TerminateProcesses(TConstArrayView<uint32> ProcessIds, ETerminateMode Mode)
	{
		for (const uint32 ProcessId : ProcessIds)
		{
			FProcHandle Handle = FPlatformProcess::OpenProcess(ProcessId);
			if (Handle.IsValid())
			{
				FPlatformProcess::TerminateProc(Handle, Mode == ETerminateMode::ProcessTree);
				FPlatformProcess::CloseProc(Handle);
			}
		}
	}
}

void USwitchboardEditorSubsystem::LaunchSwitchboard(const FString& Arguments)
{
	using namespace UE::Switchboard::Private;

	if (!EnsureSwitchboardInstalled())
	{
		return;
	}

	if (!FSwitchboardEditorModule::Get().LaunchSwitchboard(Arguments))
	{
		RaiseError(FString::Printf(TEXT("Switchboard failed to start (%s); see the log for details."), *FSwitchboardEditorModule::GetSbExePath()));
	}
}

void USwitchboardEditorSubsystem::LaunchSwitchboardListener()
{
	using namespace UE::Switchboard::Private;

	const FString ListenerPath = GetDefault<USwitchboardEditorSettings>()->GetListenerPlatformPath();
	if (!FPaths::FileExists(ListenerPath))
	{
		RaiseError(FString::Printf(TEXT("SwitchboardListener isn't compiled (%s doesn't exist); build the SwitchboardListener program (Development), e.g. from the Switchboard toolbar's \"Launch Switchboard Listener\"."), *ListenerPath));
		return;
	}

	if (!FSwitchboardEditorModule::Get().LaunchListener())
	{
		RaiseError(FString::Printf(TEXT("SwitchboardListener failed to start (%s); see the log for details."), *ListenerPath));
	}
}

bool USwitchboardEditorSubsystem::IsSwitchboardRunning()
{
	using namespace UE::Switchboard::Private;

	const FString InterpreterPath = GetComparableExecutablePath(GetSwitchboardInterpreterPath());

	FPlatformProcess::FProcEnumerator ProcessEnumerator;
	while (ProcessEnumerator.MoveNext())
	{
		const FString ProcessPath = ProcessEnumerator.GetCurrent().GetFullPath();
		if (!ProcessPath.IsEmpty() && GetComparableExecutablePath(ProcessPath).Equals(InterpreterPath, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}

	return false;
}

bool USwitchboardEditorSubsystem::IsSwitchboardListenerRunning()
{
	return FPlatformProcess::IsApplicationRunning(*FPaths::GetBaseFilename(GetDefault<USwitchboardEditorSettings>()->GetListenerPlatformPath()));
}

void USwitchboardEditorSubsystem::StopSwitchboard()
{
	using namespace UE::Switchboard::Private;

	FSwitchboardEditorModule& Module = FSwitchboardEditorModule::Get();
	TSet<uint32> StoppedLaunchIds;
	const TArray<uint32> SwitchboardProcessIds = FindLaunchedProcesses(Module.GetLaunchedSwitchboards(), true, &StoppedLaunchIds);
	TerminateProcesses(SwitchboardProcessIds, ETerminateMode::ProcessTree);

	// A launch whose script is still running may not have started Switchboard's Python process yet, so a later call can stop it
	Module.ForgetLaunchedSwitchboards([&StoppedLaunchIds](const FSwitchboardEditorModule::FLaunchedProcess& Launch)
	{
		return StoppedLaunchIds.Contains(Launch.ProcessId) || !FPlatformProcess::IsApplicationRunning(Launch.ProcessId);
	});

	if (!SwitchboardProcessIds.IsEmpty())
	{
		return;
	}

	if (!Module.GetLaunchedSwitchboards().IsEmpty())
	{
		RaiseError(TEXT("Switchboard is still starting; call stop_switchboard again once it is running."));
		return;
	}

	RaiseError(TEXT("No Switchboard that this editor started is running; a Switchboard started another way can only be closed from its own window."));
}

void USwitchboardEditorSubsystem::StopSwitchboardListener()
{
	using namespace UE::Switchboard::Private;

	FSwitchboardEditorModule& Module = FSwitchboardEditorModule::Get();
	const TArray<uint32> ListenerProcessIds = FindLaunchedProcesses(Module.GetLaunchedListeners(), false);
	Module.ForgetLaunchedListeners();

	if (ListenerProcessIds.IsEmpty())
	{
		RaiseError(TEXT("No SwitchboardListener that this editor started is running; a listener started another way can only be closed from its own window."));
		return;
	}

	TerminateProcesses(ListenerProcessIds, ETerminateMode::ProcessOnly);
}

void USwitchboardEditorSubsystem::CreateSwitchboardConfig(const FSwitchboardNewConfigUserOptions& Options)
{
	using namespace UE::Switchboard::Private;

	if (Options.NumEditorDevices < 0)
	{
		RaiseError(FString::Printf(TEXT("NumEditorDevices must be 0 or more (got %d)."), Options.NumEditorDevices));
		return;
	}

	if (!Options.DCRA.DCRA.IsNull())
	{
		const AActor* StageActor = Options.DCRA.DCRA.Get();
		const UClass* RootActorClass = FSwitchboardEditorModule::GetDisplayClusterRootActorClass();
		if (StageActor == nullptr || RootActorClass == nullptr || !StageActor->IsA(RootActorClass))
		{
			RaiseError(FString::Printf(TEXT("'%s' isn't a DisplayClusterRootActor in a loaded level."), *Options.DCRA.DCRA.ToString()));
			return;
		}

		// Switchboard reads the stage's config asset from disk
		const FString AssetPackageName = StageActor->GetClass()->GetPackage()->GetName();
		if (!FPackageName::DoesPackageExist(AssetPackageName))
		{
			RaiseError(FString::Printf(TEXT("The nDisplay config asset '%s' of '%s' isn't saved; save it first."), *AssetPackageName, *StageActor->GetActorNameOrLabel()));
			return;
		}
	}

	if (!EnsureSwitchboardInstalled())
	{
		return;
	}

	if (!FSwitchboardEditorModule::Get().CreateNewConfig(Options))
	{
		RaiseError(TEXT("Switchboard failed to start with the new config script; see the log for details."));
	}
}
