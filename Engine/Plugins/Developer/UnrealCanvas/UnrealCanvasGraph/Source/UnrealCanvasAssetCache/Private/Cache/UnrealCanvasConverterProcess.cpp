// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cache/UnrealCanvasConverterProcess.h"

#include "CoreGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RenderUtils.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY(LogUnrealCanvasConverter);

namespace UE::UnrealCanvas::Converter
{
	namespace Private
	{
		/** Converters that may end abnormally before the session imports in the editor. */
		constexpr int32 MaxFailures = 3;
		/** A converter that leaves jobs waiting this long without taking or answering one is stuck. */
		constexpr double StuckSeconds = 180.0;
		/** How long the editor waits for its converter to go when the cache shuts down. */
		constexpr double ShutdownWaitSeconds = 10.0;
		/** Reads of an answer that may fail (a scanner holding the file) before the answer counts as lost. */
		constexpr int32 MaxResultReads = 5;
		/** A stopped converter still running this long later is asked to stop again: a process in the middle of a system
		 *  call can outlive the first request. */
		constexpr double RestopSeconds = 5.0;

		/** The converter's project: engine plugins off by default and the cache's plugin on, which brings the importers it
		 *  needs, so it starts with only those whatever the editor's project loads. A large game project's converter took
		 *  33 s and 4.8 GB to start on that project, and 5 s and 0.7 GB on this one. */
		const TCHAR* const ConverterProjectJson =
			TEXT("{\n")
			TEXT("\t\"FileVersion\": 3,\n")
			TEXT("\t\"Description\": \"Unreal Canvas conversion cache converter\",\n")
			TEXT("\t\"DisableEnginePluginsByDefault\": true,\n")
			TEXT("\t\"Plugins\": [ { \"Name\": \"UnrealCanvasGraph\", \"Enabled\": true } ]\n")
			TEXT("}\n");

		/** The converter project's config files (DefaultEngine.ini, DefaultEditor.ini). */
		struct FConverterProjectConfig
		{
			FString Engine;
			FString Editor;
		};

		/** The editor's settings that change what an import makes, for the converter's project to import as the editor
		 *  would: Substrate, which the mesh recipe names; virtual texturing and the project's texture import settings
		 *  (a size limit, for one); and the local derived-data namespace, so what the converter builds is where the editor
		 *  reads it, or loading the result builds it again on the editor's game thread. Not the project's Interchange
		 *  settings: an entry is shared by every editor on the storage root whatever its project, so the cache imports
		 *  with the engine's pipelines, and a project's own pipeline assets would not load in the converter. */
		FConverterProjectConfig GetConverterProjectConfig()
		{
			FConverterProjectConfig Config;
			Config.Engine = TEXT("[/Script/Engine.RendererSettings]\n");
			Config.Engine += FString::Printf(TEXT("r.Substrate=%s\n"), Substrate::IsSubstrateEnabled() ? TEXT("True") : TEXT("False"));
			// The editor's values, whichever config or command line set them.
			for (const TCHAR* Name : { TEXT("r.VirtualTextures"), TEXT("r.VT.EnableAutoImport") })
			{
				if (const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
				{
					Config.Engine += FString::Printf(TEXT("%s=%d\n"), Name, Variable->GetInt());
				}
			}
			FString LocalStore;
			if (GConfig->GetString(TEXT("StorageServers"), TEXT("Local"), LocalStore, GEngineIni))
			{
				Config.Engine += TEXT("[StorageServers]\nLocal=") + LocalStore + TEXT("\n");
			}
			// UTextureImportSettings is editor config.
			const TCHAR* const TextureImportSection = TEXT("/Script/TextureUtilitiesCommon.TextureImportSettings");
			TArray<FString> TextureImport;
			if (GConfig->GetSection(TextureImportSection, TextureImport, GEditorIni) && !TextureImport.IsEmpty())
			{
				Config.Editor = FString::Printf(TEXT("[%s]\n"), TextureImportSection);
				for (const FString& Line : TextureImport)
				{
					Config.Editor += Line + TEXT("\n");
				}
			}
			// The legacy key a PNG infill left at its default still reads.
			bool bFillPNGZeroAlpha = true;
			if (GConfig->GetBool(TEXT("TextureImporter"), TEXT("FillPNGZeroAlpha"), bFillPNGZeroAlpha, GEditorIni))
			{
				Config.Editor += FString::Printf(TEXT("[TextureImporter]\nFillPNGZeroAlpha=%s\n"), bFillPNGZeroAlpha ? TEXT("True") : TEXT("False"));
			}
			return Config;
		}

		/** Writes a file of the converter's project unless it exists: a project folder is never rewritten in place. True
		 *  when the file is there afterwards. */
		bool WriteProjectFile(const FString& Path, const FString& Text)
		{
			IFileManager& FileManager = IFileManager::Get();
			const FString Temporary = Path + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
			if (FFileHelper::SaveStringToFile(Text, *Temporary)
				&& !FileManager.Move(*Path, *Temporary, /*Replace=*/false, /*EvenIfReadOnly=*/false, /*Attributes=*/false, /*bDoNotRetryOrError=*/true))
			{
				FileManager.Delete(*Temporary);
			}
			return FileManager.FileExists(*Path);
		}

		/** Deletes the job folders of editors no longer running: each is named after its editor's process ID. */
		void DeleteLeftoverJobFolders(const FString& JobsDir)
		{
			TArray<FString> Folders;
			IFileManager::Get().FindFiles(Folders, *(JobsDir / TEXT("*")), /*Files=*/false, /*Directories=*/true);
			for (const FString& Folder : Folders)
			{
				uint32 OwnerId = 0;
				if (LexTryParseString(OwnerId, *Folder) && FPlatformProcess::IsApplicationRunning(OwnerId))
				{
					continue;
				}
				IFileManager::Get().DeleteDirectory(*(JobsDir / Folder), /*RequireExists=*/false, /*Tree=*/true);
			}
		}
	}

	bool IsConverterProcess()
	{
		FString JobDir;
		return FParse::Value(FCommandLine::Get(), JobDirSwitch, JobDir) && !JobDir.IsEmpty();
	}

	FString MakeJobName(bool bUrgent, uint32 Sequence, const FString& Key)
	{
		return FString::Printf(TEXT("%d%08u_%s"), bUrgent ? 0 : 1, Sequence, *Key);
	}

	FString JobFile(const FString& JobDir, const FString& Name)
	{
		return JobDir / Name + TEXT(".job");
	}

	FString RunningFile(const FString& JobDir, const FString& Name)
	{
		return JobDir / Name + TEXT(".running");
	}

	FString ResultFile(const FString& JobDir, const FString& Name)
	{
		return JobDir / Name + TEXT(".result");
	}

	FString JobToJson(const FJobSpec& Spec)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("kind"), Spec.Kind);
		Json->SetStringField(TEXT("file"), Spec.FilePath);
		Json->SetStringField(TEXT("hash"), Spec.Hash);
		Json->SetStringField(TEXT("folder"), Spec.Folder);
		Json->SetStringField(TEXT("assetName"), Spec.AssetName);
		Json->SetStringField(TEXT("diskRoot"), Spec.DiskRoot);
		FString Text;
		FJsonSerializer::Serialize(Json, TJsonWriterFactory<>::Create(&Text));
		return Text;
	}

	bool JobFromJson(const FString& Text, FJobSpec& OutSpec)
	{
		TSharedPtr<FJsonObject> Json;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json.IsValid())
		{
			return false;
		}
		return Json->TryGetStringField(TEXT("kind"), OutSpec.Kind)
			&& Json->TryGetStringField(TEXT("file"), OutSpec.FilePath)
			&& Json->TryGetStringField(TEXT("hash"), OutSpec.Hash)
			&& Json->TryGetStringField(TEXT("folder"), OutSpec.Folder)
			&& Json->TryGetStringField(TEXT("assetName"), OutSpec.AssetName)
			&& Json->TryGetStringField(TEXT("diskRoot"), OutSpec.DiskRoot);
	}

	FString ResultToJson(const FJobResult& Result)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("primary"), Result.Primary);
		TArray<TSharedPtr<FJsonValue>> Siblings;
		for (const FString& Sibling : Result.Siblings)
		{
			Siblings.Add(MakeShared<FJsonValueString>(Sibling));
		}
		Json->SetArrayField(TEXT("siblings"), Siblings);
		Json->SetStringField(TEXT("error"), Result.Error);
		Json->SetBoolField(TEXT("cannotConvert"), Result.bCannotConvert);
		Json->SetNumberField(TEXT("seconds"), Result.Seconds);
		FString Text;
		FJsonSerializer::Serialize(Json, TJsonWriterFactory<>::Create(&Text));
		return Text;
	}

	bool ResultFromJson(const FString& Text, FJobResult& OutResult)
	{
		TSharedPtr<FJsonObject> Json;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json.IsValid())
		{
			return false;
		}
		Json->TryGetStringArrayField(TEXT("siblings"), OutResult.Siblings);
		Json->TryGetStringField(TEXT("error"), OutResult.Error);
		Json->TryGetBoolField(TEXT("cannotConvert"), OutResult.bCannotConvert);
		Json->TryGetNumberField(TEXT("seconds"), OutResult.Seconds);
		return Json->TryGetStringField(TEXT("primary"), OutResult.Primary);
	}

	bool WriteFileAtomically(const FString& Path, const FString& Text, bool bRetryMove)
	{
		// A temporary file of its own: two editors of one project may write the converter's project at once.
		const FString Temporary = Path + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
		if (!FFileHelper::SaveStringToFile(Text, *Temporary))
		{
			return false;
		}
		if (!IFileManager::Get().Move(*Path, *Temporary, /*Replace=*/true, /*EvenIfReadOnly=*/false, /*Attributes=*/false, /*bDoNotRetryOrError=*/!bRetryMove))
		{
			IFileManager::Get().Delete(*Temporary);
			return false;
		}
		return true;
	}
}

FUnrealCanvasConverterProcess::FUnrealCanvasConverterProcess()
{
	using namespace UE::UnrealCanvas::Converter;
	ConverterRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("UnrealCanvasConverter"));
	const FString JobsDir = ConverterRoot / TEXT("Jobs");
	Private::DeleteLeftoverJobFolders(JobsDir);
	JobDir = JobsDir / FString::Printf(TEXT("%u"), FPlatformProcess::GetCurrentProcessId());
	// A folder an earlier editor with this process ID left: its jobs went with it.
	IFileManager::Get().DeleteDirectory(*JobDir, /*RequireExists=*/false, /*Tree=*/true);
	IFileManager::Get().MakeDirectory(*JobDir, /*Tree=*/true);
}

bool FUnrealCanvasConverterProcess::PrepareProject()
{
	using namespace UE::UnrealCanvas::Converter;
	// From the editor's settings now: they may have changed since the last converter started. A folder per content,
	// written once and never replaced, since another editor of this project may be starting a converter on it. The
	// config first, and the project file only once the config is there, so a project file means a complete project.
	const Private::FConverterProjectConfig Config = Private::GetConverterProjectConfig();
	const uint32 ContentHash = FCrc::StrCrc32(*(FString(Private::ConverterProjectJson) + Config.Engine + Config.Editor));
	const FString ProjectDir = ConverterRoot / FString::Printf(TEXT("Project-%08x"), ContentHash);
	ConverterProject = ProjectDir / TEXT("UnrealCanvasConverter.uproject");
	if (!IFileManager::Get().FileExists(*ConverterProject)
		&& Private::WriteProjectFile(ProjectDir / TEXT("Config") / TEXT("DefaultEngine.ini"), Config.Engine)
		&& (Config.Editor.IsEmpty() || Private::WriteProjectFile(ProjectDir / TEXT("Config") / TEXT("DefaultEditor.ini"), Config.Editor)))
	{
		Private::WriteProjectFile(ConverterProject, Private::ConverterProjectJson);
	}
	return IFileManager::Get().FileExists(*ConverterProject);
}

FUnrealCanvasConverterProcess::~FUnrealCanvasConverterProcess()
{
	const bool bGone = Shutdown();
	if (Process.IsValid())
	{
		FPlatformProcess::CloseProc(Process);
	}
	// A converter still running may write into it; its watchdog ends it with this editor, and a later session deletes
	// the folder.
	if (bGone)
	{
		IFileManager::Get().DeleteDirectory(*JobDir, /*RequireExists=*/false, /*Tree=*/true);
	}
}

bool FUnrealCanvasConverterProcess::Shutdown()
{
	Stop(UE::UnrealCanvas::Converter::Private::ShutdownWaitSeconds);
	return !Process.IsValid() || !FPlatformProcess::IsProcRunning(Process);
}

void FUnrealCanvasConverterProcess::Promote(FUnrealCanvasConverterJob& Job)
{
	using namespace UE::UnrealCanvas::Converter;
	if (Job.IsSettled() || Job.TakenAt > 0.0 || !Job.Name.StartsWith(TEXT("1")))
	{
		return;
	}
	// A rename: when the converter takes the job meanwhile, the move fails and the job is converting already.
	const FString UrgentName = TEXT("0") + Job.Name.Mid(1);
	if (IFileManager::Get().Move(*JobFile(JobDir, UrgentName), *JobFile(JobDir, Job.Name), /*Replace=*/false, /*EvenIfReadOnly=*/false, /*Attributes=*/false, /*bDoNotRetryOrError=*/true))
	{
		Job.Name = UrgentName;
	}
}

TSharedPtr<FUnrealCanvasConverterJob> FUnrealCanvasConverterProcess::Submit(const UE::UnrealCanvas::Converter::FJobSpec& Spec, const FString& Key, bool bUrgent, double MaxSeconds)
{
	using namespace UE::UnrealCanvas::Converter;
	if (!EnsureRunning())
	{
		return nullptr;
	}
	TSharedRef<FUnrealCanvasConverterJob> Job = MakeShared<FUnrealCanvasConverterJob>();
	Job->Name = MakeJobName(bUrgent, NextSequence++, Key);
	Job->MaxSeconds = MaxSeconds;
	// No retries on the game thread: a job that cannot be written now is imported in the editor.
	if (!WriteFileAtomically(JobFile(JobDir, Job->Name), JobToJson(Spec), /*bRetryMove=*/false))
	{
		UE_LOGF(LogUnrealCanvasConverter, Warning, "Could not write the job for %ls into %ls.", *Key, *JobDir);
		return nullptr;
	}
	Outstanding.RemoveAll([](const TWeakPtr<FUnrealCanvasConverterJob>& Weak)
	{
		const TSharedPtr<FUnrealCanvasConverterJob> Pinned = Weak.Pin();
		return !Pinned || Pinned->IsSettled();
	});
	// An idle converter's last progress may be minutes old: the wait for this job starts now.
	if (Outstanding.IsEmpty())
	{
		LastProgressAt = FPlatformTime::Seconds();
	}
	Outstanding.Add(Job);
	return Job;
}

bool FUnrealCanvasConverterProcess::Poll(FUnrealCanvasConverterJob& Job)
{
	using namespace UE::UnrealCanvas::Converter;
	if (Job.IsSettled())
	{
		return true;
	}
	IFileManager& FileManager = IFileManager::Get();
	const FString ResultPath = ResultFile(JobDir, Job.Name);
	if (FileManager.FileExists(*ResultPath))
	{
		bTookJobSinceLaunch = true;
		LastProgressAt = FPlatformTime::Seconds();
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *ResultPath) || !ResultFromJson(Text, Job.Result))
		{
			if (++Job.ResultReadFailures < Private::MaxResultReads)
			{
				return false;
			}
			Job.Result.Error = TEXT("the converter's answer is unreadable");
			Job.bFailed = true;
		}
		else if (!Job.Result.Primary.IsEmpty())
		{
			Job.bConverted = true;
		}
		else if (Job.Result.bCannotConvert)
		{
			Job.bConvertInEditor = true;
		}
		else
		{
			Job.bFailed = true;
		}
		FileManager.Delete(*ResultPath);
		if (!Job.bConverted)
		{
			UE_LOGF(LogUnrealCanvasConverter, Warning, "The converter did not convert %ls: %ls", *Job.Name, *Job.Result.Error);
		}
		return true;
	}

	RefreshOutstanding();
	if (Process.IsValid() && FPlatformProcess::IsProcRunning(Process))
	{
		const double Now = FPlatformTime::Seconds();
		if (bStoppedStuck)
		{
			// Stopped and still going: settle nothing until it has gone, so nothing deletes what it still writes.
			if (Now - StoppedAt > Private::RestopSeconds)
			{
				FPlatformProcess::TerminateProc(Process, /*KillTree=*/true);
				StoppedAt = Now;
			}
			return false;
		}
		if (!IsStuck())
		{
			return false;
		}
		// No wait here, on the game thread: a later poll settles its jobs once it has gone.
		UE_LOGF(LogUnrealCanvasConverter, Warning, "The converter is stuck; stopping it.");
		FPlatformProcess::TerminateProc(Process, /*KillTree=*/true);
		bStoppedStuck = true;
		StoppedAt = Now;
		return false;
	}
	HandleEnded();
	if (!Job.IsSettled() && !EnsureRunning())
	{
		SettleWaitingInEditor();
	}
	return Job.IsSettled();
}

void FUnrealCanvasConverterProcess::RefreshOutstanding()
{
	using namespace UE::UnrealCanvas::Converter;
	if (LastRefreshFrame == GFrameCounter)
	{
		return;
	}
	LastRefreshFrame = GFrameCounter;
	IFileManager& FileManager = IFileManager::Get();
	for (const TWeakPtr<FUnrealCanvasConverterJob>& Weak : Outstanding)
	{
		const TSharedPtr<FUnrealCanvasConverterJob> Job = Weak.Pin();
		if (!Job || Job->IsSettled())
		{
			continue;
		}
		if (Job->TakenAt == 0.0 && FileManager.FileExists(*RunningFile(JobDir, Job->Name)))
		{
			Job->TakenAt = FPlatformTime::Seconds();
			LastProgressAt = Job->TakenAt;
			bTookJobSinceLaunch = true;
		}
		else if (FileManager.FileExists(*ResultFile(JobDir, Job->Name)))
		{
			LastProgressAt = FPlatformTime::Seconds();
			bTookJobSinceLaunch = true;
		}
	}
}

bool FUnrealCanvasConverterProcess::IsStuck() const
{
	const double Now = FPlatformTime::Seconds();
	bool bAnyTaken = false;
	bool bAnyWaiting = false;
	for (const TWeakPtr<FUnrealCanvasConverterJob>& Weak : Outstanding)
	{
		const TSharedPtr<FUnrealCanvasConverterJob> Job = Weak.Pin();
		if (!Job || Job->IsSettled())
		{
			continue;
		}
		if (Job->TakenAt > 0.0)
		{
			if (Now - Job->TakenAt > Job->MaxSeconds)
			{
				return true;
			}
			bAnyTaken = true;
		}
		else
		{
			bAnyWaiting = true;
		}
	}
	// Jobs wait while it holds none: a converter takes the next within seconds unless it is stuck starting or between jobs.
	return bAnyWaiting && !bAnyTaken && Now - LastProgressAt > UE::UnrealCanvas::Converter::Private::StuckSeconds;
}

void FUnrealCanvasConverterProcess::Stop(double WaitSeconds)
{
	if (Process.IsValid() && FPlatformProcess::IsProcRunning(Process))
	{
		FPlatformProcess::TerminateProc(Process, /*KillTree=*/true);
		const double GiveUpAt = FPlatformTime::Seconds() + WaitSeconds;
		while (FPlatformProcess::IsProcRunning(Process) && FPlatformTime::Seconds() < GiveUpAt)
		{
			FPlatformProcess::Sleep(0.05f);
		}
	}
}

void FUnrealCanvasConverterProcess::HandleEnded()
{
	using namespace UE::UnrealCanvas::Converter;
	if (!Process.IsValid())
	{
		return;
	}
	int32 ReturnCode = 0;
	const bool bHasReturnCode = FPlatformProcess::GetProcReturnCode(Process, &ReturnCode);
	FPlatformProcess::CloseProc(Process);
	// The converter exits with 0 when idle; anything else (a crash while starting, an import past its deadline, an end
	// whose code cannot be read) counts.
	bool bAbnormal = bStoppedStuck || !bHasReturnCode || ReturnCode != 0;
	bStoppedStuck = false;

	// A job it took and never answered fails rather than going to the editor: its import may be what ended the
	// converter. An answer it wrote before it ended still counts. Waiting jobs wait for the next converter.
	IFileManager& FileManager = IFileManager::Get();
	bool bAnyWaiting = false;
	for (const TWeakPtr<FUnrealCanvasConverterJob>& Weak : Outstanding)
	{
		const TSharedPtr<FUnrealCanvasConverterJob> Job = Weak.Pin();
		if (!Job || Job->IsSettled() || FileManager.FileExists(*ResultFile(JobDir, Job->Name)))
		{
			continue;
		}
		if (FileManager.FileExists(*JobFile(JobDir, Job->Name)))
		{
			bAnyWaiting = true;
			continue;
		}
		UE_LOGF(LogUnrealCanvasConverter, Warning, "The converter ended while converting %ls.", *Job->Name);
		FileManager.Delete(*RunningFile(JobDir, Job->Name));
		Job->Result.Error = TEXT("the converter ended while converting it");
		Job->bFailed = true;
		Job->bEndedConverter = true;
		bAbnormal = true;
	}
	// A converter started for waiting jobs that ended without taking one never got to work.
	bAbnormal |= bAnyWaiting && !bTookJobSinceLaunch;
	if (bAbnormal)
	{
		++Failures;
	}
	UE_LOGF(LogUnrealCanvasConverter, Log, "The converter ended (exit code %d)%ls.", ReturnCode, bAbnormal ? TEXT(", abnormally") : TEXT(""));
}

void FUnrealCanvasConverterProcess::SettleWaitingInEditor()
{
	using namespace UE::UnrealCanvas::Converter;
	IFileManager& FileManager = IFileManager::Get();
	for (const TWeakPtr<FUnrealCanvasConverterJob>& Weak : Outstanding)
	{
		const TSharedPtr<FUnrealCanvasConverterJob> Job = Weak.Pin();
		// Only jobs still waiting: an answer already written is read on the next poll, and a taken job is settled when its
		// converter ends.
		const FString Waiting = JobFile(JobDir, Job ? Job->Name : FString());
		if (!Job || Job->IsSettled() || FileManager.FileExists(*ResultFile(JobDir, Job->Name)) || !FileManager.FileExists(*Waiting))
		{
			continue;
		}
		// A job file that will not delete could still be taken by a later converter, into the folder the claim protects: it
		// stays outstanding, and the next poll withdraws it again.
		if (FileManager.Delete(*Waiting))
		{
			Job->bConvertInEditor = true;
		}
		else
		{
			UE_LOGF(LogUnrealCanvasConverter, Warning, "Could not withdraw the job %ls; trying again.", *Job->Name);
		}
	}
}

bool FUnrealCanvasConverterProcess::EnsureRunning()
{
	using namespace UE::UnrealCanvas::Converter;
	if (Process.IsValid())
	{
		if (FPlatformProcess::IsProcRunning(Process))
		{
			return true;
		}
		HandleEnded();
	}
	// Without a complete project no converter can start, and the session imports in the editor.
	if (Failures >= Private::MaxFailures || !PrepareProject())
	{
		return false;
	}

	// The editor's own executable, so engine, plugins and importers match it, on the converter's project, which carries
	// the editor's import settings. No Unreal Canvas bridge, which a host app may enable for every project: it would
	// start an MCP server and list the converter as an editor. Only the local Zen cache, in the editor's namespace, which
	// the editor reads first: the cloud cache's login held a converter's start for 12 s, and what it builds is new
	// content anyway. (An editor running without Zen reads a file system store instead, and builds the derived data of
	// what it loads itself.) Below the editor's priority, so its builds never starve the editor's frames.
	const FString Params = FString::Printf(
		TEXT("\"%s\" -run=UnrealCanvasConvert -%s\"%s\" -%s%u -unattended -nullrhi -nosplash -nosound -DisablePlugins=UnrealCanvasBridge -DDC=NoShared"),
		*ConverterProject, JobDirSwitch, *JobDir, ParentSwitch, FPlatformProcess::GetCurrentProcessId());
	uint32 ProcessId = 0;
	Process = FPlatformProcess::CreateProc(FPlatformProcess::ExecutablePath(), *Params,
		/*bLaunchDetached=*/false, /*bLaunchHidden=*/true, /*bLaunchReallyHidden=*/true, &ProcessId,
		/*PriorityModifier=*/-1, /*OptionalWorkingDirectory=*/nullptr, /*PipeWriteChild=*/nullptr);
	if (!Process.IsValid())
	{
		++Failures;
		UE_LOGF(LogUnrealCanvasConverter, Warning, "Could not start the converter (%ls %ls).", FPlatformProcess::ExecutablePath(), *Params);
		return false;
	}
	LastProgressAt = FPlatformTime::Seconds();
	bTookJobSinceLaunch = false;
	UE_LOGF(LogUnrealCanvasConverter, Log, "Started the converter (process %u) on %ls.", ProcessId, *JobDir);
	return true;
}
