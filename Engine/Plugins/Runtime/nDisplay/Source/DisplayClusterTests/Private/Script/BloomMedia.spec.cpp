// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Bloom.h"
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
#include "Templates/SubclassOf.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::BloomMediaTests
{
	/** Media initializer for UFileMediaSource/UFileMediaOutput that records the owner each object was set up for. */
	class FFakeMediaInitializer : public IDisplayClusterModularFeatureMediaInitializer
	{
	public:
		/** What GetSupportedMediaPropagationTypes reports. */
		EMediaStreamPropagationType PropagationTypes = EMediaStreamPropagationType::Multicast;

		/** The owner of the last call for each media object. */
		TMap<const UObject*, FMediaObjectOwnerInfo> Owners;

		static bool IsSupported(const UObject* MediaObject)
		{
			return MediaObject && (MediaObject->IsA<UFileMediaSource>() || MediaObject->IsA<UFileMediaOutput>());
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
			Owners.Add(MediaObject, OwnerInfo);
		}

		virtual void InitializeMediaObjectForFullFrame(UObject* MediaObject, const FMediaObjectOwnerInfo& OwnerInfo) override
		{
			Owners.Add(MediaObject, OwnerInfo);
		}
		//~ End IDisplayClusterModularFeatureMediaInitializer
	};

	const TCHAR* const CameraName = TEXT("ICVFXCamera_A");

	/** Node_0 and Node_1 share this host; Node_2 has its own. */
	const TCHAR* const SharedHost = TEXT("10.0.0.1");
	const TCHAR* const OtherHost = TEXT("10.0.0.2");
}

BEGIN_DEFINE_SPEC(FBloomMediaScriptSpec, "DisplayCluster.Script.BloomMedia", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* Blueprint = nullptr;
	UWorld* World = nullptr;
	ADisplayClusterRootActor* Stage = nullptr;
	UDisplayClusterConfiguratorEditorSubsystem* Subsystem = nullptr;
	TSharedPtr<UE::DisplayCluster::Script::BloomMediaTests::FFakeMediaInitializer> Initializer;
	bool bInitializerRegistered = false;
	bool bPreviousAutoInitialization = true;

	void RegisterInitializer();
	void UnregisterInitializer();
	void SetAutoInitialization(bool bEnabled);

	UDisplayClusterConfigurationData* GetAssetConfig() const;
	UDisplayClusterConfigurationData* GetStageConfig() const;

	/** "OUT <nodes> <class> | IN <nodes> <class>" for the bloom map's media groups of Config. */
	static FString DescribeBloomMedia(const UDisplayClusterConfigurationData* Config);

	/** Calls ConfigureBloomMedia through a script frame and checks that it raises with ExpectedText, records no transaction and changes nothing. */
	void ExpectConfigureRaises(UDisplayClusterBlueprint* InBlueprint, UClass* OutputClass, UClass* SourceClass,
		const TArray<FString>& MapNodeIds, const TArray<FString>& RenderNodeIds, const FString& ExpectedText);

END_DEFINE_SPEC(FBloomMediaScriptSpec)

void FBloomMediaScriptSpec::RegisterInitializer()
{
	if (Initializer.IsValid() && !bInitializerRegistered)
	{
		IModularFeatures::Get().RegisterModularFeature(IDisplayClusterModularFeatureMediaInitializer::ModularFeatureName, Initializer.Get());
		bInitializerRegistered = true;
	}
}

void FBloomMediaScriptSpec::UnregisterInitializer()
{
	if (Initializer.IsValid() && bInitializerRegistered)
	{
		IModularFeatures::Get().UnregisterModularFeature(IDisplayClusterModularFeatureMediaInitializer::ModularFeatureName, Initializer.Get());
		bInitializerRegistered = false;
	}
}

void FBloomMediaScriptSpec::SetAutoInitialization(bool bEnabled)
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

UDisplayClusterConfigurationData* FBloomMediaScriptSpec::GetAssetConfig() const
{
	return Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
}

UDisplayClusterConfigurationData* FBloomMediaScriptSpec::GetStageConfig() const
{
	return Stage ? Stage->GetConfigData() : nullptr;
}

FString FBloomMediaScriptSpec::DescribeBloomMedia(const UDisplayClusterConfigurationData* Config)
{
	if (Config == nullptr)
	{
		return TEXT("<no config>");
	}

	TArray<FString> Parts;
	const FDisplayClusterConfiguration_BloomSettings& BloomSettings = Config->StageSettings.BloomSettings;
	for (const FDisplayClusterConfigurationMediaOutputGroup& Group : BloomSettings.MediaOutputGroups)
	{
		Parts.Add(FString::Printf(TEXT("OUT %s %s"), *FString::Join(Group.ClusterNodes.ItemNames, TEXT(",")), *GetNameSafe(Group.MediaOutput ? Group.MediaOutput->GetClass() : nullptr)));
	}
	for (const FDisplayClusterConfigurationMediaInputGroup& Group : BloomSettings.MediaInputGroups)
	{
		Parts.Add(FString::Printf(TEXT("IN %s %s"), *FString::Join(Group.ClusterNodes.ItemNames, TEXT(",")), *GetNameSafe(Group.MediaSource ? Group.MediaSource->GetClass() : nullptr)));
	}

	return FString::Join(Parts, TEXT(" | "));
}

void FBloomMediaScriptSpec::ExpectConfigureRaises(UDisplayClusterBlueprint* InBlueprint, UClass* OutputClass, UClass* SourceClass,
	const TArray<FString>& MapNodeIds, const TArray<FString>& RenderNodeIds, const FString& ExpectedText)
{
	if (Subsystem == nullptr)
	{
		AddError(TEXT("No subsystem"));
		return;
	}

	const FString MediaBefore = DescribeBloomMedia(GetAssetConfig());

	DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("ConfigureBloomMedia"));
	Params.Set<UDisplayClusterBlueprint*>(TEXT("Blueprint"), InBlueprint);
	Params.Set<TSubclassOf<UMediaOutput>>(TEXT("MediaOutputClass"), TSubclassOf<UMediaOutput>(OutputClass));
	Params.Set<TSubclassOf<UMediaSource>>(TEXT("MediaSourceClass"), TSubclassOf<UMediaSource>(SourceClass));
	Params.Set<TArray<FString>>(TEXT("MapNodeIds"), MapNodeIds);
	Params.Set<TArray<FString>>(TEXT("RenderNodeIds"), RenderNodeIds);

	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();

	FString Error;
	const bool bRaised = DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error);
	TestTrue(FString::Printf(TEXT("Raises (%s)"), *ExpectedText), bRaised);
	TestTrue(FString::Printf(TEXT("The error '%s' mentions '%s'"), *Error, *ExpectedText), Error.Contains(ExpectedText));
	TestEqual(FString::Printf(TEXT("No transaction is recorded (%s)"), *ExpectedText), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
	TestEqual(FString::Printf(TEXT("The bloom media are unchanged (%s)"), *ExpectedText), DescribeBloomMedia(GetAssetConfig()), MediaBefore);
}

void FBloomMediaScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::BloomMediaTests;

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

		// Node_0 is headless: the dialog's starting choice makes it the map node and the others render nodes
		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(3, 1);
		UDisplayClusterConfigurationData* Config = GetAssetConfig();
		if (Config == nullptr || Config->Cluster == nullptr || Config->Cluster->Nodes.Num() != 3)
		{
			AddError(TEXT("Couldn't create the test asset"));
			return;
		}

		const TCHAR* const Hosts[] = { SharedHost, SharedHost, OtherHost };
		for (int32 NodeIndex = 0; NodeIndex < 3; ++NodeIndex)
		{
			UDisplayClusterConfigurationClusterNode* Node = Config->Cluster->Nodes.FindRef(FString::Printf(TEXT("Node_%d"), NodeIndex));
			if (Node == nullptr)
			{
				AddError(TEXT("The test asset is missing a node"));
				return;
			}

			Node->Host = Hosts[NodeIndex];
			Node->bRenderHeadless = NodeIndex == 0;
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

	Describe("ConfigureBloomMedia", [this]()
	{
		It("sets up one map node sending to the render nodes in one undoable transaction, and the placed stage follows", [this]()
		{
			if (Subsystem == nullptr || Stage == nullptr || !Initializer.IsValid())
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			const FString Expected = TEXT("OUT Node_0 FileMediaOutput | IN Node_1,Node_2 FileMediaSource");

			DisplayClusterScriptTestUtils::ExpectUndoRedo(*this,
				[this]()
				{
					Subsystem->ConfigureBloomMedia(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("node_1"), TEXT("Node_2") });
				},
				[this]()
				{
					TestEqual(TEXT("Before (and after undo) the asset has no bloom media"), DescribeBloomMedia(GetAssetConfig()), FString());
					TestEqual(TEXT("Before (and after undo) the stage has no bloom media"), DescribeBloomMedia(GetStageConfig()), FString());
				},
				[this, &Expected]()
				{
					TestEqual(TEXT("The asset has one output group for the map node and one input group for the render nodes"), DescribeBloomMedia(GetAssetConfig()), Expected);
					TestEqual(TEXT("The placed stage has the same groups"), DescribeBloomMedia(GetStageConfig()), Expected);
				});

			const UDisplayClusterConfigurationData* Config = GetAssetConfig();
			const FDisplayClusterConfiguration_BloomSettings& BloomSettings = Config->StageSettings.BloomSettings;
			if (BloomSettings.MediaOutputGroups.Num() != 1 || BloomSettings.MediaInputGroups.Num() != 1)
			{
				AddError(TEXT("The groups are missing after redo"));
				return;
			}

			const UMediaOutput* Output = BloomSettings.MediaOutputGroups[0].MediaOutput;
			const UMediaSource* Source = BloomSettings.MediaInputGroups[0].MediaSource;
			TestTrue(TEXT("The media objects belong to the asset's config"), Output && Source && Output->GetOuter() == Config && Source->GetOuter() == Config);
			TestFalse(TEXT("Seamless bloom isn't turned on"), BloomSettings.bEnabled);

			const FMediaObjectOwnerInfo* OutputOwner = Initializer->Owners.Find(Output);
			const FMediaObjectOwnerInfo* SourceOwner = Initializer->Owners.Find(Source);
			TestTrue(TEXT("Both media objects were set up for the bloom map"),
				OutputOwner && SourceOwner
				&& OutputOwner->OwnerType == FMediaObjectOwnerInfo::EMediaObjectOwnerType::BloomMap && OutputOwner->OwnerName == TEXT("BloomMap")
				&& SourceOwner->OwnerType == FMediaObjectOwnerInfo::EMediaObjectOwnerType::BloomMap && SourceOwner->OwnerName == TEXT("BloomMap"));

			TestTrue(TEXT("The transaction contains the placed stage's config"), DisplayClusterScriptTestUtils::LastTransactionContainsNonTemplateConfigObject(GetStageConfig()));
		});

		It("uses the dialog's starting choice when both node lists are empty", [this]()
		{
			if (Subsystem == nullptr)
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			Subsystem->ConfigureBloomMedia(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), {}, {});
			TestEqual(TEXT("The headless node is the map node and the others are render nodes"), DescribeBloomMedia(GetAssetConfig()),
				FString(TEXT("OUT Node_0 FileMediaOutput | IN Node_1,Node_2 FileMediaSource")));

			// A second call with empty lists keeps the nodes of the current setup
			Subsystem->ConfigureBloomMedia(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_1") }, { TEXT("Node_2") });
			Subsystem->ConfigureBloomMedia(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), {}, {});
			TestEqual(TEXT("Empty lists keep the current map and render nodes"), DescribeBloomMedia(GetAssetConfig()),
				FString(TEXT("OUT Node_1 FileMediaOutput | IN Node_2 FileMediaSource")));
		});

		It("accepts local media with one map node on each host with render nodes", [this]()
		{
			if (Subsystem == nullptr || !Initializer.IsValid())
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			Initializer->PropagationTypes = EMediaStreamPropagationType::LocalMulticast;
			Subsystem->ConfigureBloomMedia(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1") });
			TestEqual(TEXT("The map node on the render node's host sends to it"), DescribeBloomMedia(GetAssetConfig()),
				FString(TEXT("OUT Node_0 FileMediaOutput | IN Node_1 FileMediaSource")));
		});

		Describe("raises", [this]()
		{
			It("for a null asset", [this]()
			{
				ExpectConfigureRaises(nullptr, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1") }, TEXT("Blueprint is null"));
			});

			It("for a missing or abstract class", [this]()
			{
				ExpectConfigureRaises(Blueprint, nullptr, UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1") }, TEXT("MediaOutputClass"));
				ExpectConfigureRaises(Blueprint, UMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1") }, TEXT("MediaOutputClass"));
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), nullptr, { TEXT("Node_0") }, { TEXT("Node_1") }, TEXT("MediaSourceClass"));
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1") }, TEXT("MediaSourceClass"));
			});

			It("for an unknown node", [this]()
			{
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_9") }, { TEXT("Node_1") }, TEXT("MapNodeIds has 'Node_9'"));
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_9") }, TEXT("RenderNodeIds has 'Node_9'"));
			});

			It("for media that don't work together", [this]()
			{
				UnregisterInitializer();
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1") },
					TEXT("Pick a media output and source that work together"));
			});

			It("for an empty node list", [this]()
			{
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), {}, { TEXT("Node_1") }, TEXT("Pick at least one map node."));
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, {}, TEXT("Pick at least one render node."));
			});

			It("for a node in both lists", [this]()
			{
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0"), TEXT("Node_1") }, { TEXT("Node_1") },
					TEXT("A node is either a map node or a render node: Node_1."));
			});

			It("for network media with more than one map node", [this]()
			{
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0"), TEXT("Node_1") }, { TEXT("Node_2") },
					TEXT("Network media needs one map node"));
			});

			It("for local media that leaves a host with render nodes without exactly one map node", [this]()
			{
				if (!Initializer.IsValid())
				{
					AddError(TEXT("Test setup failed"));
					return;
				}

				Initializer->PropagationTypes = EMediaStreamPropagationType::LocalMulticast;
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1"), TEXT("Node_2") },
					FString::Printf(TEXT("These hosts have render nodes but no map node: %s."), OtherHost));
				ExpectConfigureRaises(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0"), TEXT("Node_1") }, { TEXT("Node_2") },
					FString::Printf(TEXT("These hosts have render nodes but no map node: %s."), OtherHost));
			});
		});
	});

	Describe("InitializeMediaObjects", [this]()
	{
		It("sets up the stage's and each ICVFX camera's bloom map media for their bloom map", [this]()
		{
			if (Subsystem == nullptr || !Initializer.IsValid() || Blueprint == nullptr || Blueprint->SimpleConstructionScript == nullptr)
			{
				AddError(TEXT("Test setup failed"));
				return;
			}

			Subsystem->ConfigureBloomMedia(Blueprint, UFileMediaOutput::StaticClass(), UFileMediaSource::StaticClass(), { TEXT("Node_0") }, { TEXT("Node_1") });

			// A camera with bloom map media of its own
			USCS_Node* CameraNode = Blueprint->SimpleConstructionScript->CreateNode(UDisplayClusterICVFXCameraComponent::StaticClass(), FName(CameraName));
			UDisplayClusterICVFXCameraComponent* Camera = CameraNode ? Cast<UDisplayClusterICVFXCameraComponent>(CameraNode->ComponentTemplate) : nullptr;
			if (Camera == nullptr)
			{
				AddError(TEXT("Couldn't add the ICVFX camera"));
				return;
			}
			Blueprint->SimpleConstructionScript->AddNode(CameraNode);

			FDisplayClusterConfiguration_BloomCameraMap& CameraMap = Camera->CameraSettings.RenderSettings.BloomMap;
			FDisplayClusterConfigurationMediaOutputGroup& CameraOutputGroup = CameraMap.MediaOutputGroups.AddDefaulted_GetRef();
			CameraOutputGroup.ClusterNodes.ItemNames = { TEXT("Node_0") };
			CameraOutputGroup.MediaOutput = NewObject<UFileMediaOutput>(Camera);
			FDisplayClusterConfigurationMediaInputGroup& CameraInputGroup = CameraMap.MediaInputGroups.AddDefaulted_GetRef();
			CameraInputGroup.ClusterNodes.ItemNames = { TEXT("Node_1") };
			CameraInputGroup.MediaSource = NewObject<UFileMediaSource>(Camera);

			Initializer->Owners.Reset();
			Subsystem->InitializeMediaObjects(Blueprint);

			const FDisplayClusterConfiguration_BloomSettings& BloomSettings = GetAssetConfig()->StageSettings.BloomSettings;
			const UObject* StageMapObjects[] = { BloomSettings.MediaOutputGroups[0].MediaOutput, BloomSettings.MediaInputGroups[0].MediaSource };
			for (const UObject* MediaObject : StageMapObjects)
			{
				const FMediaObjectOwnerInfo* Owner = Initializer->Owners.Find(MediaObject);
				TestTrue(TEXT("The stage's bloom map media were set up for the stage's bloom map"),
					Owner && Owner->OwnerType == FMediaObjectOwnerInfo::EMediaObjectOwnerType::BloomMap && Owner->OwnerName == TEXT("BloomMap") && Owner->OwnerUniqueIdx == 0);
			}

			const UObject* CameraMapObjects[] = { CameraOutputGroup.MediaOutput, CameraInputGroup.MediaSource };
			for (const UObject* MediaObject : CameraMapObjects)
			{
				const FMediaObjectOwnerInfo* Owner = Initializer->Owners.Find(MediaObject);
				TestTrue(TEXT("The camera's bloom map media were set up for the camera's bloom map"),
					Owner && Owner->OwnerType == FMediaObjectOwnerInfo::EMediaObjectOwnerType::BloomMap
					&& Owner->OwnerName == FString::Printf(TEXT("BloomMap_%s"), CameraName) && Owner->OwnerUniqueIdx == 1);
			}
		});
	});

	Describe("Python", [this]()
	{
		It("exposes configure_bloom_media", [this]()
		{
			FString Result;
			bool bPythonAvailable = false;
			const bool bSucceeded = DisplayClusterScriptTestUtils::EvaluatePython(
				TEXT("hasattr(__import__('unreal').DisplayClusterConfiguratorEditorSubsystem, 'configure_bloom_media')"), Result, bPythonAvailable);
			if (!bPythonAvailable)
			{
				AddWarning(TEXT("Python isn't available; skipped the Python exposure check"));
				return;
			}

			if (TestTrue(TEXT("The Python check ran"), bSucceeded))
			{
				TestEqual(TEXT("configure_bloom_media is exposed"), Result, FString(TEXT("True")));
			}
		});
	});
}

#endif
