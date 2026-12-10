// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BaseMediaSourceColorSettings.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "FileMediaSource.h"
#include "HAL/FileManager.h"
#include "ITmvMediaModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "Utils/TmvMediaPathUtils.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/TmvMediaEditorTranscodeUtils.h"

namespace UE::TmvMediaEditor::Tests
{
	/** The encoder options struct of the named encoder factory, or null if the encoder isn't registered. */
	static const UScriptStruct* GetEncoderOptionsStruct(FName InEncoderName)
	{
		const ITmvMediaModule* TmvMediaModule = ITmvMediaModule::Get();
		const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> EncoderFactory = TmvMediaModule ? TmvMediaModule->FindEncoderFactory(InEncoderName) : nullptr;
		if (!EncoderFactory)
		{
			return nullptr;
		}
		TInstancedStruct<FTmvMediaEncoderOptions> Options;
		EncoderFactory->GetEncoderOptions(Options);
		return Options.GetScriptStruct();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaEditorSetupMediaSourceJobTest, "System.Plugins.TmvMedia.SetupMediaSourceJob", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTmvMediaEditorSetupMediaSourceJobTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor::Transcode;
	using namespace UE::TmvMediaEditor::Tests;
	using UE::TmvMedia::PathUtils::ConvertSanitizedPathToFull;

	// A folder of its own, deleted at the end.
	const FString MediaFolder = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("TmvMediaSetupJobTest"), FGuid::NewGuid().ToString()));
	const FString ImageFolder = FPaths::Combine(MediaFolder, TEXT("Shot010"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*MediaFolder, /*RequireExists*/ false, /*Tree*/ true);
	};
	if (!IFileManager::Get().MakeDirectory(*ImageFolder, /*Tree*/ true))
	{
		AddError(TEXT("Could not make the test folders."));
		return false;
	}
	auto IsOutputPath = [](const FTmvMediaTranscodeListItem& InJob, const FString& InExpectedPath)
	{
		return FPaths::IsSamePath(ConvertSanitizedPathToFull(InJob.Settings.OutputPath.Path), InExpectedPath);
	};

	// A name of its own, so that running the test again in the same session doesn't collide with the previous run's asset.
	const FString AssetName = MakeUniqueObjectName(GetTransientPackage(), UFileMediaSource::StaticClass(), TEXT("MS_SetupJobTest")).ToString();
	UFileMediaSource* MediaSource = NewObject<UFileMediaSource>(GetTransientPackage(), *AssetName);
	MediaSource->SetFilePath(FPaths::Combine(MediaFolder, TEXT("Clip.mp4")));

	// A video file to EXR: a sibling folder named after the file, read through a media player.
	FTmvMediaTranscodeListItem ExrJob;
	SetupMediaSourceJob(ExrJob, *MediaSource, EMediaSourceTranscodeOutput::Exr);
	TestEqual(TEXT("EXR job name"), ExrJob.Name, AssetName + TEXT("_EXR"));
	TestTrue(TEXT("EXR input source"), ExrJob.Settings.InputSource == ETmvMediaTranscodeInputSource::MediaSource);
	TestTrue(TEXT("EXR input media source"), ExrJob.Settings.InputMediaSource.Get() == MediaSource);
	TestTrue(TEXT("EXR output format"), ExrJob.Settings.OutputFormat == ETmvMediaTranscodeOutputFormat::FileSequence);
	TestTrue(TEXT("EXR output path is a sibling folder"), IsOutputPath(ExrJob, FPaths::Combine(MediaFolder, TEXT("Clip_EXR"))));
	TestEqual(TEXT("EXR output base name"), ExrJob.Settings.OutputBaseName, FString(TEXT("Clip.{frame_number}")));
	TestTrue(TEXT("EXR job reads a video file through a media player"), ExrJob.Settings.bUseMediaPlayer);
	if (const UScriptStruct* OpenExrOptions = GetEncoderOptionsStruct("OpenExr"))
	{
		TestTrue(TEXT("EXR job uses the OpenExr encoder"), ExrJob.EncoderOptions.GetScriptStruct() == OpenExrOptions);
	}

	// A video file to TMV: a sibling file named after the file.
	FTmvMediaTranscodeListItem TmvJob;
	SetupMediaSourceJob(TmvJob, *MediaSource, EMediaSourceTranscodeOutput::Tmv);
	TestEqual(TEXT("TMV job name"), TmvJob.Name, AssetName + TEXT("_TMV"));
	TestTrue(TEXT("TMV output format"), TmvJob.Settings.OutputFormat == ETmvMediaTranscodeOutputFormat::Container);
	TestTrue(TEXT("TMV output path is the media's folder"), IsOutputPath(TmvJob, MediaFolder));
	TestEqual(TEXT("TMV output base name"), TmvJob.Settings.OutputBaseName, FString(TEXT("Clip")));
	if (const UScriptStruct* OpenApvOptions = GetEncoderOptionsStruct("OpenApv"))
	{
		TestTrue(TEXT("TMV job uses the OpenApv encoder"), TmvJob.EncoderOptions.GetScriptStruct() == OpenApvOptions);
	}

	// A TMV file to TMV never writes over the source.
	MediaSource->SetFilePath(FPaths::Combine(MediaFolder, TEXT("Clip.tmv")));
	FTmvMediaTranscodeListItem TmvToTmvJob;
	SetupMediaSourceJob(TmvToTmvJob, *MediaSource, EMediaSourceTranscodeOutput::Tmv);
	TestEqual(TEXT("TMV from a TMV file gets a suffix"), TmvToTmvJob.Settings.OutputBaseName, FString(TEXT("Clip_2")));

	// Outputs of jobs already in the list are never targeted.
	UTmvMediaTranscodeList* JobList = NewObject<UTmvMediaTranscodeList>(GetTransientPackage());
	JobList->InsertItemAt(0, nullptr);
	JobList->InsertItemAt(1, nullptr);
	FTmvMediaTranscodeListItem* QueuedTmvJob = JobList->GetItemMutable(0);
	FTmvMediaTranscodeListItem* QueuedExrJob = JobList->GetItemMutable(1);
	if (!QueuedTmvJob || !QueuedExrJob)
	{
		AddError(TEXT("Could not make the queued jobs."));
		return false;
	}
	QueuedTmvJob->Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::Container;
	QueuedTmvJob->Settings.OutputPath.Path = MediaFolder;
	QueuedTmvJob->Settings.OutputBaseName = TEXT("Clip");
	QueuedExrJob->Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::FileSequence;
	QueuedExrJob->Settings.OutputPath.Path = FPaths::Combine(MediaFolder, TEXT("Clip_EXR"));
	MediaSource->SetFilePath(FPaths::Combine(MediaFolder, TEXT("Clip.mp4")));
	FTmvMediaTranscodeListItem QueuedTakenTmvJob;
	SetupMediaSourceJob(QueuedTakenTmvJob, *MediaSource, EMediaSourceTranscodeOutput::Tmv, JobList);
	TestEqual(TEXT("TMV targeted by a queued job gets a suffix"), QueuedTakenTmvJob.Settings.OutputBaseName, FString(TEXT("Clip_2")));
	FTmvMediaTranscodeListItem QueuedTakenExrJob;
	SetupMediaSourceJob(QueuedTakenExrJob, *MediaSource, EMediaSourceTranscodeOutput::Exr, JobList);
	TestTrue(TEXT("EXR folder targeted by a queued job gets a suffix"), IsOutputPath(QueuedTakenExrJob, FPaths::Combine(MediaFolder, TEXT("Clip_EXR_2"))));

	// Existing files next to the media are never targeted.
	if (!FFileHelper::SaveStringToFile(TEXT("other media"), *FPaths::Combine(MediaFolder, TEXT("Clip.tmv")))
		|| !IFileManager::Get().MakeDirectory(*FPaths::Combine(MediaFolder, TEXT("Clip_EXR")), /*Tree*/ true))
	{
		AddError(TEXT("Could not make the existing output files."));
		return false;
	}
	MediaSource->SetFilePath(FPaths::Combine(MediaFolder, TEXT("Clip.mp4")));
	FTmvMediaTranscodeListItem TakenTmvJob;
	SetupMediaSourceJob(TakenTmvJob, *MediaSource, EMediaSourceTranscodeOutput::Tmv);
	TestEqual(TEXT("TMV next to an existing TMV file gets a suffix"), TakenTmvJob.Settings.OutputBaseName, FString(TEXT("Clip_2")));
	FTmvMediaTranscodeListItem TakenExrJob;
	SetupMediaSourceJob(TakenExrJob, *MediaSource, EMediaSourceTranscodeOutput::Exr);
	TestTrue(TEXT("EXR next to an existing EXR folder gets a suffix"), IsOutputPath(TakenExrJob, FPaths::Combine(MediaFolder, TEXT("Clip_EXR_2"))));

	// A folder of image files: read directly, sibling folder and file named after the folder.
	if (!FFileHelper::SaveStringToFile(TEXT("not decoded"), *FPaths::Combine(ImageFolder, TEXT("Shot010.1001.exr"))))
	{
		AddError(TEXT("Could not write the test image file."));
		return false;
	}
	MediaSource->SetFilePath(ImageFolder);
	FTmvMediaTranscodeListItem FolderExrJob;
	SetupMediaSourceJob(FolderExrJob, *MediaSource, EMediaSourceTranscodeOutput::Exr);
	TestFalse(TEXT("A folder of image files is read without a media player"), FolderExrJob.Settings.bUseMediaPlayer);
	TestTrue(TEXT("Image sequence to EXR: sibling folder"), IsOutputPath(FolderExrJob, FPaths::Combine(MediaFolder, TEXT("Shot010_EXR"))));
	TestEqual(TEXT("Image sequence to EXR: base name"), FolderExrJob.Settings.OutputBaseName, FString(TEXT("Shot010.{frame_number}")));
	// Settings only the media player applies (EXR layer, proxy, source color override): media player. Set by reflection,
	// as the module reads them: Img Media Sources come from a plugin this module doesn't depend on.
	if (const UClass* ImgMediaSourceClass = FindObject<UClass>(nullptr, TEXT("/Script/ImgMedia.ImgMediaSource")))
	{
		auto MakeImgMediaSource = [ImgMediaSourceClass, &ImageFolder]()
		{
			UMediaSource* ImgMediaSource = NewObject<UMediaSource>(GetTransientPackage(), ImgMediaSourceClass);
			const FStructProperty* PathProperty = FindFProperty<FStructProperty>(ImgMediaSourceClass, TEXT("SequencePath"));
			if (PathProperty && PathProperty->Struct == FDirectoryPath::StaticStruct())
			{
				PathProperty->ContainerPtrToValuePtr<FDirectoryPath>(ImgMediaSource)->Path = ImageFolder;
			}
			return ImgMediaSource;
		};
		auto SetStringProperty = [ImgMediaSourceClass](UMediaSource* InImgMediaSource, const TCHAR* InPropertyName, const FString& InValue)
		{
			if (const FStrProperty* Property = FindFProperty<FStrProperty>(ImgMediaSourceClass, InPropertyName))
			{
				Property->SetPropertyValue_InContainer(InImgMediaSource, InValue);
			}
		};
		auto IsReadThroughMediaPlayer = [](const UMediaSource* InImgMediaSource)
		{
			FTmvMediaTranscodeListItem Job;
			SetupMediaSourceJob(Job, *InImgMediaSource, EMediaSourceTranscodeOutput::Exr);
			return Job.Settings.bUseMediaPlayer;
		};

		TestFalse(TEXT("An Img Media Source on a folder of image files is read without a media player"), IsReadThroughMediaPlayer(MakeImgMediaSource()));

		UMediaSource* LayerSource = MakeImgMediaSource();
		SetStringProperty(LayerSource, TEXT("LayerName"), TEXT("AOV"));
		TestTrue(TEXT("An Img Media Source with a Layer Name is read through a media player"), IsReadThroughMediaPlayer(LayerSource));

		UMediaSource* ProxySource = MakeImgMediaSource();
		SetStringProperty(ProxySource, TEXT("ProxyOverride"), TEXT("proxy_override"));
		TestFalse(TEXT("A Proxy Override without its subfolder is ignored, as the player does"), IsReadThroughMediaPlayer(ProxySource));
		if (IFileManager::Get().MakeDirectory(*FPaths::Combine(ImageFolder, TEXT("proxy_override")), /*Tree*/ true))
		{
			TestTrue(TEXT("An Img Media Source played through its Proxy Override is read through a media player"), IsReadThroughMediaPlayer(ProxySource));
		}
		else
		{
			AddError(TEXT("Could not make the proxy override folder."));
		}

		UMediaSource* ColorSource = MakeImgMediaSource();
		const FStructProperty* ColorProperty = FindFProperty<FStructProperty>(ImgMediaSourceClass, TEXT("SourceColorSettings"));
		if (ColorProperty && ColorProperty->Struct == FMediaSourceColorSettings::StaticStruct())
		{
			ColorProperty->ContainerPtrToValuePtr<FMediaSourceColorSettings>(ColorSource)->EncodingOverride = EMediaSourceEncoding::MSE_sRGB;
			TestTrue(TEXT("An Img Media Source with a source color override is read through a media player"), IsReadThroughMediaPlayer(ColorSource));
		}
		else
		{
			AddError(TEXT("Img Media Source has no SourceColorSettings."));
		}
	}
	else
	{
		AddWarning(TEXT("The Img Media plugin is not loaded: Img Media Source settings not tested."));
	}

	FTmvMediaTranscodeListItem FolderTmvJob;
	SetupMediaSourceJob(FolderTmvJob, *MediaSource, EMediaSourceTranscodeOutput::Tmv);
	TestTrue(TEXT("Image sequence to TMV: read through a media player, at the sequence's frame rate"), FolderTmvJob.Settings.bUseMediaPlayer);
	TestTrue(TEXT("Image sequence to TMV: sibling file"), IsOutputPath(FolderTmvJob, MediaFolder));

	// The project's default proxy, when the sequence has that subfolder, is played instead of the sequence: media player.
	const UClass* ImgMediaSettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/ImgMediaFactory.ImgMediaSettings"));
	UObject* ImgMediaSettings = ImgMediaSettingsClass ? ImgMediaSettingsClass->GetDefaultObject() : nullptr;
	const FBoolProperty* UseDefaultProxyProperty = ImgMediaSettings ? FindFProperty<FBoolProperty>(ImgMediaSettingsClass, TEXT("UseDefaultProxy")) : nullptr;
	const FStrProperty* DefaultProxyProperty = ImgMediaSettings ? FindFProperty<FStrProperty>(ImgMediaSettingsClass, TEXT("DefaultProxy")) : nullptr;
	if (UseDefaultProxyProperty && DefaultProxyProperty && IFileManager::Get().MakeDirectory(*FPaths::Combine(ImageFolder, TEXT("proxy")), /*Tree*/ true))
	{
		const bool bSavedUseDefaultProxy = UseDefaultProxyProperty->GetPropertyValue_InContainer(ImgMediaSettings);
		const FString SavedDefaultProxy = DefaultProxyProperty->GetPropertyValue_InContainer(ImgMediaSettings);
		ON_SCOPE_EXIT
		{
			UseDefaultProxyProperty->SetPropertyValue_InContainer(ImgMediaSettings, bSavedUseDefaultProxy);
			DefaultProxyProperty->SetPropertyValue_InContainer(ImgMediaSettings, SavedDefaultProxy);
		};
		UseDefaultProxyProperty->SetPropertyValue_InContainer(ImgMediaSettings, true);
		DefaultProxyProperty->SetPropertyValue_InContainer(ImgMediaSettings, TEXT("proxy"));
		FTmvMediaTranscodeListItem ProxyJob;
		SetupMediaSourceJob(ProxyJob, *MediaSource, EMediaSourceTranscodeOutput::Exr);
		TestTrue(TEXT("A sequence played through the project's default proxy is read through a media player"), ProxyJob.Settings.bUseMediaPlayer);
	}
	TestEqual(TEXT("Image sequence to TMV: base name"), FolderTmvJob.Settings.OutputBaseName, FString(TEXT("Shot010")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
