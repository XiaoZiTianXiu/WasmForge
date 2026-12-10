// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantHostServices.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "IModelContextProtocolModule.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"
#include "ObjectTools.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

#include "AIAssistantStagingBackend.h"
#include "AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AIAssistantHostServicesTest
{
	// Return the only server in an ACP server array, or null for any other shape.
	TSharedPtr<FJsonObject> ParseOnlyMcpServer(const TOptional<FString>& RawJson)
	{
		TArray<TSharedPtr<FJsonValue>> Servers;
		const TSharedPtr<FJsonObject>* Server = nullptr;
		if (!RawJson.IsSet()
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(RawJson.GetValue()), Servers)
			|| Servers.Num() != 1
			|| !Servers[0]->TryGetObject(Server))
		{
			return nullptr;
		}
		return *Server;
	}

	// Stop the MCP server for a test and let the test change its settings, then put both back.
	class FScopedMcpServerState
	{
	public:
		explicit FScopedMcpServerState(IModelContextProtocolModule& InModule) :
			Module(InModule),
			Settings(*GetMutableDefault<UModelContextProtocolSettings>()),
			OriginalPort(Settings.ServerPortNumber),
			OriginalUrlPath(Settings.ServerUrlPath)
		{
			if (const FModelContextProtocolServer* Server = Module.GetServer(); Server != nullptr && Server->IsRunning())
			{
				RunningPort = Server->GetPort();
				RunningUrlPath = Server->GetUrlPath();
			}
			Module.StopServer();
		}

		~FScopedMcpServerState()
		{
			Module.StopServer();
			Settings.ServerPortNumber = OriginalPort;
			Settings.ServerUrlPath = OriginalUrlPath;
			if (RunningPort.IsSet())
			{
				Module.StartServer(RunningPort.GetValue(), RunningUrlPath);
			}
		}

		IModelContextProtocolModule& Module;
		UModelContextProtocolSettings& Settings;

	private:
		uint32 OriginalPort;
		FString OriginalUrlPath;
		TOptional<uint32> RunningPort;
		FString RunningUrlPath;
	};
}

BEGIN_DEFINE_SPEC(FAIAssistantHostServicesTest, "AIAssistant.Assistant.HostServices", AIAssistantTest::Flags)
END_DEFINE_SPEC(FAIAssistantHostServicesTest)

void FAIAssistantHostServicesTest::Define()
{
	using namespace UE::AIAssistant;

	It(TEXT("does not create a staging backend without a staging option"), [this]
	{
		FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
		TestFalse(TEXT("StagingBackendAbsent"), HostServices.CreateStagingBackend(FString()).IsValid());
	});

	It(TEXT("creates the sandbox backend"), [this]
	{
		FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
		TSharedPtr<IAgentStagingBackend> Backend = HostServices.CreateStagingBackend(TEXT(R"json({"EnableSandbox": true})json"));
		if (TestTrue(TEXT("StagingBackendCreated"), Backend.IsValid()))
		{
			TestEqual(TEXT("BackendName"), Backend->GetBackendName(), FName(TEXT("Sandbox")));
		}
	});

	It(TEXT("creates the agent undo backend"), [this]
	{
		FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
		TSharedPtr<IAgentStagingBackend> Backend = HostServices.CreateStagingBackend(TEXT(R"json({"EnableAgentUndoQueue": true})json"));
		if (TestTrue(TEXT("StagingBackendCreated"), Backend.IsValid()))
		{
			TestEqual(TEXT("BackendName"), Backend->GetBackendName(), FName(TEXT("AgentUndo")));
		}
	});

	It(TEXT("wraps the sandbox backend with the agent undo backend"), [this]
	{
		FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
		TSharedPtr<IAgentStagingBackend> Backend = HostServices.CreateStagingBackend(TEXT(R"json({"EnableSandbox": true, "EnableAgentUndoQueue": true})json"));
		if (TestTrue(TEXT("StagingBackendCreated"), Backend.IsValid()))
		{
			TestEqual(TEXT("BackendName"), Backend->GetBackendName(), FName(TEXT("AgentUndo")));
		}
	});

	Describe(TEXT("RevealAsset"), [this]
	{
		It(TEXT("rejects a link that is not an asset path"), [this]
		{
			AddExpectedMessagePlain(TEXT("Can't reveal asset"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealAsset(TEXT("/Game/AIAssistantTests/Missing."));
		});

		It(TEXT("resolves a short package path to the asset's object path"), [this]
		{
			AddExpectedMessagePlain(TEXT("Asset not found at path: /Game/AIAssistantTests/Missing.Missing"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealAsset(TEXT("/Game/AIAssistantTests/Missing"));
		});

		It(TEXT("keeps a graph and node in the path"), [this]
		{
			AddExpectedMessagePlain(TEXT("Asset not found at path: /Game/AIAssistantTests/Missing.Missing:EventGraph.K2Node_Event_0"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealAsset(TEXT("/Game/AIAssistantTests/Missing.Missing:EventGraph.K2Node_Event_0"));
		});

		It(TEXT("decodes percent-encoded names"), [this]
		{
			AddExpectedMessagePlain(TEXT("Asset not found at path: /Game/AIAssistantTests/Missing.Missing:Handle Damage"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealAsset(TEXT("/Game/AIAssistantTests/Missing.Missing:Handle%20Damage"));
		});

		It(TEXT("does not load a map for a link inside its level"), [this]
		{
			const FSoftObjectPath MapPath(TEXT("/Engine/Maps/Templates/Template_Default.Template_Default"));
			if (!TestNotNull(TEXT("Editor"), GEditor)
				|| !TestTrue(TEXT("MapInRegistry"), IAssetRegistry::GetChecked().GetAssetByObjectPath(MapPath).IsValid()))
			{
				return;
			}
			const UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
			CreateEditorWebApplicationHostServices().RevealAsset(TEXT("/Engine/Maps/Templates/Template_Default.Template_Default:PersistentLevel.SomeActor"));
			TestTrue(TEXT("EditorWorldUnchanged"), GEditor->GetEditorWorldContext().World() == EditorWorld);
		});
	});

	It(TEXT("follows the editor's account sign-in"), [this]
	{
		FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
		TestTrue(TEXT("HostSignIn"), HostServices.HostSignIn.IsValid());
	});

	Describe(TEXT("FindEditorMcpServers"), [this]
	{
		using namespace AIAssistantHostServicesTest;

		It(TEXT("gives no server while the MCP server is stopped"), [this]
		{
			IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
			if (!TestNotNull(TEXT("McpModule"), Module))
			{
				return;
			}
			FScopedMcpServerState State(*Module);

			const FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
			if (TestTrue(TEXT("HasFinder"), static_cast<bool>(HostServices.FindEditorMcpServers)))
			{
				TestFalse(TEXT("HasServers"), HostServices.FindEditorMcpServers().IsSet());
			}
		});

		It(TEXT("gives no server when the MCP server's listener could not start"), [this]
		{
			IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
			if (!TestNotNull(TEXT("McpModule"), Module))
			{
				return;
			}
			FScopedMcpServerState State(*Module);
			// An in-process bind conflict shares the listener, so a port out of range stands in for a
			// port another editor holds. Either port leaves a server object that is not running.
			AddExpectedError(TEXT("Invalid HTTP listener port"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("MCP server listener could not start on port"), EAutomationExpectedErrorFlags::Contains, 1);
			Module->StartServer(TNumericLimits<uint16>::Max() + 1, TEXT("/mcp"));
			const FModelContextProtocolServer* FailedServer = Module->GetServer();
			if (!TestTrue(TEXT("ServerNotRunning"), FailedServer != nullptr && !FailedServer->IsRunning()))
			{
				return;
			}

			TestFalse(TEXT("HasServers"), FindEditorMcpServersRawJson().IsSet());
		});

		It(TEXT("describes where the running MCP server listens, over the configured endpoint"), [this]
		{
			IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
			if (!TestNotNull(TEXT("McpModule"), Module))
			{
				return;
			}
			FScopedMcpServerState State(*Module);
			State.Settings.ServerPortNumber = 30011;
			State.Settings.ServerUrlPath = TEXT("/configured-mcp");
			Module->StartServer(30012, TEXT("/running-mcp"));
			const FModelContextProtocolServer* RunningServer = Module->GetServer();
			if (!TestTrue(TEXT("ServerRunning"), RunningServer != nullptr && RunningServer->IsRunning()))
			{
				return;
			}

			const TSharedPtr<FJsonObject> Server = ParseOnlyMcpServer(FindEditorMcpServersRawJson());
			if (!TestTrue(TEXT("OneServer"), Server.IsValid()))
			{
				return;
			}
			TestEqual(TEXT("Name"), Server->GetStringField(TEXT("name")), FString(TEXT("unreal-mcp")));
			TestEqual(TEXT("Type"), Server->GetStringField(TEXT("type")), FString(TEXT("http")));
			TestEqual(TEXT("Url"), Server->GetStringField(TEXT("url")), FString(TEXT("http://127.0.0.1:30012/running-mcp")));
			const TArray<TSharedPtr<FJsonValue>>* Headers = nullptr;
			if (TestTrue(TEXT("HasHeaders"), Server->TryGetArrayField(TEXT("headers"), Headers)))
			{
				TestEqual(TEXT("NumHeaders"), Headers->Num(), 0);
			}
		});
	});

	Describe(TEXT("RevealFolder"), [this]
	{
		It(TEXT("rejects a folder that is not in the Content Browser"), [this]
		{
			AddExpectedMessagePlain(TEXT("Content Browser folder not found: /Game/AIAssistantTests/MissingFolder"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealFolder(TEXT("/Game/AIAssistantTests/MissingFolder"));
		});

		It(TEXT("rejects a path that exceeds the FName length limit"), [this]
		{
			AddExpectedMessagePlain(TEXT("Content Browser folder not found"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealFolder(TEXT("/Game/") + FString::ChrN(NAME_SIZE, TEXT('a')));
		});
	});

	Describe(TEXT("RevealFile"), [this]
	{
		It(TEXT("rejects a relative path"), [this]
		{
			AddExpectedMessagePlain(TEXT("Can't show a relative path"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealFile(TEXT("Saved/AIAssistantTests/Missing.txt"));
		});

		It(TEXT("rejects a path that leaves the project directory through a parent reference"), [this]
		{
			AddExpectedMessagePlain(TEXT("Can't show a path outside the project or Saved directory"), ELogVerbosity::Warning);
			const FString ProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			CreateEditorWebApplicationHostServices().RevealFile(ProjectDir / TEXT("../Outside.txt"));
		});

		It(TEXT("rejects a network share path"), [this]
		{
			AddExpectedMessagePlain(TEXT("Can't show a path outside the project or Saved directory"), ELogVerbosity::Warning);
			CreateEditorWebApplicationHostServices().RevealFile(TEXT("//server/share/Outside.txt"));
		});

		It(TEXT("rejects a missing file inside the Saved directory"), [this]
		{
			AddExpectedMessagePlain(TEXT("File not found"), ELogVerbosity::Warning);
			const FString SavedDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
			CreateEditorWebApplicationHostServices().RevealFile(SavedDir / TEXT("AIAssistantTests/Missing.txt"));
		});
	});

	Describe(TEXT("GetAssetInfo"), [this]
	{
		It(TEXT("reports nothing for a path that names no asset"), [this]
		{
			FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
			TestFalse(TEXT("MissingAssetInfo"), HostServices.GetAssetInfo(TEXT("/Game/AIAssistantTests/MissingAsset")).IsSet());
		});

		It(TEXT("reports nothing for a path that is not an asset path"), [this]
		{
			FWebHostServices HostServices = CreateEditorWebApplicationHostServices();
			TestFalse(TEXT("InvalidPathAssetInfo"), HostServices.GetAssetInfo(TEXT("not a path")).IsSet());
		});

		It(TEXT("reports an asset's type and its package thumbnail as an opaque PNG"), [this]
		{
			UObject* Asset = FSoftObjectPath(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")).TryLoad();
			if (!TestNotNull(TEXT("Asset"), Asset))
			{
				return;
			}
			UPackage* Package = Asset->GetPackage();
			const FString FullName = Asset->GetFullName();
			TOptional<FObjectThumbnail> PreviousThumbnail;
			if (const FObjectThumbnail* CachedThumbnail = ThumbnailTools::GetThumbnailForObject(Asset))
			{
				PreviousThumbnail = *CachedThumbnail;
			}
			ON_SCOPE_EXIT
			{
				if (PreviousThumbnail.IsSet())
				{
					ThumbnailTools::CacheThumbnail(FullName, &PreviousThumbnail.GetValue(), Package);
				}
				else
				{
					Package->AccessThumbnailMap().Remove(FName(*UClass::ConvertFullNameToShortTypeFullName(FullName)));
				}
			};

			// Two BGRA pixels with alpha left at zero, as some thumbnail renderers leave it.
			FObjectThumbnail Thumbnail;
			Thumbnail.SetImageSize(2, 1);
			Thumbnail.AccessImageData() = { 10, 20, 30, 0, 40, 50, 60, 0 };
			ThumbnailTools::CacheThumbnail(FullName, &Thumbnail, Package);

			const TOptional<FAssistantAssetInfo> Info = CreateEditorWebApplicationHostServices().GetAssetInfo(TEXT("/Engine/EngineMaterials/DefaultMaterial"));
			if (!TestTrue(TEXT("AssetInfo"), Info.IsSet()))
			{
				return;
			}
			TestEqual(TEXT("FullPath"), Info->FullPath, FString(TEXT("/Engine/EngineMaterials/DefaultMaterial")));
			TestEqual(TEXT("AssetType"), Info->AssetType, FString(TEXT("Material")));
			const FString DataUrlPrefix = TEXT("data:image/png;base64,");
			if (!TestTrue(TEXT("PngDataUrl"), Info->Thumbnail.StartsWith(DataUrlPrefix)))
			{
				return;
			}
			TArray<uint8> Png;
			FImage Image;
			if (!TestTrue(TEXT("Base64"), FBase64::Decode(Info->Thumbnail.RightChop(DataUrlPrefix.Len()), Png))
				|| !TestTrue(TEXT("Png"), FImageUtils::DecompressImage(Png.GetData(), Png.Num(), Image))
				|| !TestEqual(TEXT("Width"), Image.SizeX, 2)
				|| !TestEqual(TEXT("Height"), Image.SizeY, 1)
				|| !TestTrue(TEXT("BGRA8"), Image.Format == ERawImageFormat::BGRA8))
			{
				return;
			}
			const TArrayView64<FColor> Pixels = Image.AsBGRA8();
			TestEqual(TEXT("FirstPixel"), Pixels[0], FColor(30, 20, 10, 255));
			TestEqual(TEXT("SecondPixel"), Pixels[1], FColor(60, 50, 40, 255));
		});

		It(TEXT("reports the in-memory thumbnail of an asset that has never been saved"), [this]
		{
			UPackage* Package = CreatePackage(TEXT("/Game/AIAssistantTests/UnsavedThumbnailMaterial"));
			UMaterial* Asset = NewObject<UMaterial>(Package, TEXT("UnsavedThumbnailMaterial"), RF_Public | RF_Standalone | RF_Transient);
			FAssetRegistryModule::AssetCreated(Asset);
			ON_SCOPE_EXIT
			{
				FAssetRegistryModule::AssetDeleted(Asset);
				Asset->ClearFlags(RF_Public | RF_Standalone);
				Asset->MarkAsGarbage();
				Package->MarkAsGarbage();
			};

			FObjectThumbnail Thumbnail;
			Thumbnail.SetImageSize(1, 1);
			Thumbnail.AccessImageData() = { 10, 20, 30, 255 };
			ThumbnailTools::CacheThumbnail(Asset->GetFullName(), &Thumbnail, Package);

			const TOptional<FAssistantAssetInfo> Info = CreateEditorWebApplicationHostServices().GetAssetInfo(TEXT("/Game/AIAssistantTests/UnsavedThumbnailMaterial"));
			if (!TestTrue(TEXT("AssetInfo"), Info.IsSet()))
			{
				return;
			}
			TestTrue(TEXT("PngDataUrl"), Info->Thumbnail.StartsWith(TEXT("data:image/png;base64,")));
		});
	});
}

#endif
