// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterRootActor.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "FileMediaOutput.h"
#include "FileMediaSource.h"
#include "HAL/IConsoleManager.h"
#include "IDisplayClusterModularFeatureMediaInitializer.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "MediaOutput.h"
#include "MediaSource.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaTileUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::MediaTilesTests
{
	/**
	 * Media initializer for UFileMediaSource/UFileMediaOutput. It records each call and writes a stamp
	 * "<owner name>/<owner index>/<tile X>,<tile Y>" (or ".../full") into FilePath (sources) or BaseFileName (outputs).
	 */
	class FFakeMediaInitializer : public IDisplayClusterModularFeatureMediaInitializer
	{
	public:
		struct FCall
		{
			FMediaObjectOwnerInfo OwnerInfo;
			TOptional<FIntPoint> Tile;
		};

		/** What GetSupportedMediaPropagationTypes reports. */
		EMediaStreamPropagationType PropagationTypes = EMediaStreamPropagationType::Multicast;

		/** The last call for each media object. */
		TMap<const UObject*, FCall> Calls;

		int32 NumCalls = 0;

		static bool IsSupported(const UObject* MediaObject)
		{
			return MediaObject && (MediaObject->IsA<UFileMediaSource>() || MediaObject->IsA<UFileMediaOutput>());
		}

		static FString GetStamp(const UObject* MediaObject)
		{
			if (const UFileMediaSource* Source = Cast<UFileMediaSource>(MediaObject))
			{
				return Source->FilePath;
			}

			if (const UFileMediaOutput* Output = Cast<UFileMediaOutput>(MediaObject))
			{
				return Output->BaseFileName;
			}

			return FString();
		}

		static void SetStamp(UObject* MediaObject, const FString& Stamp)
		{
			if (UFileMediaSource* Source = Cast<UFileMediaSource>(MediaObject))
			{
				Source->FilePath = Stamp;
			}
			else if (UFileMediaOutput* Output = Cast<UFileMediaOutput>(MediaObject))
			{
				Output->BaseFileName = Stamp;
			}
		}

		static FString MakeStamp(const FString& OwnerName, int32 OwnerIndex, const FIntPoint* Tile)
		{
			const FString TileText = Tile ? FString::Printf(TEXT("%d,%d"), Tile->X, Tile->Y) : FString(TEXT("full"));
			return FString::Printf(TEXT("%s/%d/%s"), *OwnerName, OwnerIndex, *TileText);
		}

		//~ Begin IDisplayClusterModularFeatureMediaInitializer
		virtual bool IsMediaObjectSupported(const UObject* MediaObject) override
		{
			return IsSupported(MediaObject);
		}

		virtual bool AreMediaObjectsCompatible(const UObject* MediaSource, const UObject* MediaOutput) override
		{
			return IsSupported(MediaSource) && IsSupported(MediaOutput);
		}

		virtual bool GetSupportedMediaPropagationTypes(const UObject* MediaSource, const UObject* MediaOutput, EMediaStreamPropagationType& OutPropagationTypes) override
		{
			if (!IsSupported(MediaOutput) || (MediaSource && !IsSupported(MediaSource)))
			{
				return false;
			}

			OutPropagationTypes = PropagationTypes;
			return true;
		}

		virtual void InitializeMediaObjectForTile(UObject* MediaObject, const FMediaObjectOwnerInfo& OwnerInfo, const FIntPoint& TilePos) override
		{
			Record(MediaObject, OwnerInfo, &TilePos);
		}

		virtual void InitializeMediaObjectForFullFrame(UObject* MediaObject, const FMediaObjectOwnerInfo& OwnerInfo) override
		{
			Record(MediaObject, OwnerInfo, nullptr);
		}
		//~ End IDisplayClusterModularFeatureMediaInitializer

	private:
		void Record(UObject* MediaObject, const FMediaObjectOwnerInfo& OwnerInfo, const FIntPoint* Tile)
		{
			++NumCalls;

			FCall& Call = Calls.FindOrAdd(MediaObject);
			Call.OwnerInfo = OwnerInfo;
			Call.Tile = Tile ? TOptional<FIntPoint>(*Tile) : TOptional<FIntPoint>();

			SetStamp(MediaObject, MakeStamp(OwnerInfo.OwnerName, OwnerInfo.OwnerUniqueIdx, Tile));
		}
	};

	const TCHAR* const CameraName = TEXT("ICVFXCamera_A");

	/** Sorts before CameraName, so CameraName's owner index is 1. */
	const TCHAR* const OtherCameraName = TEXT("ICVFXCamera_0");

	USCS_Node* AddICVFXCamera(UDisplayClusterBlueprint* Blueprint, const TCHAR* Name)
	{
		USimpleConstructionScript* SCS = Blueprint ? Blueprint->SimpleConstructionScript.Get() : nullptr;
		if (SCS == nullptr)
		{
			return nullptr;
		}

		USCS_Node* Node = SCS->CreateNode(UDisplayClusterICVFXCameraComponent::StaticClass(), FName(Name));
		if (Node == nullptr)
		{
			return nullptr;
		}

		const TArray<USCS_Node*>& RootNodes = SCS->GetRootNodes();
		if (RootNodes.Num() > 0 && RootNodes[0] != nullptr)
		{
			RootNodes[0]->AddChildNode(Node);
		}
		else
		{
			SCS->AddNode(Node);
		}

		return Node;
	}

	/** "<receiver>: x,y x,y | ..." for input groups, then "OUT <sender or ->: x,y | ..." for output groups. */
	FString DescribeGroups(const TArray<FDisplayClusterConfigurationMediaTiledInputGroup>& InputGroups, const TArray<FDisplayClusterConfigurationMediaTiledOutputGroup>& OutputGroups)
	{
		TArray<FString> Parts;
		for (const FDisplayClusterConfigurationMediaTiledInputGroup& Group : InputGroups)
		{
			FString Part = FString::Printf(TEXT("IN %s:"), *FString::Join(Group.ClusterNodes.ItemNames, TEXT(",")));
			for (const FDisplayClusterConfigurationMediaUniformTileInput& Tile : Group.Tiles)
			{
				Part += FString::Printf(TEXT(" %d,%d"), Tile.Position.X, Tile.Position.Y);
			}
			Parts.Add(Part);
		}

		for (const FDisplayClusterConfigurationMediaTiledOutputGroup& Group : OutputGroups)
		{
			const FString Senders = Group.ClusterNodes.ItemNames.IsEmpty() ? FString(TEXT("-")) : FString::Join(Group.ClusterNodes.ItemNames, TEXT(","));
			FString Part = FString::Printf(TEXT("OUT %s:"), *Senders);
			for (const FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Group.Tiles)
			{
				Part += FString::Printf(TEXT(" %d,%d"), Tile.Position.X, Tile.Position.Y);
			}
			Parts.Add(Part);
		}

		return FString::Join(Parts, TEXT(" | "));
	}

	/** The tile senders as the dialog hands them over: every cell of its 4x4 grid, column by column. */
	UE::DisplayClusterConfigurator::MediaTiles::FTileSenders ToDialogGrid(const UE::DisplayClusterConfigurator::MediaTiles::FTileSenders& TileSenders)
	{
		UE::DisplayClusterConfigurator::MediaTiles::FTileSenders Grid;
		for (int32 TileX = 0; TileX < 4; ++TileX)
		{
			for (int32 TileY = 0; TileY < 4; ++TileY)
			{
				const FIntPoint Tile(TileX, TileY);
				const TSet<FString>* Senders = TileSenders.Find(Tile);
				Grid.Add(Tile, Senders ? *Senders : TSet<FString>());
			}
		}

		return Grid;
	}

	FString DescribeTileSenders(const UE::DisplayClusterConfigurator::MediaTiles::FTileSenders& TileSenders)
	{
		TArray<FString> Parts;
		for (const TPair<FIntPoint, TSet<FString>>& TileData : TileSenders)
		{
			if (!TileData.Value.IsEmpty())
			{
				Parts.Add(FString::Printf(TEXT("%d,%d=%s"), TileData.Key.X, TileData.Key.Y, *FString::Join(TileData.Value.Array(), TEXT(","))));
			}
		}

		return FString::Join(Parts, TEXT(" "));
	}
}

BEGIN_DEFINE_SPEC(FMediaTilesScriptSpec, "DisplayCluster.Script.MediaTiles", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;

	/** Four-node asset of the dialog path tests. */
	UDisplayClusterBlueprint* DialogBlueprint = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;
	UDisplayClusterConfiguratorEditorSubsystem* Subsystem = nullptr;
	TSharedPtr<UE::DisplayCluster::Script::MediaTilesTests::FFakeMediaInitializer> Initializer;
	bool bInitializerRegistered = false;
	bool bPreviousAutoInitialization = true;

	void RegisterInitializer();
	void UnregisterInitializer();
	void SetAutoInitialization(bool bEnabled);

	/** The test camera's template in the asset. */
	UDisplayClusterICVFXCameraComponent* GetCameraTemplate() const;

	/** The test camera on the placed stage. */
	UDisplayClusterICVFXCameraComponent* GetStageCamera() const;

	UDisplayClusterConfigurationClusterNode* GetAssetNode(const FString& NodeId) const;
	UDisplayClusterConfigurationClusterNode* GetStageNode(const FString& NodeId) const;

	/** 2x2 ICVFX tiles of the test camera, file media in and out, sent by Node_0 and Node_1. */
	FDisplayClusterMediaTileSetup MakeICVFXSetup() const;

	/** 2x1 tiles of Node_1's backbuffer, file media out. */
	FDisplayClusterMediaTileSetup MakeBackbufferSetup() const;

	/** Checks the asset camera's media after MakeICVFXSetup() was applied. */
	void CheckICVFXTiles(bool bExpectStamps);

	/** Calls ConfigureMediaTiles through a script frame and checks it raises with ExpectedText and records no transaction. */
	void ExpectConfigureRaises(UDisplayClusterBlueprint* InBlueprint, const FDisplayClusterMediaTileSetup& Setup, const FString& ExpectedText);

END_DEFINE_SPEC(FMediaTilesScriptSpec)

void FMediaTilesScriptSpec::RegisterInitializer()
{
	if (Initializer.IsValid() && !bInitializerRegistered)
	{
		IModularFeatures::Get().RegisterModularFeature(IDisplayClusterModularFeatureMediaInitializer::ModularFeatureName, Initializer.Get());
		bInitializerRegistered = true;
	}
}

void FMediaTilesScriptSpec::UnregisterInitializer()
{
	if (Initializer.IsValid() && bInitializerRegistered)
	{
		IModularFeatures::Get().UnregisterModularFeature(IDisplayClusterModularFeatureMediaInitializer::ModularFeatureName, Initializer.Get());
		bInitializerRegistered = false;
	}
}

void FMediaTilesScriptSpec::SetAutoInitialization(bool bEnabled)
{
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("nDisplay.Media.MediaAutoInitialization")))
	{
		CVar->Set(bEnabled, ECVF_SetByCode);
	}
	else
	{
		AddError(TEXT("nDisplay.Media.MediaAutoInitialization doesn't exist"));
	}
}

UDisplayClusterICVFXCameraComponent* FMediaTilesScriptSpec::GetCameraTemplate() const
{
	return UE::DisplayClusterConfigurator::MediaTiles::FindICVFXCameraTemplate(Blueprint, UE::DisplayCluster::Script::MediaTilesTests::CameraName);
}

UDisplayClusterICVFXCameraComponent* FMediaTilesScriptSpec::GetStageCamera() const
{
	if (Stage == nullptr)
	{
		return nullptr;
	}

	TArray<UDisplayClusterICVFXCameraComponent*> Cameras;
	Stage->GetComponents(Cameras);
	for (UDisplayClusterICVFXCameraComponent* Camera : Cameras)
	{
		if (Camera != nullptr && Camera->GetName() == UE::DisplayCluster::Script::MediaTilesTests::CameraName)
		{
			return Camera;
		}
	}

	return nullptr;
}

UDisplayClusterConfigurationClusterNode* FMediaTilesScriptSpec::GetAssetNode(const FString& NodeId) const
{
	UDisplayClusterConfigurationData* Config = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
	return (Config && Config->Cluster) ? Config->Cluster->Nodes.FindRef(NodeId).Get() : nullptr;
}

UDisplayClusterConfigurationClusterNode* FMediaTilesScriptSpec::GetStageNode(const FString& NodeId) const
{
	UDisplayClusterConfigurationData* Config = Stage ? Stage->GetConfigData() : nullptr;
	return (Config && Config->Cluster) ? Config->Cluster->Nodes.FindRef(NodeId).Get() : nullptr;
}

FDisplayClusterMediaTileSetup FMediaTilesScriptSpec::MakeICVFXSetup() const
{
	FDisplayClusterMediaTileSetup Setup;
	Setup.Target = EDisplayClusterMediaTileTarget::ICVFXCamera;
	Setup.TargetName = UE::DisplayCluster::Script::MediaTilesTests::CameraName;
	Setup.Layout = FIntPoint(2, 2);
	Setup.OutputClass = UFileMediaOutput::StaticClass();
	Setup.InputClass = UFileMediaSource::StaticClass();
	Setup.SendingNodeIds = { TEXT("Node_0"), TEXT("Node_1") };
	return Setup;
}

FDisplayClusterMediaTileSetup FMediaTilesScriptSpec::MakeBackbufferSetup() const
{
	FDisplayClusterMediaTileSetup Setup;
	Setup.Target = EDisplayClusterMediaTileTarget::NodeBackbuffer;
	Setup.TargetName = TEXT("Node_1");
	Setup.Layout = FIntPoint(2, 1);
	Setup.OutputClass = UFileMediaOutput::StaticClass();
	return Setup;
}

void FMediaTilesScriptSpec::CheckICVFXTiles(bool bExpectStamps)
{
	using UE::DisplayCluster::Script::MediaTilesTests::FFakeMediaInitializer;

	UDisplayClusterICVFXCameraComponent* Camera = GetCameraTemplate();
	if (Camera == nullptr)
	{
		AddError(TEXT("The asset has no test camera"));
		return;
	}

	const FDisplayClusterConfigurationMediaICVFX& Media = Camera->CameraSettings.RenderSettings.Media;
	TestTrue(TEXT("Media is enabled"), Media.bEnable);
	TestTrue(TEXT("Split type is tiled"), Media.SplitType == EDisplayClusterConfigurationMediaSplitType::UniformTiles);
	TestEqual(TEXT("Layout"), Media.TiledSplitLayout.ToString(), FIntPoint(2, 2).ToString());

	// Senders round robin in row order: tiles 0,0 and 0,1 go to Node_0 (tile 0 and 2), 1,0 and 1,1 to Node_1.
	// Receivers (every node) get every tile except their own.
	TestEqual(TEXT("Tile groups"), UE::DisplayCluster::Script::MediaTilesTests::DescribeGroups(Media.TiledMediaInputGroups, Media.TiledMediaOutputGroups),
		FString(TEXT("IN Node_0: 1,0 1,1 | IN Node_1: 0,0 0,1 | OUT Node_0: 0,0 | OUT Node_0: 0,1 | OUT Node_1: 1,0 | OUT Node_1: 1,1")));

	int32 NumInputs = 0;
	for (const FDisplayClusterConfigurationMediaTiledInputGroup& Group : Media.TiledMediaInputGroups)
	{
		for (const FDisplayClusterConfigurationMediaUniformTileInput& Tile : Group.Tiles)
		{
			const UMediaSource* Source = Tile.MediaSource.Get();
			TestTrue(TEXT("Each input tile has a file media source owned by the camera"), Source != nullptr && Source->IsA<UFileMediaSource>() && Source->GetOuter() == Camera);
			TestTrue(TEXT("Input tile position is in the layout"), Tile.Position.X >= 0 && Tile.Position.X < 2 && Tile.Position.Y >= 0 && Tile.Position.Y < 2);
			if (bExpectStamps)
			{
				TestEqual(TEXT("The initializer got the camera and tile of each input"), FFakeMediaInitializer::GetStamp(Source),
					FFakeMediaInitializer::MakeStamp(UE::DisplayCluster::Script::MediaTilesTests::CameraName, 1, &Tile.Position));
			}
			++NumInputs;
		}
	}

	int32 NumOutputs = 0;
	for (const FDisplayClusterConfigurationMediaTiledOutputGroup& Group : Media.TiledMediaOutputGroups)
	{
		for (const FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Group.Tiles)
		{
			const UMediaOutput* Output = Tile.MediaOutput.Get();
			TestTrue(TEXT("Each output tile has a file media output owned by the camera"), Output != nullptr && Output->IsA<UFileMediaOutput>() && Output->GetOuter() == Camera);
			if (bExpectStamps)
			{
				TestEqual(TEXT("The initializer got the camera and tile of each output"), FFakeMediaInitializer::GetStamp(Output),
					FFakeMediaInitializer::MakeStamp(UE::DisplayCluster::Script::MediaTilesTests::CameraName, 1, &Tile.Position));
			}
			++NumOutputs;
		}
	}

	TestEqual(TEXT("4 input objects"), NumInputs, 4);
	TestEqual(TEXT("4 output objects"), NumOutputs, 4);
}

void FMediaTilesScriptSpec::ExpectConfigureRaises(UDisplayClusterBlueprint* InBlueprint, const FDisplayClusterMediaTileSetup& Setup, const FString& ExpectedText)
{
	if (Subsystem == nullptr)
	{
		AddError(TEXT("No subsystem"));
		return;
	}

	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("ConfigureMediaTiles"));
	Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), InBlueprint);
	Params.Set<FDisplayClusterMediaTileSetup>(TEXT("Setup"), Setup);

	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestTrue(FString::Printf(TEXT("Raises (%s)"), *ExpectedText), bRaised);
	TestTrue(FString::Printf(TEXT("The error '%s' mentions '%s'"), *Error, *ExpectedText), Error.Contains(ExpectedText));
	TestEqual(FString::Printf(TEXT("No transaction is recorded (%s)"), *ExpectedText), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);

	if (const UDisplayClusterICVFXCameraComponent* Camera = GetCameraTemplate())
	{
		TestEqual(TEXT("The camera's tiles are unchanged"), Camera->CameraSettings.RenderSettings.Media.TiledMediaOutputGroups.Num(), 0);
	}

	if (const UDisplayClusterConfigurationClusterNode* Node = GetAssetNode(TEXT("Node_1")))
	{
		TestEqual(TEXT("The backbuffer's tiles are unchanged"), Node->MediaSettings.TiledMediaOutputs.Num(), 0);
	}
}

void FMediaTilesScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::MediaTilesTests;

	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
		if (Subsystem == nullptr)
		{
			AddError(TEXT("The Configurator editor subsystem doesn't exist"));
		}

		Initializer = MakeShared<FFakeMediaInitializer>();
		RegisterInitializer();

		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("nDisplay.Media.MediaAutoInitialization")))
		{
			bPreviousAutoInitialization = CVar->GetBool();
		}
		SetAutoInitialization(true);

		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);
		if (Blueprint == nullptr)
		{
			AddError(TEXT("Couldn't create the test asset"));
			return;
		}

		if (AddICVFXCamera(Blueprint, OtherCameraName) == nullptr || AddICVFXCamera(Blueprint, CameraName) == nullptr)
		{
			AddError(TEXT("Couldn't add the ICVFX cameras"));
			return;
		}

		FKismetEditorUtilities::CompileBlueprint(Blueprint);

		World = DisplayClusterTestUtils::CreateWorld();
		Stage = DisplayClusterScriptTestUtils::PlaceTestStage(World, Blueprint);
		if (Stage == nullptr)
		{
			AddError(TEXT("Couldn't place the test stage"));
		}
	});

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		UnregisterInitializer();
		Initializer.Reset();
		SetAutoInitialization(bPreviousAutoInitialization);

		Stage = nullptr;
		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		if (World)
		{
			DisplayClusterTestUtils::CleanUpWorld(World);
			World = nullptr;
		}
	});

	Describe("ConfigureMediaTiles", [this]()
	{
		It("lays out 2x2 ICVFX tiles with inputs, distributed over two sending nodes, in one undoable transaction", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr || GetCameraTemplate() == nullptr || !Initializer.IsValid())
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			const FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Setup]()
				{
					Subsystem->ConfigureMediaTiles(Blueprint, Setup);
				},
				[this]()
				{
					const UDisplayClusterICVFXCameraComponent* Camera = GetCameraTemplate();
					if (Camera == nullptr)
					{
						AddError(TEXT("The test camera is gone after undo"));
						return;
					}

					const FDisplayClusterConfigurationMediaICVFX& Media = Camera->CameraSettings.RenderSettings.Media;
					TestFalse(TEXT("Undo disabled media again"), Media.bEnable);
					TestEqual(TEXT("Undo restored the layout"), Media.TiledSplitLayout.ToString(), FIntPoint(1, 1).ToString());
					TestEqual(TEXT("Undo removed the output groups"), Media.TiledMediaOutputGroups.Num(), 0);
					TestEqual(TEXT("Undo removed the input groups"), Media.TiledMediaInputGroups.Num(), 0);
				},
				[this]()
				{
					CheckICVFXTiles(true);
				});

			// The initializer ran once per media object, with the camera as owner
			TestEqual(TEXT("The initializer ran for each of the 8 media objects"), Initializer->NumCalls, 8);
			for (const TPair<const UObject*, FFakeMediaInitializer::FCall>& Call : Initializer->Calls)
			{
				TestTrue(TEXT("Owner type is ICVFX camera"), Call.Value.OwnerInfo.OwnerType == FMediaObjectOwnerInfo::EMediaObjectOwnerType::ICVFXCamera);
				TestEqual(TEXT("Owner name is the camera component name"), Call.Value.OwnerInfo.OwnerName, FString(CameraName));
				TestEqual(TEXT("Owner index is the camera's position among the asset's cameras sorted by name"), static_cast<int32>(Call.Value.OwnerInfo.OwnerUniqueIdx), 1);
				TestTrue(TEXT("Each object was initialized for a tile"), Call.Value.Tile.IsSet());
			}

			// The placed stage follows in the same transaction
			const UDisplayClusterICVFXCameraComponent* StageCamera = GetStageCamera();
			if (StageCamera == nullptr)
			{
				AddError(TEXT("The stage has no test camera"));
				return;
			}

			TestEqual(TEXT("The stage camera has the output groups"), StageCamera->CameraSettings.RenderSettings.Media.TiledMediaOutputGroups.Num(), 4);
			TestEqual(TEXT("The stage camera has the input groups"), StageCamera->CameraSettings.RenderSettings.Media.TiledMediaInputGroups.Num(), 2);
			TestTrue(TEXT("The transaction contains the placed stage"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Stage));
		});

		It("lays out 2x1 node backbuffer tiles and updates the stage's node", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr || GetAssetNode(TEXT("Node_1")) == nullptr || !Initializer.IsValid())
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			const FDisplayClusterMediaTileSetup Setup = MakeBackbufferSetup();

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &Setup]()
				{
					Subsystem->ConfigureMediaTiles(Blueprint, Setup);
				},
				[this]()
				{
					const UDisplayClusterConfigurationClusterNode* Node = GetAssetNode(TEXT("Node_1"));
					const UDisplayClusterConfigurationClusterNode* StageNode = GetStageNode(TEXT("Node_1"));
					if (Node == nullptr || StageNode == nullptr)
					{
						AddError(TEXT("Node_1 is gone after undo"));
						return;
					}

					TestFalse(TEXT("Undo disabled media again"), Node->MediaSettings.bEnable);
					TestEqual(TEXT("Undo restored the layout"), Node->MediaSettings.TiledSplitLayout.ToString(), FIntPoint(1, 1).ToString());
					TestEqual(TEXT("Undo removed the tiles"), Node->MediaSettings.TiledMediaOutputs.Num(), 0);
					TestEqual(TEXT("Undo removed the stage node's tiles"), StageNode->MediaSettings.TiledMediaOutputs.Num(), 0);
				},
				[this]()
				{
					const UDisplayClusterConfigurationClusterNode* Node = GetAssetNode(TEXT("Node_1"));
					const UDisplayClusterConfigurationClusterNode* StageNode = GetStageNode(TEXT("Node_1"));
					if (Node == nullptr || StageNode == nullptr)
					{
						AddError(TEXT("Node_1 is missing"));
						return;
					}

					const FDisplayClusterConfigurationMediaNodeBackbuffer& Media = Node->MediaSettings;
					TestTrue(TEXT("Media is enabled"), Media.bEnable);
					TestEqual(TEXT("Layout"), Media.TiledSplitLayout.ToString(), FIntPoint(2, 1).ToString());
					if (TestEqual(TEXT("Two tiles"), Media.TiledMediaOutputs.Num(), 2))
					{
						for (int32 TileIndex = 0; TileIndex < 2; ++TileIndex)
						{
							const FDisplayClusterConfigurationMediaUniformTileOutput& Tile = Media.TiledMediaOutputs[TileIndex];
							const FIntPoint ExpectedPosition(TileIndex, 0);
							TestEqual(TEXT("Tile position"), Tile.Position.ToString(), ExpectedPosition.ToString());
							TestTrue(TEXT("Tile has a file media output owned by the node"), Tile.MediaOutput != nullptr && Tile.MediaOutput->IsA<UFileMediaOutput>() && Tile.MediaOutput->GetOuter() == Node);
							TestEqual(TEXT("The initializer got the node and tile"), FFakeMediaInitializer::GetStamp(Tile.MediaOutput.Get()),
								FFakeMediaInitializer::MakeStamp(TEXT("Node_1"), 1, &ExpectedPosition));
						}
					}

					TestEqual(TEXT("The stage node has the tiles"), StageNode->MediaSettings.TiledMediaOutputs.Num(), 2);
				});

			TestEqual(TEXT("The initializer ran for each tile"), Initializer->NumCalls, 2);
			for (const TPair<const UObject*, FFakeMediaInitializer::FCall>& Call : Initializer->Calls)
			{
				TestTrue(TEXT("Owner type is backbuffer"), Call.Value.OwnerInfo.OwnerType == FMediaObjectOwnerInfo::EMediaObjectOwnerType::Backbuffer);
				TestTrue(TEXT("Cluster node index is set"), Call.Value.OwnerInfo.ClusterNodeUniqueIdx.IsSet() && Call.Value.OwnerInfo.ClusterNodeUniqueIdx.GetValue() == 1);
			}

			TestTrue(TEXT("The transaction contains the stage's node"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(GetStageNode(TEXT("Node_1"))));
		});

		It("lays out the tiles without initializing media when nDisplay.Media.MediaAutoInitialization is 0", [this]()
		{
			if (Subsystem == nullptr || !Initializer.IsValid())
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			SetAutoInitialization(false);
			Subsystem->ConfigureMediaTiles(Blueprint, MakeICVFXSetup());

			CheckICVFXTiles(false);
			TestEqual(TEXT("The initializer didn't run"), Initializer->NumCalls, 0);

			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			TestEqual(TEXT("InitializeMediaObjects initializes nothing"), Subsystem->InitializeMediaObjects(Blueprint), 0);
			TestEqual(TEXT("InitializeMediaObjects records no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
		});

		It("uses an explicit distribution when no initializer supports the classes", [this]()
		{
			if (Subsystem == nullptr || !Initializer.IsValid())
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			UnregisterInitializer();

			FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
			Setup.Distribution = EDisplayClusterMediaTileDistribution::Multicast;
			Subsystem->ConfigureMediaTiles(Blueprint, Setup);

			CheckICVFXTiles(false);
		});

		Describe("raises", [this]()
		{
			It("for a null asset", [this]()
			{
				ExpectConfigureRaises(nullptr, MakeICVFXSetup(), TEXT("Blueprint is null"));
			});

			It("for an unknown ICVFX camera", [this]()
			{
				FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
				Setup.TargetName = TEXT("NoSuchCamera");
				ExpectConfigureRaises(Blueprint, Setup, TEXT("is not an ICVFX camera component"));
			});

			It("for an unknown backbuffer node", [this]()
			{
				FDisplayClusterMediaTileSetup Setup = MakeBackbufferSetup();
				Setup.TargetName = TEXT("NoSuchNode");
				ExpectConfigureRaises(Blueprint, Setup, TEXT("is not a cluster node"));
			});

			It("for a 1x1 layout and layouts outside 1-4", [this]()
			{
				for (const FIntPoint& Layout : { FIntPoint(1, 1), FIntPoint(5, 2), FIntPoint(0, 2), FIntPoint(2, -1) })
				{
					FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
					Setup.Layout = Layout;
					ExpectConfigureRaises(Blueprint, Setup, FString::Printf(TEXT("Layout %dx%d is invalid"), Layout.X, Layout.Y));
				}
			});

			It("for an unknown sending or receiving node", [this]()
			{
				FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
				Setup.SendingNodeIds.Add(TEXT("NoSuchNode"));
				ExpectConfigureRaises(Blueprint, Setup, TEXT("SendingNodeIds contains 'NoSuchNode'"));

				Setup = MakeICVFXSetup();
				Setup.ReceivingNodeIds = { TEXT("NoSuchNode") };
				ExpectConfigureRaises(Blueprint, Setup, TEXT("ReceivingNodeIds contains 'NoSuchNode'"));
			});

			It("for a null or abstract class", [this]()
			{
				FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
				Setup.OutputClass = nullptr;
				ExpectConfigureRaises(Blueprint, Setup, TEXT("OutputClass is null"));

				Setup = MakeICVFXSetup();
				Setup.OutputClass = UMediaOutput::StaticClass();
				ExpectConfigureRaises(Blueprint, Setup, TEXT("OutputClass MediaOutput is abstract"));

				Setup = MakeICVFXSetup();
				Setup.InputClass = UMediaSource::StaticClass();
				ExpectConfigureRaises(Blueprint, Setup, TEXT("InputClass MediaSource is abstract"));
			});

			It("for an input class, receivers or another sender on a NodeBackbuffer target", [this]()
			{
				FDisplayClusterMediaTileSetup Setup = MakeBackbufferSetup();
				Setup.InputClass = UFileMediaSource::StaticClass();
				ExpectConfigureRaises(Blueprint, Setup, TEXT("InputClass must be null"));

				Setup = MakeBackbufferSetup();
				Setup.ReceivingNodeIds = { TEXT("Node_0") };
				ExpectConfigureRaises(Blueprint, Setup, TEXT("ReceivingNodeIds must be empty"));

				Setup = MakeBackbufferSetup();
				Setup.SendingNodeIds = { TEXT("Node_0") };
				ExpectConfigureRaises(Blueprint, Setup, TEXT("sent by the node itself"));
			});

			It("for an ICVFX target without sending nodes", [this]()
			{
				FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
				Setup.SendingNodeIds.Reset();
				ExpectConfigureRaises(Blueprint, Setup, TEXT("SendingNodeIds is empty"));
			});

			It("for Auto distribution without an input class", [this]()
			{
				FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
				Setup.InputClass = nullptr;
				ExpectConfigureRaises(Blueprint, Setup, TEXT("Distribution Auto needs an InputClass"));
			});

			It("for Auto distribution when no initializer supports the classes", [this]()
			{
				UnregisterInitializer();
				ExpectConfigureRaises(Blueprint, MakeICVFXSetup(), TEXT("No registered media initializer supports"));
			});

			It("for local multicast when a host with receivers has no sender", [this]()
			{
				UDisplayClusterConfigurationClusterNode* Node = GetAssetNode(TEXT("Node_1"));
				if (Node == nullptr)
				{
					AddError(TEXT("The asset has no Node_1"));
					return;
				}

				Node->Host = TEXT("10.0.0.2");

				FDisplayClusterMediaTileSetup Setup = MakeICVFXSetup();
				Setup.SendingNodeIds = { TEXT("Node_0") };
				Setup.Distribution = EDisplayClusterMediaTileDistribution::LocalMulticast;
				ExpectConfigureRaises(Blueprint, Setup, TEXT("No senders found for tile '0x0' on host '10.0.0.2'"));
			});
		});
	});

	Describe("InitializeMediaObjects", [this]()
	{
		It("initializes every media object of the asset in one undoable transaction and returns the count", [this]()
		{
			UDisplayClusterConfigurationClusterNode* Node1 = GetAssetNode(TEXT("Node_1"));
			UDisplayClusterConfigurationViewport* Viewport1 = Node1 ? Node1->Viewports.FindRef(TEXT("VP_1")).Get() : nullptr;
			if (Subsystem == nullptr || Viewport1 == nullptr || !Initializer.IsValid())
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			// 8 camera tiles, 2 backbuffer tiles on Node_0, a full-frame backbuffer output on Node_1, a viewport input on VP_1
			Subsystem->ConfigureMediaTiles(Blueprint, MakeICVFXSetup());
			FDisplayClusterMediaTileSetup BackbufferSetup = MakeBackbufferSetup();
			BackbufferSetup.TargetName = TEXT("Node_0");
			Subsystem->ConfigureMediaTiles(Blueprint, BackbufferSetup);

			UFileMediaOutput* FullFrameOutput = NewObject<UFileMediaOutput>(Node1, NAME_None, RF_Transactional);
			Node1->MediaSettings.MediaOutputs.AddDefaulted_GetRef().MediaOutput = FullFrameOutput;
			UFileMediaSource* ViewportInput = NewObject<UFileMediaSource>(Viewport1, NAME_None, RF_Transactional);
			Viewport1->RenderSettings.Media.MediaInput.MediaSource = ViewportInput;

			// Clear every stamp, outside any transaction
			TArray<UObject*> MediaObjects = { FullFrameOutput, ViewportInput };
			if (const UDisplayClusterICVFXCameraComponent* Camera = GetCameraTemplate())
			{
				for (const FDisplayClusterConfigurationMediaTiledInputGroup& Group : Camera->CameraSettings.RenderSettings.Media.TiledMediaInputGroups)
				{
					for (const FDisplayClusterConfigurationMediaUniformTileInput& Tile : Group.Tiles)
					{
						MediaObjects.Add(Tile.MediaSource.Get());
					}
				}

				for (const FDisplayClusterConfigurationMediaTiledOutputGroup& Group : Camera->CameraSettings.RenderSettings.Media.TiledMediaOutputGroups)
				{
					for (const FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Group.Tiles)
					{
						MediaObjects.Add(Tile.MediaOutput.Get());
					}
				}
			}

			if (const UDisplayClusterConfigurationClusterNode* Node0 = GetAssetNode(TEXT("Node_0")))
			{
				for (const FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Node0->MediaSettings.TiledMediaOutputs)
				{
					MediaObjects.Add(Tile.MediaOutput.Get());
				}
			}

			TestEqual(TEXT("The asset has 12 media objects"), MediaObjects.Num(), 12);
			for (UObject* MediaObject : MediaObjects)
			{
				FFakeMediaInitializer::SetStamp(MediaObject, FString());
			}

			Initializer->NumCalls = 0;
			Initializer->Calls.Reset();

			int32 NumInitialized = 0;
			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this, &NumInitialized]()
				{
					NumInitialized = Subsystem->InitializeMediaObjects(Blueprint);
				},
				[this, &MediaObjects]()
				{
					for (const UObject* MediaObject : MediaObjects)
					{
						TestTrue(TEXT("Undo cleared the initialized values"), FFakeMediaInitializer::GetStamp(MediaObject).IsEmpty());
					}
				},
				[this, &MediaObjects]()
				{
					for (const UObject* MediaObject : MediaObjects)
					{
						TestFalse(TEXT("Each media object is initialized"), FFakeMediaInitializer::GetStamp(MediaObject).IsEmpty());
					}
				});

			TestEqual(TEXT("Returns the number of media objects initialized"), NumInitialized, 12);
			TestEqual(TEXT("The initializer ran once per media object"), Initializer->NumCalls, 12);
			TestEqual(TEXT("The full-frame backbuffer output is initialized for full frame"), FFakeMediaInitializer::GetStamp(FullFrameOutput),
				FFakeMediaInitializer::MakeStamp(TEXT("Node_1"), 1, nullptr));
			TestEqual(TEXT("The viewport input is initialized with its index in its node"), FFakeMediaInitializer::GetStamp(ViewportInput),
				FFakeMediaInitializer::MakeStamp(TEXT("VP_1"), 0, nullptr));

			if (const FFakeMediaInitializer::FCall* ViewportCall = Initializer->Calls.Find(ViewportInput))
			{
				TestTrue(TEXT("Viewport owner type"), ViewportCall->OwnerInfo.OwnerType == FMediaObjectOwnerInfo::EMediaObjectOwnerType::Viewport);
				TestTrue(TEXT("Viewport's cluster node index"), ViewportCall->OwnerInfo.ClusterNodeUniqueIdx.IsSet() && ViewportCall->OwnerInfo.ClusterNodeUniqueIdx.GetValue() == 1);
			}
			else
			{
				AddError(TEXT("The viewport input wasn't initialized"));
			}

			TestTrue(TEXT("The transaction contains the placed stage"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(Stage));
		});

		It("raises for a null asset", [this]()
		{
			if (Subsystem == nullptr)
			{
				AddError(TEXT("No subsystem"));
				return;
			}

			DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("InitializeMediaObjects"));
			Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), nullptr);

			const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
			FString Error;
			TestTrue(TEXT("Raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));
			TestTrue(TEXT("The error says the asset is null"), Error.Contains(TEXT("Blueprint is null")));
			TestEqual(TEXT("No transaction is recorded"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
		});
	});

	Describe("Configure Tiles dialog path", [this]()
	{
		// The dialog calls MakeDefaultTileSenders (without round robin), BuildICVFXTileGroups and CreateTileMediaObjects.
		// The expected layouts were worked out by hand from the pre-refactor ApplyConfiguration_Multicast/_LocalMulticast.
		BeforeEach([this]()
		{
			// Node_0, Node_1 on 10.0.0.1; Node_2, Node_3 on 10.0.0.2
			DialogBlueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(4, 0);
			UDisplayClusterConfigurationData* Config = DialogBlueprint ? DialogBlueprint->GetOrLoadConfig() : nullptr;
			if (Config == nullptr || Config->Cluster == nullptr)
			{
				AddError(TEXT("Couldn't create the dialog test asset"));
				return;
			}

			for (int32 NodeIndex = 0; NodeIndex < 4; ++NodeIndex)
			{
				if (UDisplayClusterConfigurationClusterNode* Node = Config->Cluster->Nodes.FindRef(FString::Printf(TEXT("Node_%d"), NodeIndex)).Get())
				{
					Node->Host = NodeIndex < 2 ? TEXT("10.0.0.1") : TEXT("10.0.0.2");
				}
			}
		});

		AfterEach([this]()
		{
			if (DialogBlueprint)
			{
				DisplayClusterTestUtils::CleanUpAssetAndPackage(DialogBlueprint);
				DialogBlueprint = nullptr;
			}
		});

		It("produces the pre-refactor multicast layout", [this]()
		{
			using namespace UE::DisplayClusterConfigurator;

			UDisplayClusterConfigurationData* Config = DialogBlueprint ? DialogBlueprint->GetOrLoadConfig() : nullptr;
			if (Config == nullptr)
			{
				AddError(TEXT("No config"));
				return;
			}

			const TSet<FString> OutputSelection = { TEXT("Node_0"), TEXT("Node_1"), TEXT("Node_2") };
			const TSet<FString> InputSelection = { TEXT("Node_3"), TEXT("Node_0") };

			const MediaTiles::FTileSenders TileSenders = ToDialogGrid(MediaTiles::MakeDefaultTileSenders(*Config, FIntPoint(2, 2), OutputSelection.Array(), MediaTiles::EDistribution::Multicast, false));
			TestEqual(TEXT("Default output mapping"), DescribeTileSenders(TileSenders), FString(TEXT("0,0=Node_0 0,1=Node_2 1,0=Node_1")));

			TArray<FDisplayClusterConfigurationMediaTiledInputGroup> InputGroups;
			TArray<FDisplayClusterConfigurationMediaTiledOutputGroup> OutputGroups;
			TArray<FString> Errors;
			TArray<FString> Warnings;
			MediaTiles::BuildICVFXTileGroups(*Config, FIntPoint(2, 2), MediaTiles::EDistribution::Multicast, InputSelection, TileSenders, true, InputGroups, OutputGroups, Errors, Warnings);
			MediaTiles::CreateTileMediaObjects(GetTransientPackage(), UFileMediaSource::StaticClass(), UFileMediaOutput::StaticClass(), InputGroups, OutputGroups);

			TestEqual(TEXT("Groups"), DescribeGroups(InputGroups, OutputGroups),
				FString(TEXT("IN Node_3: 0,0 0,1 1,0 1,1 | IN Node_0: 0,1 1,0 1,1 | OUT Node_0: 0,0 | OUT Node_2: 0,1 | OUT Node_1: 1,0 | OUT -: 1,1")));
			TestEqual(TEXT("Errors"), FString::Join(Errors, TEXT(";")), FString(TEXT("No senders found for tile '1x1'")));
			TestEqual(TEXT("Warnings"), Warnings.Num(), 0);

			for (const FDisplayClusterConfigurationMediaTiledInputGroup& Group : InputGroups)
			{
				for (const FDisplayClusterConfigurationMediaUniformTileInput& Tile : Group.Tiles)
				{
					TestTrue(TEXT("Every input tile has a media source"), Tile.MediaSource != nullptr && Tile.MediaSource->HasAnyFlags(RF_Transactional));
				}
			}

			for (const FDisplayClusterConfigurationMediaTiledOutputGroup& Group : OutputGroups)
			{
				for (const FDisplayClusterConfigurationMediaUniformTileOutput& Tile : Group.Tiles)
				{
					TestTrue(TEXT("Every output tile has a media output"), Tile.MediaOutput != nullptr && Tile.MediaOutput->HasAnyFlags(RF_Transactional));
				}
			}
		});

		It("produces the pre-refactor local multicast layout", [this]()
		{
			using namespace UE::DisplayClusterConfigurator;

			UDisplayClusterConfigurationData* Config = DialogBlueprint ? DialogBlueprint->GetOrLoadConfig() : nullptr;
			if (Config == nullptr)
			{
				AddError(TEXT("No config"));
				return;
			}

			const TSet<FString> OutputSelection = { TEXT("Node_1"), TEXT("Node_0"), TEXT("Node_2") };
			const TSet<FString> InputSelection = { TEXT("Node_3"), TEXT("Node_1") };

			const MediaTiles::FTileSenders TileSenders = ToDialogGrid(MediaTiles::MakeDefaultTileSenders(*Config, FIntPoint(2, 1), OutputSelection.Array(), MediaTiles::EDistribution::LocalMulticast, false));
			TestEqual(TEXT("Default output mapping"), DescribeTileSenders(TileSenders), FString(TEXT("0,0=Node_0,Node_2 1,0=Node_1")));

			TArray<FDisplayClusterConfigurationMediaTiledInputGroup> InputGroups;
			TArray<FDisplayClusterConfigurationMediaTiledOutputGroup> OutputGroups;
			TArray<FString> Errors;
			TArray<FString> Warnings;
			MediaTiles::BuildICVFXTileGroups(*Config, FIntPoint(2, 1), MediaTiles::EDistribution::LocalMulticast, InputSelection, TileSenders, true, InputGroups, OutputGroups, Errors, Warnings);

			TestEqual(TEXT("Groups"), DescribeGroups(InputGroups, OutputGroups),
				FString(TEXT("IN Node_1: 0,0 | IN Node_3: 0,0 1,0 | OUT Node_0: 0,0 | OUT Node_1: 1,0 | OUT Node_2: 0,0 | OUT -: 1,0")));
			TestEqual(TEXT("Errors"), FString::Join(Errors, TEXT(";")), FString(TEXT("No senders found for tile '1x0' on host '10.0.0.2'")));
			TestEqual(TEXT("Warnings"), Warnings.Num(), 0);
		});
	});

	Describe("Python", [this]()
	{
		It("exposes the Distribution field and its enum", [this]()
		{
			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(
				TEXT("[n for n in ('DisplayClusterMediaTileDistribution',) if not hasattr(__import__('unreal'), n)] + ([] if hasattr(__import__('unreal').DisplayClusterMediaTileSetup(), 'distribution') else ['distribution'])"),
				Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the Python check"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("Nothing is missing"), Result, FString(TEXT("[]")));
			}
		});
	});
}

#endif
