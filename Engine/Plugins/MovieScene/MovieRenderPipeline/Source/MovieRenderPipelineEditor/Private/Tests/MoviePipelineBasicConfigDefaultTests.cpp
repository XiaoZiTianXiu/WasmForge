// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "MoviePipelineBasicConfig.h"
#include "MoviePipelineQueue.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

namespace UE::MovieRenderPipelineEditor::Private::Tests
{
namespace
{
const TCHAR* DefaultBasicConfigPackageName = TEXT("/Temp/MovieRenderPipeline/BasicConfigDefaults");

/** Remove the saved default from memory and disk, for restoring a machine that had no default before the test ran. */
void RemoveSavedDefault()
{
	if (UPackage* Package = FindPackage(nullptr, DefaultBasicConfigPackageName))
	{
		ForEachObjectWithPackage(Package, [](UObject* Object)
		{
			Object->ClearFlags(RF_Standalone | RF_Public);
			Object->MarkAsGarbage();
			return true;
		});

		// Free the package name immediately rather than waiting for GC, so GetSavedDefault() can't find it.
		Package->Rename(*MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("BasicConfigDefaults_Removed")).ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
		Package->MarkAsGarbage();
	}

	const FString Filename = FPackageName::LongPackageNameToFilename(DefaultBasicConfigPackageName, FPackageName::GetAssetPackageExtension());
	IFileManager::Get().Delete(*Filename, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBasicConfigSaveAsDefaultTest, "VirtualProduction.MovieGraph.BasicConfig.SaveAsDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBasicConfigSaveAsDefaultTest::RunTest(const FString& Parameters)
{
	// The default is per-user state, so put back whatever was there before the test overwrote it.
	TStrongObjectPtr<UMoviePipelineBasicConfig> OriginalDefault;
	if (const UMoviePipelineBasicConfig* ExistingDefault = UMoviePipelineBasicConfig::GetSavedDefault())
	{
		OriginalDefault.Reset(DuplicateObject(ExistingDefault, GetTransientPackage()));
	}
	ON_SCOPE_EXIT
	{
		if (OriginalDefault)
		{
			UMoviePipelineBasicConfig::SaveAsDefault(OriginalDefault.Get());
		}
		else
		{
			RemoveSavedDefault();
		}
	};

	const UMoviePipelineBasicConfig* DefaultBeforeNull = UMoviePipelineBasicConfig::GetSavedDefault();
	UMoviePipelineBasicConfig::SaveAsDefault(nullptr);
	TestTrue(TEXT("Saving a null config leaves the default unchanged"), UMoviePipelineBasicConfig::GetSavedDefault() == DefaultBeforeNull);

	TStrongObjectPtr<UMoviePipelineBasicConfig> Config(NewObject<UMoviePipelineBasicConfig>(GetTransientPackage()));
	Config->FileNameFormat = TEXT("SaveAsDefaultTest_{frame_number}");
	Config->bOverride_FileNameFormat = true;
	Config->CustomStartFrame = 11;
	Config->bOverride_CustomStartFrame = true;
	Config->DeferredAntiAliasingMethod = EAntiAliasingMethod::AAM_FXAA;
	Config->bOverride_DeferredAntiAliasingMethod = true;

	UMoviePipelineBasicConfig::SaveAsDefault(Config.Get());

	const UMoviePipelineBasicConfig* SavedDefault = UMoviePipelineBasicConfig::GetSavedDefault();
	if (!TestNotNull(TEXT("A default exists after saving"), SavedDefault))
	{
		return false;
	}
	TestTrue(TEXT("The saved default is a copy, not the passed config"), SavedDefault != Config.Get());
	TestTrue(TEXT("The saved default is on disk"), FPackageName::DoesPackageExist(DefaultBasicConfigPackageName));
	TestEqual(TEXT("Values are saved"), SavedDefault->FileNameFormat, Config->FileNameFormat);
	TestEqual(TEXT("Values are saved"), SavedDefault->CustomStartFrame, 11);
	TestFalse(TEXT("Shot-only override flags are cleared"), static_cast<bool>(SavedDefault->bOverride_FileNameFormat));
	TestTrue(TEXT("Job-level flags are kept"), static_cast<bool>(SavedDefault->bOverride_CustomStartFrame));
	TestTrue(TEXT("Job-level flags are kept"), static_cast<bool>(SavedDefault->bOverride_DeferredAntiAliasingMethod));
	TestTrue(TEXT("The passed config is not modified"), static_cast<bool>(Config->bOverride_FileNameFormat));

	UMoviePipelineExecutorJob* Job = NewObject<UMoviePipelineExecutorJob>(GetTransientPackage());
	const UMoviePipelineBasicConfig* JobConfig = Job->SetupBasicConfiguration();
	if (!TestNotNull(TEXT("New job gets a Basic config"), JobConfig))
	{
		return false;
	}
	TestTrue(TEXT("New job's config is its own copy"), JobConfig != SavedDefault);
	TestEqual(TEXT("New job picks up the saved default"), JobConfig->FileNameFormat, Config->FileNameFormat);
	TestEqual(TEXT("New job picks up the saved default"), JobConfig->CustomStartFrame, 11);

	Config->CustomStartFrame = 22;
	UMoviePipelineBasicConfig::SaveAsDefault(Config.Get());
	TestEqual(TEXT("Saving again replaces the default"), UMoviePipelineBasicConfig::GetSavedDefault()->CustomStartFrame, 22);

	// Edit the live default in place, then persist it by passing it back in.
	UMoviePipelineBasicConfig* LiveDefault = const_cast<UMoviePipelineBasicConfig*>(UMoviePipelineBasicConfig::GetSavedDefault());
	LiveDefault->CustomStartFrame = 33;
	LiveDefault->bOverride_FileNameFormat = true;
	UMoviePipelineBasicConfig::SaveAsDefault(LiveDefault);
	TestTrue(TEXT("Saving the live default keeps the same object"), UMoviePipelineBasicConfig::GetSavedDefault() == LiveDefault);
	TestEqual(TEXT("Saving the live default keeps its values"), LiveDefault->CustomStartFrame, 33);
	TestEqual(TEXT("Saving the live default keeps its values"), LiveDefault->FileNameFormat, Config->FileNameFormat);
	TestFalse(TEXT("Saving the live default clears shot-only flags"), static_cast<bool>(LiveDefault->bOverride_FileNameFormat));

	return true;
}
}

#endif // WITH_DEV_AUTOMATION_TESTS
