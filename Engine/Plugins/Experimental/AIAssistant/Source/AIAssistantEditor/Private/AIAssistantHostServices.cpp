// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantHostServices.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "ContentBrowserDataDragDropOp.h"
#include "ContentBrowserItem.h"
#include "CoreGlobals.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "EditorScriptingHelpers.h"
#include "Engine/World.h"
#include "EditorShowObject.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "IContentBrowserSingleton.h"
#include "ImageUtils.h"
#include "IModelContextProtocolModule.h"
#include "Misc/Base64.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/Paths.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolServer.h"
#include "ObjectTools.h"
#include "PlatformHttp.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/SoftObjectPath.h"

#include "AIAssistantAgentUndoStagingBackend.h"
#include "AIAssistantEditorHostSignIn.h"
#include "AIAssistantExternalAgent.h"
#include "AIAssistantLog.h"
#include "AIAssistantSandboxManager.h"
#include "AIAssistantToolset.h"

namespace UE::AIAssistant
{
	namespace
	{
		TOptional<TArray<FAssistantAssetRef>> GetDroppedAssets(const FDragDropEvent& DragDropEvent)
		{
			TArray<FAssetData> AssetData;
			if (TSharedPtr<FContentBrowserDataDragDropOp> ContentOperation = DragDropEvent.GetOperationAs<FContentBrowserDataDragDropOp>())
			{
				for (const FContentBrowserItem& Item : ContentOperation->GetDraggedFiles())
				{
					FAssetData Data;
					if (Item.Legacy_TryGetAssetData(Data))
					{
						AssetData.Add(MoveTemp(Data));
					}
				}
			}
			else if (TSharedPtr<FAssetDragDropOp> AssetOperation = DragDropEvent.GetOperationAs<FAssetDragDropOp>())
			{
				AssetData = AssetOperation->GetAssets();
			}
			else
			{
				return TOptional<TArray<FAssistantAssetRef>>();
			}

			TArray<FAssistantAssetRef> Assets;
			Assets.Reserve(AssetData.Num());
			for (const FAssetData& Data : AssetData)
			{
				FAssistantAssetRef& Asset = Assets.AddDefaulted_GetRef();
				Asset.Name = Data.AssetName.ToString();
				Asset.Path = Data.GetSoftObjectPath().ToString();
				Asset.AssetType = Data.AssetClassPath.GetAssetName().ToString();
			}
			return Assets;
		}

		void ShowObjectPath(const FSoftObjectPath& ObjectPath)
		{
			FString FailureReason;
			if (!UE::Editor::ShowObject(ObjectPath, &FailureReason))
			{
				UE_LOGF(LogAIAssistant, Warning, "%ls", *FailureReason);
			}
		}

		void RevealAsset(const FString& AssetPath)
		{
			// Agents emit short package paths and full object paths, optionally with a subobject such as a Blueprint
			// graph or node. They percent-encode spaces in names, which a markdown link cannot contain.
			FString FailureReason;
			const FSoftObjectPath ObjectPath(EditorScriptingHelpers::ConvertAnyPathToSubObjectPath(AssetPath, FailureReason));
			if (ObjectPath.IsNull())
			{
				UE_LOGF(LogAIAssistant, Warning, "Can't reveal asset: %ls", *FailureReason);
				return;
			}
			// Only the subobject is decoded, after the conversion, which rejects a path that contains a space.
			ShowObjectPath(FSoftObjectPath(ObjectPath.GetAssetPath(), FPlatformHttp::UrlDecode(ObjectPath.GetSubPathString())));
		}

		void RevealFolder(const FString& FolderPath)
		{
			FString Path = FolderPath;
			Path.RemoveFromEnd(TEXT("/"));
			// Asset registry paths already have names. FNAME_Find avoids adding names for unknown paths from the page
			// and returns None for an overlong path, where FNAME_Add asserts.
			const FName PathName(*Path, FNAME_Find);
			if (PathName.IsNone() || !IAssetRegistry::GetChecked().PathExists(PathName))
			{
				UE_LOGF(LogAIAssistant, Warning, "Content Browser folder not found: %ls", *FolderPath);
				return;
			}
			IContentBrowserSingleton::Get().SyncBrowserToFolders({ Path });
		}

		void RevealFile(const FString& FilePath)
		{
			// Page scripts can call this directly, so validate paths here. Saved can be redirected outside ProjectDir.
			if (FPaths::IsRelative(FilePath))
			{
				UE_LOGF(LogAIAssistant, Warning, "Can't show a relative path: %ls", *FilePath);
				return;
			}
			FString Path = FPaths::ConvertRelativePathToFull(FilePath);
			if (!FPaths::IsUnderDirectory(Path, FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()))
				&& !FPaths::IsUnderDirectory(Path, FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir())))
			{
				UE_LOGF(LogAIAssistant, Warning, "Can't show a path outside the project or Saved directory: %ls", *Path);
				return;
			}
			IFileManager& FileManager = IFileManager::Get();
			const bool bIsFile = FileManager.FileExists(*Path);
			if (!bIsFile && !FileManager.DirectoryExists(*Path))
			{
				UE_LOGF(LogAIAssistant, Warning, "File not found: %ls", *Path);
				return;
			}
			// On Windows, ExploreFolder passes files in an unquoted "/select," argument. For paths containing commas,
			// open the containing directory to avoid Explorer interpreting part of the path as another argument.
			if (bIsFile && Path.Contains(TEXT(",")))
			{
				Path = FPaths::GetPath(Path);
			}
			FPaths::MakePlatformFilename(Path);
			FPlatformProcess::ExploreFolder(*Path);
		}

		// The asset's thumbnail as a PNG data URL, or empty when it has none. A loaded asset uses its in-memory thumbnail, as
		// the Content Browser shows, which can be newer than the saved one and is the only one an unsaved asset has; otherwise
		// it is read from the package file. Neither loads the asset.
		FString GetThumbnailDataUrl(const FAssetData& Data)
		{
			const FObjectThumbnail* Thumbnail = nullptr;
			if (UObject* LoadedAsset = Data.FastGetAsset(false))
			{
				Thumbnail = ThumbnailTools::GetThumbnailForObject(LoadedAsset);
			}
			const FName FullName(*Data.GetFullName());
			FThumbnailMap Thumbnails;
			if ((!Thumbnail || Thumbnail->IsEmpty()) && ThumbnailTools::ConditionallyLoadThumbnailsForObjects({ FullName }, Thumbnails))
			{
				Thumbnail = Thumbnails.Find(FullName);
			}
			if (!Thumbnail || Thumbnail->IsEmpty())
			{
				return FString();
			}
			// The image data is BGRA, which is FColor's layout. Some thumbnails leave alpha at zero, which a PNG would
			// show as fully transparent.
			const TArray<uint8>& ImageData = Thumbnail->GetUncompressedImageData();
			TArray<FColor> Pixels;
			Pixels.SetNumUninitialized(ImageData.Num() / sizeof(FColor));
			FMemory::Memcpy(Pixels.GetData(), ImageData.GetData(), Pixels.Num() * sizeof(FColor));
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
			TArray64<uint8> Png;
			FImageUtils::PNGCompressImageArray(Thumbnail->GetImageWidth(), Thumbnail->GetImageHeight(), Pixels, Png);
			if (Png.IsEmpty())
			{
				return FString();
			}
			return TEXT("data:image/png;base64,") + FBase64::Encode(Png.GetData(), static_cast<uint32>(Png.Num()));
		}

		TOptional<FAssistantAssetInfo> GetAssetInfo(const FString& AssetPath)
		{
			// Accepts the same paths as RevealAsset. A subobject reports its asset's details.
			FString FailureReason;
			const FSoftObjectPath ObjectPath(EditorScriptingHelpers::ConvertAnyPathToSubObjectPath(AssetPath, FailureReason));
			if (ObjectPath.IsNull())
			{
				return {};
			}
			IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
			const FAssetData Data = AssetRegistry.GetAssetByObjectPath(
				AssetRegistry.GetRedirectedObjectPath(ObjectPath).GetWithoutSubPath());
			if (!Data.IsValid())
			{
				return {};
			}
			FAssistantAssetInfo Info;
			Info.FullPath = AssetPath;
			Info.AssetType = Data.AssetClassPath.GetAssetName().ToString();
			Info.Thumbnail = GetThumbnailDataUrl(Data);
			return Info;
		}
	}

	FWebHostServices CreateEditorWebApplicationHostServices()
	{
		FWebHostServices HostServices;
		HostServices.GetDefaultToolAccessPreference = []() { return GetDefault<UAIAssistantContextUser>()->DefaultToolAccessPreference; };
		HostServices.CreateStagingBackend = [](const FString& DevOptionsRawJson) -> TSharedPtr<IAgentStagingBackend>
		{
			bool bEnableSandbox = false;
			bool bEnableAgentUndoQueue = false;
			TSharedPtr<FJsonObject> DevOptions;
			const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(DevOptionsRawJson);
			if (FJsonSerializer::Deserialize(Reader, DevOptions) && DevOptions.IsValid())
			{
				DevOptions->TryGetBoolField(TEXT("EnableSandbox"), bEnableSandbox);
				DevOptions->TryGetBoolField(TEXT("EnableAgentUndoQueue"), bEnableAgentUndoQueue);
			}

			TSharedPtr<IAgentStagingBackend> StagingBackend;
			if (bEnableSandbox)
			{
				StagingBackend = MakeShared<FAgentSandboxManager>();
			}
			if (bEnableAgentUndoQueue)
			{
				StagingBackend = MakeShared<FAgentUndoStagingBackend>(StagingBackend);
			}
			return StagingBackend;
		};
		HostServices.PrepareSuccessfulToolCompletion = []()
		{
			// Suppress the checkout/save-conflict dialogs SaveDirtyPackages can otherwise show;
			// bPromptUserToSave=false only skips the "which packages to save" prompt, not those.
			TGuardValue<bool> SuppressModalDialogs(GIsRunningUnattendedScript, true);
			const bool bSaved = FEditorFileUtils::SaveDirtyPackages(false, true, true);
			if (!bSaved)
			{
				UE_LOGF(LogAIAssistant, Warning, "SaveDirtyPackages returned false before staging attribution; some changes may not be attributed to this tool call");
			}
		};
		HostServices.GetDroppedAssets = GetDroppedAssets;
		HostServices.RevealAsset = RevealAsset;
		HostServices.HostSignIn = MakeShared<FEditorHostSignIn>();
		HostServices.FindEditorMcpServers = FindEditorMcpServersRawJson;
		HostServices.RevealFolder = RevealFolder;
		HostServices.RevealFile = RevealFile;
		HostServices.GetAssetInfo = GetAssetInfo;

		HostServices.GetAvailableAgents = [](const TOptional<FExternalAgentLaunch>& RunningAgent) -> FAvailableAgents
		{
			return GetAvailableAgents(RunningAgent);
		};
		// The page can only ask: an external agent starts once the user confirms it in the editor.
		HostServices.SelectAgent = [](const FString& AgentId)
		{
			RequestAgentSelection(AgentId);
		};
		return HostServices;
	}

	TOptional<FString> FindEditorMcpServersRawJson()
	{
		IModelContextProtocolModule* const Module = IModelContextProtocolModule::Get();
		if (Module == nullptr)
		{
			return {};
		}
		// While this editor's server is not running, another editor can listen on the configured
		// port, and an agent given that port would read and change the other editor's project.
		const FModelContextProtocolServer* const Server = Module->GetServer();
		const FString Url = Server != nullptr ? Server->GetUrl() : FString();
		if (Url.IsEmpty())
		{
			return {};
		}

		FString RawJson;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&RawJson);
		Writer->WriteArrayStart();
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("name"), UE::ModelContextProtocol::DefaultServerName);
		Writer->WriteValue(TEXT("type"), TEXT("http"));
		Writer->WriteValue(TEXT("url"), Url);
		// ACP requires the headers array for an HTTP server, including when the array is empty.
		Writer->WriteArrayStart(TEXT("headers"));
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		Writer->WriteArrayEnd();
		Writer->Close();
		return RawJson;
	}
}
