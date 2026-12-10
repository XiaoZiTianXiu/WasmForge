// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "AnimGenOfflineWorkerSubprocess.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "LearningTrainer.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AutomationCommon.h"

// 1. Classify routine worker lines and verify they log as Verbose.
// 2. Classify lines that mention a warning, an error, an exception, a failure, "could not" or "cannot" in any letter case and verify they log as Warning.
// 3. Classify a Python traceback with indented frames, a blank line and its final exception line and verify every line logs as Error.
// 4. Verify the line after the final exception line logs as Verbose again, so a traceback does not swallow later output.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineWorkerOutputClassificationTest, "Animation.AnimGenOffline.Core.Worker.OutputClassification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineWorkerOutputClassificationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using ELineSeverity = FAnimGenOfflineWorkerSubprocess::ELineSeverity;
	FAnimGenOfflineWorkerSubprocess Subprocess;

	TestEqual(TEXT("A progress line is verbose"), Subprocess.ClassifyLine(TEXT("[Worker] Sampling 300 frames at 30 fps...")), ELineSeverity::Verbose);
	TestEqual(TEXT("An empty line is verbose"), Subprocess.ClassifyLine(TEXT("")), ELineSeverity::Verbose);

	TestEqual(TEXT("A Python warning is a warning"),
		Subprocess.ClassifyLine(TEXT("C:/site-packages/torch/nn.py:12: UserWarning: deprecated")), ELineSeverity::Warning);
	TestEqual(TEXT("An error line is a warning"), Subprocess.ClassifyLine(TEXT("[Worker] ERROR while reading the cache")), ELineSeverity::Warning);
	TestEqual(TEXT("An exception line is a warning"), Subprocess.ClassifyLine(TEXT("[Worker] Exception in the request loop")), ELineSeverity::Warning);
	TestEqual(TEXT("A failure line is a warning"),
		Subprocess.ClassifyLine(TEXT("[Worker] Weight cache inspection failed; using the size heuristic.")), ELineSeverity::Warning);
	TestEqual(TEXT("A could not line is a warning"), Subprocess.ClassifyLine(TEXT("[Worker] Could not open the cache")), ELineSeverity::Warning);
	TestEqual(TEXT("A cannot line is a warning"), Subprocess.ClassifyLine(TEXT("[Worker] Cannot reach the GPU")), ELineSeverity::Warning);

	TestEqual(TEXT("A traceback header is an error"), Subprocess.ClassifyLine(TEXT("Traceback (most recent call last):")), ELineSeverity::Error);
	TestEqual(TEXT("A traceback frame is an error"),
		Subprocess.ClassifyLine(TEXT("  File \"generator_worker.py\", line 10, in <module>")), ELineSeverity::Error);
	TestEqual(TEXT("A traceback source line is an error"), Subprocess.ClassifyLine(TEXT("    main()")), ELineSeverity::Error);
	TestEqual(TEXT("A blank line inside a traceback is an error"), Subprocess.ClassifyLine(TEXT("")), ELineSeverity::Error);
	TestEqual(TEXT("The final exception line is an error"), Subprocess.ClassifyLine(TEXT("ValueError: bad input")), ELineSeverity::Error);
	TestEqual(TEXT("Output after the traceback is verbose again"), Subprocess.ClassifyLine(TEXT("[Worker] Generation complete.")), ELineSeverity::Verbose);
	return true;
}

// 1. Launch the bundled Python to print a routine line and an unterminated last line that mentions a problem, and pump Update until it ends.
// 2. Verify the unterminated line is still forwarded once at Warning level and the process is released.
// 3. Launch a process that exits at once and wait for it to end without calling Update, then launch again.
// 4. Verify the second launch succeeds without an ensure, since an ended process is released first, and pump it until it ends.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineWorkerSubprocessPipeTest, "Animation.AnimGenOffline.Core.Worker.SubprocessPipe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineWorkerSubprocessPipeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const FString PythonExe = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(
		*UE::Learning::Trainer::GetPythonExecutablePath(FPaths::ProjectIntermediateDir()));
	if (!FPaths::FileExists(PythonExe))
	{
		AddInfo(FString::Printf(TEXT("Skipped, the bundled Python '%s' is not installed."), *PythonExe));
		return true;
	}

	// Pumps Update until the process ends, so its output is forwarded and the process released.
	const auto PumpUntilEnded = [this](FAnimGenOfflineWorkerSubprocess& Subprocess)
		{
			const double DeadlineSeconds = FPlatformTime::Seconds() + 30.0;
			while (Subprocess.Update())
			{
				if (FPlatformTime::Seconds() > DeadlineSeconds)
				{
					AddError(TEXT("The subprocess did not end in time."));
					Subprocess.Terminate();
					return;
				}
				FPlatformProcess::Sleep(0.01f);
			}
		};

	FAnimGenOfflineWorkerSubprocess Subprocess;
	AddExpectedMessagePlain(TEXT("Worker: worker could not finish"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	if (!TestTrue(TEXT("The first process launches"),
		Subprocess.Launch(PythonExe, TEXT("-c \"import sys; print('routine line'); sys.stdout.write('worker could not finish')\""))))
	{
		return false;
	}
	PumpUntilEnded(Subprocess);
	TestFalse(TEXT("An ended process is released"), Subprocess.IsRunning());

	if (!TestTrue(TEXT("The second process launches"), Subprocess.Launch(PythonExe, TEXT("-c \"pass\""))))
	{
		return false;
	}
	const double DeadlineSeconds = FPlatformTime::Seconds() + 30.0;
	while (Subprocess.IsRunning() && FPlatformTime::Seconds() < DeadlineSeconds)
	{
		FPlatformProcess::Sleep(0.01f);
	}
	TestTrue(TEXT("A process that ended without an Update does not block the next launch"), Subprocess.Launch(PythonExe, TEXT("-c \"pass\"")));
	PumpUntilEnded(Subprocess);
	return true;
}

// 1. Submit a request to the deterministic worker in a private worker pool and verify its request file exists while it runs or right after.
// 2. Poll until the worker leaves the running state and read the output.
// 3. Verify the request file is deleted, since a request can carry credentials such as an access token.
// 4. Shut the worker down. The private pool goes with the latent command.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineWorkerRequestFileTest, "Animation.AnimGenOffline.Core.Worker.RequestFileDeleted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineWorkerRequestFileTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FAnimGenOfflineWorkerLaunchConfig Config;
	GetDefault<UAnimGenOfflineRegressionEditor>()->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);
	const TSharedRef<FAnimGenOfflineWorkerPool> WorkerPool = MakeShared<FAnimGenOfflineWorkerPool>();
	FAnimGenOfflineWorkerProcess* Worker = WorkerPool->FindOrAddWorker(Config);
	if (!Worker)
	{
		AddError(TEXT("Worker pool could not create the deterministic worker."));
		return false;
	}
	const FString RequestFilePath = FAnimGenOfflineWorkerProcess::GetExchangeDir(Config.WorkerScriptPath) / TEXT("request.json");
	FAnimGenOfflineInferenceInput Input;
	Input.NumFramesToGenerate = 1;
	Input.ModelFrameRate = 30;
	Input.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
	Input.StringParams.Add(TEXT("test_mode"), TEXT("success"));
	if (!TestTrue(TEXT("Worker starts"), Worker->Submit(Config, Input)))
	{
		Worker->Shutdown();
		return false;
	}
	TestTrue(TEXT("The request file is written for the worker"), IFileManager::Get().FileExists(*RequestFilePath));

	const double StartTime = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WorkerPool, Worker, RequestFilePath, StartTime]()
		{
			Worker->Poll();
			if (FPlatformTime::Seconds() - StartTime > 60.0)
			{
				AddError(TEXT("Worker request file test timed out."));
				Worker->Shutdown();
				return true;
			}
			if (Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running)
			{
				return false;
			}
			FAnimGenOfflineInferenceOutput Output;
			TestTrue(TEXT("Worker output is valid"), Worker->ReadOutput(Output));
			TestFalse(TEXT("The request file is deleted once the worker finished"), IFileManager::Get().FileExists(*RequestFilePath));
			Worker->Acknowledge();
			Worker->Shutdown();
			return true;
		}));
	return true;
}

#endif
