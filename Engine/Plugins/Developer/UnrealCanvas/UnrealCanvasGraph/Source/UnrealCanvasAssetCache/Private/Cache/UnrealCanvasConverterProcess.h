// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// The conversion cache's converter: a second process of the editor's executable (-run=UnrealCanvasConvert) that runs
// the importers, so the editor's game thread never holds an import. It runs a small project of its own, written into
// the editor's Saved folder, with only the cache's plugin enabled: it starts in seconds whatever the editor's project
// loads. The editor writes a job file into its job folder; the converter takes it, imports and saves the packages into
// the entry folder the editor claimed, and writes a result file. The editor then loads the packages asynchronously and
// records the entry as if it had imported it itself.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "HAL/PlatformProcess.h"
#include "Logging/LogMacros.h"
#include "Templates/SharedPointer.h"
#include "UObject/StrongObjectPtr.h"

DECLARE_LOG_CATEGORY_EXTERN(LogUnrealCanvasConverter, Log, All);

namespace UE::UnrealCanvas::Converter
{
	/** The switch that makes a process a converter: the folder its jobs arrive in. */
	inline const TCHAR* const JobDirSwitch = TEXT("UnrealCanvasConverterJobs=");
	/** The editor a converter works for: it exits when that process does. */
	inline const TCHAR* const ParentSwitch = TEXT("UnrealCanvasConverterParent=");

	/** What the editor asks the converter to convert, and where to. */
	struct FJobSpec
	{
		FString Kind;
		FString FilePath;
		FString Hash;
		/** The entry's long package folder, which the editor has claimed. */
		FString Folder;
		FString AssetName;
		/** The disk folder the cache's mount root maps to. */
		FString DiskRoot;
	};

	/** The converter's answer to a job. */
	struct FJobResult
	{
		/** The primary's object path; empty when the conversion failed. */
		FString Primary;
		TArray<FString> Siblings;
		FString Error;
		/** The converter never ran an importer on it (no importer for the kind, an unreadable job): the editor can. */
		bool bCannotConvert = false;
		/** How long the import took in the converter. */
		double Seconds = 0.0;
	};

	/** True in a converter process. */
	bool IsConverterProcess();

	/** A job's file name: urgent jobs sort before background ones, each in the order the editor sent them. */
	FString MakeJobName(bool bUrgent, uint32 Sequence, const FString& Key);

	/** A job waiting for the converter. */
	FString JobFile(const FString& JobDir, const FString& Name);
	/** A job the converter took. One taken and never answered is one the converter died on. */
	FString RunningFile(const FString& JobDir, const FString& Name);
	/** The converter's answer to a job. */
	FString ResultFile(const FString& JobDir, const FString& Name);

	FString JobToJson(const FJobSpec& Spec);
	bool JobFromJson(const FString& Text, FJobSpec& OutSpec);
	FString ResultToJson(const FJobResult& Result);
	bool ResultFromJson(const FString& Text, FJobResult& OutResult);

	/** Writes Text to Path through a temporary file, so the other process never reads a partial file. bRetryMove waits
	 *  out a scanner briefly holding the file, for seconds at worst: never on the editor's game thread. */
	bool WriteFileAtomically(const FString& Path, const FString& Text, bool bRetryMove);

	/** Deletes the folders this process's mesh imports copy artifacts into that processes no longer running left in its
	 *  Saved folder (UnrealCanvasAssetConversionCache.cpp). */
	void DeleteLeftoverImportCopies();
}

/** A job handed to the converter, as the editor tracks it until the converter answers. */
struct FUnrealCanvasConverterJob
{
	FString Name;
	/** The longest the converter may hold the job before the editor takes it for stuck. */
	double MaxSeconds = 0.0;
	/** When the converter took the job (FPlatformTime::Seconds()); 0 while it waits. */
	double TakenAt = 0.0;
	/** The converter answered with a converted primary. */
	bool bConverted = false;
	/** The converter never ran an importer on it: the editor imports it itself. */
	bool bConvertInEditor = false;
	/** Its importer failed in the converter, or the converter ended while converting it: the conversion failed. */
	bool bFailed = false;
	/** The converter ended while converting it: the file may be what ended it, so nothing imports it again this session. */
	bool bEndedConverter = false;
	/** Reads of its answer that failed (a scanner holding the file); the answer is read again on the next poll. */
	int32 ResultReadFailures = 0;
	UE::UnrealCanvas::Converter::FJobResult Result;
	/** Packages of the answer still loading in the editor; INDEX_NONE until their loads start. */
	int32 LoadsPending = INDEX_NONE;
	/** One of the answer's packages did not load: the entry would be incomplete. */
	bool bLoadFailed = false;
	/** The assets of the answer's loaded packages, kept until the entry is recorded so a garbage collection cannot drop
	 *  them. */
	TArray<TStrongObjectPtr<UObject>> Loaded;

	bool IsSettled() const
	{
		return bConverted || bConvertInEditor || bFailed;
	}
};

/** The editor's side of the converter: starts the process, hands it jobs, and reads its answers. Game thread. */
class FUnrealCanvasConverterProcess
{
public:
	FUnrealCanvasConverterProcess();
	/** Stops the converter, and deletes the job folder once it has gone. */
	~FUnrealCanvasConverterProcess();

	/** Hands a job to the converter, starting it when needed. MaxSeconds bounds how long the converter may hold it.
	 *  Null when no converter can run in this session. */
	TSharedPtr<FUnrealCanvasConverterJob> Submit(const UE::UnrealCanvas::Converter::FJobSpec& Spec, const FString& Key, bool bUrgent, double MaxSeconds);

	/** Reads the converter's answer to Job: true once Job is settled. */
	bool Poll(FUnrealCanvasConverterJob& Job);

	/** Moves a job the converter has not taken yet ahead of the background jobs waiting with it. */
	void Promote(FUnrealCanvasConverterJob& Job);

	/** Stops the converter for good. False when it is still running a few seconds later: it may still write into the
	 *  folders of the jobs it held. */
	bool Shutdown();

private:
	/** Starts a converter unless one runs, after settling what an ended one held. False when none can run. */
	bool EnsureRunning();
	/** Writes the converter's project for the editor's current import settings unless it exists. False when it is not
	 *  there afterwards. */
	bool PrepareProject();
	/** Notes which outstanding jobs the converter has taken or answered since the last look, once a frame. */
	void RefreshOutstanding();
	/** True when the running converter holds a job past its deadline, or leaves jobs waiting without taking any. */
	bool IsStuck() const;
	/** Stops the converter and waits up to WaitSeconds for it to go, so the files it held can be deleted. */
	void Stop(double WaitSeconds);
	/** The converter has ended: settles the jobs it took and never answered, and counts an abnormal end. */
	void HandleEnded();
	/** No converter can run: the waiting jobs go to the editor. */
	void SettleWaitingInEditor();

	/** The folder of the converter's projects, and the job folders of every editor of this project. */
	FString ConverterRoot;
	/** The converter's project file, in a folder named after its content. */
	FString ConverterProject;
	FString JobDir;
	FProcHandle Process;
	/** When the editor last asked a stuck converter to stop. */
	double StoppedAt = 0.0;
	/** When the current converter started, or was last seen taking or answering a job. */
	double LastProgressAt = 0.0;
	uint64 LastRefreshFrame = 0;
	/** The editor stopped the converter for stuck: its end counts as a failure. */
	bool bStoppedStuck = false;
	/** The current converter has taken or answered a job. */
	bool bTookJobSinceLaunch = false;
	uint32 NextSequence = 0;
	/** Jobs handed to the converter and not yet settled. */
	TArray<TWeakPtr<FUnrealCanvasConverterJob>> Outstanding;
	/** Converters that ended abnormally. After a few the session imports in the editor. */
	int32 Failures = 0;
};
