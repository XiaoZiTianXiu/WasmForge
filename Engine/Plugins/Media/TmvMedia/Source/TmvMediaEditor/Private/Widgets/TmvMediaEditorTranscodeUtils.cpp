// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvMediaEditorTranscodeUtils.h"

#include "Algo/AnyOf.h"
#include "BaseMediaSourceColorSettings.h"
#include "Encoder/ITmvMediaEncoderFactory.h"
#include "Encoder/ITmvMediaMuxerFactory.h"
#include "HAL/FileManager.h"
#include "IStructureDetailsView.h"
#include "ITmvMediaModule.h"
#include "MediaSource.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "TmvMediaEditorLog.h"
#include "TmvMediaTranscodeTaskMakeMediaSource.h"
#include "Transcoder/TmvMediaTranscodeJobBuilder.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "Utils/TmvMediaPathUtils.h"
#include "UObject/UObjectIterator.h"

namespace UE::TmvMediaEditor::Transcode
{
	TArray<const UScriptStruct*> GetAllDerivedStruct(const UScriptStruct* InBaseStruct)
	{
		TArray<const UScriptStruct*> OutStructs;

		if (InBaseStruct == nullptr)
		{
			return OutStructs;
		}

		OutStructs.Reserve(2);

		for (const UScriptStruct* CurrentStruct : TObjectRange<UScriptStruct>())
		{
			if (CurrentStruct != InBaseStruct && CurrentStruct->IsChildOf(InBaseStruct))
			{
				OutStructs.Add(CurrentStruct);
			}
		}
		return OutStructs;
	}

	TSharedPtr<IStructureDetailsView> CreateStructureDetailView(const TSharedPtr<IStructureDataProvider>& InStructProvider, FNotifyHook* InNotifyHook)
	{
		FStructureDetailsViewArgs StructureViewArgs;
		StructureViewArgs.bShowObjects = true;
		StructureViewArgs.bShowAssets = true;
		StructureViewArgs.bShowClasses = true;
		StructureViewArgs.bShowInterfaces = true;

		FDetailsViewArgs ViewArgs;
		ViewArgs.bAllowSearch = false;
		ViewArgs.bHideSelectionTip = false;
		ViewArgs.bShowObjectLabel = false;
		ViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		ViewArgs.NotifyHook = InNotifyHook;

		FPropertyEditorModule& PropertyEditor = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		return PropertyEditor.CreateStructureProviderDetailView(ViewArgs, StructureViewArgs, InStructProvider);
	}

	UTmvMediaTranscodeJob* MakeJob(const FTmvMediaTranscodeListItem* InJobItem, FTmvMediaMessageContext* OutMessageContext)
	{
		// Editor-only extension tasks get attached via the post-build hook.
		return FTmvMediaTranscodeJobBuilder(*InJobItem)
			.OnPostBuild(FOnTranscodeJobBuilt::CreateStatic(&UE::TmvMediaEditor::TranscodeTask::AddMakeOrUpdateMediaSourceTask))
			.Build(OutMessageContext);
	}

	namespace Private
	{
		/** Names of the encoder factories registered by the OpenExrWrapper and ApvMedia modules. */
		static const FLazyName OpenExrEncoderName(TEXT("OpenExr"));
		static const FLazyName OpenApvEncoderName(TEXT("OpenApv"));

		/** True if the folder holds image sequence frames, which can be decoded without a media player. */
		bool IsImageFileFolder(const FString& InFolder)
		{
			TArray<FString> FoundFiles;
			IFileManager::Get().FindFiles(FoundFiles, *InFolder, TEXT("*"));
			return Algo::AnyOf(FoundFiles, [](const FString& InFileName) { return !InFileName.StartsWith(TEXT(".")) && UE::TmvMedia::PathUtils::IsImageSequenceFrameFile(InFileName); });
		}

		/** Value of a string property of the object, empty if it has no such property. */
		FString GetStringProperty(const UObject& InObject, const TCHAR* InPropertyName)
		{
			const FStrProperty* Property = FindFProperty<FStrProperty>(InObject.GetClass(), InPropertyName);
			return Property ? Property->GetPropertyValue_InContainer(&InObject) : FString();
		}

		/**
		 * The proxy subfolder the image media player plays instead of the sequence folder, empty if none: the source's
		 * proxy override, else the project's default proxy (Img Media settings), when that subfolder exists.
		 */
		FString GetEffectiveProxyFolder(const UMediaSource& InMediaSource, const FString& InSequenceFolder)
		{
			FString Proxy = GetStringProperty(InMediaSource, TEXT("ProxyOverride"));
			if (Proxy.IsEmpty())
			{
				const UClass* SettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/ImgMediaFactory.ImgMediaSettings"));
				const UObject* Settings = SettingsClass ? SettingsClass->GetDefaultObject() : nullptr;
				const FBoolProperty* UseDefaultProxyProperty = Settings ? FindFProperty<FBoolProperty>(SettingsClass, TEXT("UseDefaultProxy")) : nullptr;
				if (UseDefaultProxyProperty && UseDefaultProxyProperty->GetPropertyValue_InContainer(Settings))
				{
					Proxy = GetStringProperty(*Settings, TEXT("DefaultProxy"));
				}
			}
			const FString ProxyFolder = FPaths::Combine(InSequenceFolder, Proxy);
			return !Proxy.IsEmpty() && FPaths::DirectoryExists(ProxyFolder) ? ProxyFolder : FString();
		}

		/**
		 * True if the media source has settings the direct read of InSequenceFolder can't apply: an EXR layer, a proxy,
		 * or a source color override.
		 */
		bool HasMediaPlayerOnlySettings(const UMediaSource& InMediaSource, const FString& InSequenceFolder)
		{
			if (!GetStringProperty(InMediaSource, TEXT("LayerName")).IsEmpty() || !GetEffectiveProxyFolder(InMediaSource, InSequenceFolder).IsEmpty())
			{
				return true;
			}

			const UClass* SourceClass = InMediaSource.GetClass();
			const FStructProperty* ColorProperty = FindFProperty<FStructProperty>(SourceClass, TEXT("SourceColorSettings"));
			if (ColorProperty && ColorProperty->Struct == FMediaSourceColorSettings::StaticStruct())
			{
				const FMediaSourceColorSettings* ColorSettings = ColorProperty->ContainerPtrToValuePtr<FMediaSourceColorSettings>(&InMediaSource);
				return ColorSettings->EncodingOverride != EMediaSourceEncoding::MSE_None || ColorSettings->ColorSpaceOverride != ETextureColorSpace::TCS_None;
			}
			return false;
		}

		/** File extension written by the named muxer. */
		FString GetMuxerFileExtension(FName InMuxerName)
		{
			TArray<TWeakPtr<ITmvMediaMuxerFactory, ESPMode::ThreadSafe>> MuxerFactories;
			if (const ITmvMediaModule* TmvMediaModule = ITmvMediaModule::Get())
			{
				TmvMediaModule->GetMuxerFactories(MuxerFactories);
			}
			for (const TWeakPtr<ITmvMediaMuxerFactory, ESPMode::ThreadSafe>& FactoryWeak : MuxerFactories)
			{
				const TSharedPtr<ITmvMediaMuxerFactory, ESPMode::ThreadSafe> MuxerFactory = FactoryWeak.Pin();
				if (MuxerFactory && MuxerFactory->GetName() == InMuxerName)
				{
					return MuxerFactory->GetFileExtension();
				}
			}
			return TEXT("tmv");
		}
	}

	void SetupMediaSourceJob(FTmvMediaTranscodeListItem& InOutJob, const UMediaSource& InMediaSource, EMediaSourceTranscodeOutput InOutput, const UTmvMediaTranscodeList* InJobList)
	{
		const bool bIsExr = InOutput == EMediaSourceTranscodeOutput::Exr;
		const FString AssetName = InMediaSource.GetName();

		InOutJob.Name = AssetName + (bIsExr ? TEXT("_EXR") : TEXT("_TMV"));
		InOutJob.Settings.InputSource = ETmvMediaTranscodeInputSource::MediaSource;
		InOutJob.Settings.InputMediaSource = const_cast<UMediaSource*>(&InMediaSource);
		InOutJob.Settings.OutputFormat = bIsExr ? ETmvMediaTranscodeOutputFormat::FileSequence : ETmvMediaTranscodeOutputFormat::Container;

		const FName EncoderName = bIsExr ? Private::OpenExrEncoderName : Private::OpenApvEncoderName;
		const ITmvMediaModule* TmvMediaModule = ITmvMediaModule::Get();
		if (const TSharedPtr<ITmvMediaEncoderFactory, ESPMode::ThreadSafe> EncoderFactory = TmvMediaModule ? TmvMediaModule->FindEncoderFactory(EncoderName) : nullptr)
		{
			EncoderFactory->GetEncoderOptions(InOutJob.EncoderOptions);
		}
		else
		{
			UE_LOGF(LogTmvMediaEditor, Warning, "Encoder \"%ls\" is not available, job \"%ls\" keeps its encoder.", *EncoderName.ToString(), *InOutJob.Name);
		}

		// The output goes next to the media, named after it: a sibling folder for an EXR sequence, a sibling file for a
		// TMV file. An image sequence is a folder of image files (or one of its files). It is read without a media player
		// for EXR output; TMV output is timed, and the media player plays the sequence at its frame rate.
		FString MediaPath = UE::TmvMedia::PathUtils::GetMediaSourceMediaFullPath(&InMediaSource);
		FPaths::NormalizeDirectoryName(MediaPath);
		if (!FPaths::DirectoryExists(MediaPath) && UE::TmvMedia::PathUtils::IsImageSequenceFrameFile(MediaPath))
		{
			MediaPath = FPaths::GetPath(MediaPath);
		}
		const bool bIsImageSequence = FPaths::DirectoryExists(MediaPath) && Private::IsImageFileFolder(MediaPath);
		InOutJob.Settings.bUseMediaPlayer = !(bIsImageSequence && bIsExr && !Private::HasMediaPlayerOnlySettings(InMediaSource, MediaPath));

		if (MediaPath.IsEmpty())
		{
			InOutJob.Settings.OutputBaseName = bIsExr ? AssetName + TEXT(".{frame_number}") : AssetName;
			return;
		}

		// Never point a new job at existing files (the source, other media) or at another job's output: take the first free
		// name, adding _2, _3...
		TArray<FString> OtherJobOutputs;
		for (int32 ItemIndex = 0; InJobList && ItemIndex < InJobList->GetNumItems(); ++ItemIndex)
		{
			const FTmvMediaTranscodeListItem& OtherJob = InJobList->GetItem(ItemIndex);
			const FString OtherOutputPath = OtherJob.Settings.GetAbsoluteOutputPath();
			if (&OtherJob == &InOutJob || OtherOutputPath.IsEmpty())
			{
				continue;
			}
			OtherJobOutputs.Add(OtherJob.Settings.OutputFormat == ETmvMediaTranscodeOutputFormat::FileSequence
				? OtherOutputPath
				: FPaths::Combine(OtherOutputPath, (OtherJob.Settings.OutputBaseName.IsEmpty() ? OtherJob.Name : OtherJob.Settings.OutputBaseName)
					+ TEXT(".") + Private::GetMuxerFileExtension(OtherJob.Settings.Muxer.Name)));
		}
		auto IsTaken = [&OtherJobOutputs](const FString& InPath)
		{
			return IFileManager::Get().FileExists(*InPath) || IFileManager::Get().DirectoryExists(*InPath)
				|| Algo::AnyOf(OtherJobOutputs, [&InPath](const FString& InOtherOutput) { return FPaths::IsSamePath(InOtherOutput, InPath); });
		};
		const FString MediaFolder = FPaths::GetPath(MediaPath);
		const FString MediaName = FPaths::DirectoryExists(MediaPath) ? FPaths::GetCleanFilename(MediaPath) : FPaths::GetBaseFilename(MediaPath);
		auto MakeFreeName = [](const FString& InName, TFunctionRef<bool(const FString&)> InIsTaken)
		{
			FString FreeName = InName;
			for (int32 Suffix = 2; InIsTaken(FreeName); ++Suffix)
			{
				FreeName = FString::Printf(TEXT("%s_%d"), *InName, Suffix);
			}
			return FreeName;
		};
		if (bIsExr)
		{
			const FString OutputFolderName = MakeFreeName(MediaName + TEXT("_EXR"), [&MediaFolder, &IsTaken](const FString& InName)
			{
				return IsTaken(FPaths::Combine(MediaFolder, InName));
			});
			InOutJob.Settings.OutputPath.Path = UE::TmvMedia::PathUtils::GetSanitizedPath(FPaths::Combine(MediaFolder, OutputFolderName));
			InOutJob.Settings.OutputBaseName = MediaName + TEXT(".{frame_number}");
		}
		else
		{
			const FString Extension = Private::GetMuxerFileExtension(InOutJob.Settings.Muxer.Name);
			InOutJob.Settings.OutputPath.Path = UE::TmvMedia::PathUtils::GetSanitizedPath(MediaFolder);
			InOutJob.Settings.OutputBaseName = MakeFreeName(MediaName, [&MediaFolder, &MediaPath, &Extension, &IsTaken](const FString& InName)
			{
				const FString OutputFile = FPaths::Combine(MediaFolder, InName + TEXT(".") + Extension);
				return FPaths::IsSamePath(OutputFile, MediaPath) || IsTaken(OutputFile);
			});
		}
	}

	FOnNewJobRequested& OnNewJobRequested()
	{
		static FOnNewJobRequested Delegate;
		return Delegate;
	}
}
