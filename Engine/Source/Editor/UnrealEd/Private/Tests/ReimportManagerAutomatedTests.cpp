// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EditorReimportHandler.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/TextBuffer.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::Editor::ReimportManagerTests
{
	// Claims only its own target, keeps the source path it is given, and records the automated flag at each step.
	class FRecordingReimportHandler : public FReimportHandler
	{
	public:
		FRecordingReimportHandler(UObject* InTarget, const TArray<FString>& InSourceFiles)
			: Target(InTarget)
			, SourceFiles(InSourceFiles)
		{
		}

		virtual bool CanReimport(UObject* Obj, TArray<FString>& OutFilenames) override
		{
			if (Obj != Target)
			{
				return false;
			}
			bAutomatedWhenAsked = IsAutomatedReimport();
			OutFilenames.Append(SourceFiles);
			return true;
		}

		virtual void SetReimportPaths(UObject* Obj, const TArray<FString>& NewReimportPaths) override
		{
			if (Obj == Target)
			{
				SourceFiles = NewReimportPaths;
			}
		}

		virtual EReimportResult::Type Reimport(UObject* Obj) override
		{
			bAutomatedWhenReimported = IsAutomatedReimport();
			return EReimportResult::Succeeded;
		}

		bool bAutomatedWhenAsked = false;
		bool bAutomatedWhenReimported = false;

	private:
		UObject* Target = nullptr;
		TArray<FString> SourceFiles;
	};

	BEGIN_DEFINE_SPEC(FReimportManagerAutomatedSpec, "Editor.Import.ReimportManager", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

		TStrongObjectPtr<UTextBuffer> Target;
		FString SourceFile;

		bool Reimport(FRecordingReimportHandler* SpecifiedHandler, bool bAutomated)
		{
			return FReimportManager::Instance()->Reimport(Target.Get(), false /* bAskForNewFileIfMissing */, false /* bShowNotification */, FString(), SpecifiedHandler, INDEX_NONE, false /* bForceNewFile */, bAutomated);
		}

	END_DEFINE_SPEC(FReimportManagerAutomatedSpec)

	void FReimportManagerAutomatedSpec::Define()
	{
		BeforeEach([this]()
		{
			Target.Reset(NewObject<UTextBuffer>(GetTransientPackage()));
			IFileManager::Get().MakeDirectory(*FPaths::AutomationTransientDir(), true /* Tree */);
			SourceFile = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("ReimportManagerSpec"), TEXT(".txt")));
			TestTrue(TEXT("Write source file"), FFileHelper::SaveStringToFile(TEXT("source"), *SourceFile));
		});

		AfterEach([this]()
		{
			IFileManager::Get().Delete(*SourceFile);
			Target.Reset();
		});

		It("tells the handler an automated reimport is automated before asking if it can reimport", [this]()
		{
			FRecordingReimportHandler Handler(Target.Get(), { SourceFile });
			TestTrue(TEXT("Reimported"), Reimport(&Handler, true));
			TestTrue(TEXT("Automated when asked"), Handler.bAutomatedWhenAsked);
			TestTrue(TEXT("Automated when reimported"), Handler.bAutomatedWhenReimported);
			TestFalse(TEXT("Automated afterwards"), Handler.IsAutomatedReimport());
		});

		It("tells a handler it finds itself that an automated reimport is automated", [this]()
		{
			FRecordingReimportHandler Handler(Target.Get(), { SourceFile });
			TestTrue(TEXT("Reimported"), Reimport(nullptr, true));
			TestTrue(TEXT("Automated when asked"), Handler.bAutomatedWhenAsked);
			TestFalse(TEXT("Automated afterwards"), Handler.IsAutomatedReimport());
		});

		It("leaves an interactive reimport interactive", [this]()
		{
			FRecordingReimportHandler Handler(Target.Get(), { SourceFile });
			TestTrue(TEXT("Reimported"), Reimport(&Handler, false));
			TestFalse(TEXT("Automated when asked"), Handler.bAutomatedWhenAsked);
			TestFalse(TEXT("Automated when reimported"), Handler.bAutomatedWhenReimported);
		});
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
