// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterICVFXCameraComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfiguratorEditorSubsystem.h"
#include "DisplayClusterScriptTestFiles.h"
#include "DisplayClusterScriptTestUtils.h"
#include "DisplayClusterTestUtils.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "EditorSubsystem.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::DisplayCluster::Script::Tests::Validation
{
	static FString SeverityToString(EDisplayClusterConfigValidationSeverity Severity)
	{
		return StaticEnum<EDisplayClusterConfigValidationSeverity>()->GetNameStringByValue(static_cast<int64>(Severity));
	}

	static FString MessagesToString(const TArray<FDisplayClusterConfigValidationMessage>& Messages)
	{
		TArray<FString> Lines;
		for (const FDisplayClusterConfigValidationMessage& Message : Messages)
		{
			Lines.Add(FString::Printf(TEXT("[%s] %s (%s)"), *SeverityToString(Message.Severity), *Message.Message, *GetNameSafe(Message.Object)));
		}
		return Lines.IsEmpty() ? FString(TEXT("<none>")) : FString::Join(Lines, TEXT(" | "));
	}
}

BEGIN_DEFINE_SPEC(FValidationScriptSpec, "DisplayCluster.Script.Validation", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

	UDisplayClusterConfiguratorEditorSubsystem* Subsystem = nullptr;
	UDisplayClusterBlueprint* Blueprint = nullptr;
	UDisplayClusterConfigurationCluster* Cluster = nullptr;
	UDisplayClusterConfigurationViewport* Viewport0 = nullptr;
	TArray<FString> TempFiles;

	/** Runs ValidateConfig and checks it adds no transaction */
	TArray<FDisplayClusterConfigValidationMessage> Validate();

	/**
	 * Checks that exactly one message contains ExpectedText, with the expected severity and object (null = any object).
	 * Returns the messages for further checks.
	 */
	TArray<FDisplayClusterConfigValidationMessage> ExpectMessage(const FString& What, const FString& ExpectedText, EDisplayClusterConfigValidationSeverity ExpectedSeverity, const UObject* ExpectedObject);

	/** Adds an ICVFX camera component with tiled media to the asset and returns its template */
	UDisplayClusterICVFXCameraComponent* AddTiledMediaCamera(const FIntPoint& Layout);

END_DEFINE_SPEC(FValidationScriptSpec)

TArray<FDisplayClusterConfigValidationMessage> FValidationScriptSpec::Validate()
{
	if (Subsystem == nullptr)
	{
		return {};
	}

	const int32 NumTransactionsBefore = DisplayClusterScriptTestUtils::GetNumUndoableTransactions();
	TArray<FDisplayClusterConfigValidationMessage> Messages = Subsystem->ValidateConfig(Blueprint);
	TestEqual(TEXT("ValidateConfig adds no transaction"), DisplayClusterScriptTestUtils::GetNumUndoableTransactions(), NumTransactionsBefore);
	return Messages;
}

TArray<FDisplayClusterConfigValidationMessage> FValidationScriptSpec::ExpectMessage(const FString& What, const FString& ExpectedText, EDisplayClusterConfigValidationSeverity ExpectedSeverity, const UObject* ExpectedObject)
{
	using namespace UE::DisplayCluster::Script::Tests::Validation;

	TArray<FDisplayClusterConfigValidationMessage> Messages = Validate();

	TArray<const FDisplayClusterConfigValidationMessage*> Matches;
	for (const FDisplayClusterConfigValidationMessage& Message : Messages)
	{
		if (Message.Message.Contains(ExpectedText))
		{
			Matches.Add(&Message);
		}
	}

	if (!TestEqual(FString::Printf(TEXT("%s: one message contains '%s' (messages: %s)"), *What, *ExpectedText, *MessagesToString(Messages)), Matches.Num(), 1))
	{
		return Messages;
	}

	TestEqual(FString::Printf(TEXT("%s: severity"), *What), SeverityToString(Matches[0]->Severity), SeverityToString(ExpectedSeverity));
	if (ExpectedObject != nullptr)
	{
		TestTrue(FString::Printf(TEXT("%s: the message is about %s, not %s"), *What, *GetNameSafe(ExpectedObject), *GetNameSafe(Matches[0]->Object)), Matches[0]->Object == ExpectedObject);
	}

	return Messages;
}

UDisplayClusterICVFXCameraComponent* FValidationScriptSpec::AddTiledMediaCamera(const FIntPoint& Layout)
{
	USimpleConstructionScript* ConstructionScript = Blueprint ? Blueprint->SimpleConstructionScript.Get() : nullptr;
	USCS_Node* CameraNode = ConstructionScript ? ConstructionScript->CreateNode(UDisplayClusterICVFXCameraComponent::StaticClass(), TEXT("TestICVFXCamera")) : nullptr;
	if (CameraNode == nullptr)
	{
		AddError(TEXT("Couldn't add an ICVFX camera to the test asset"));
		return nullptr;
	}

	ConstructionScript->AddNode(CameraNode);

	UDisplayClusterICVFXCameraComponent* Camera = Cast<UDisplayClusterICVFXCameraComponent>(CameraNode->ComponentTemplate);
	if (Camera == nullptr)
	{
		AddError(TEXT("The ICVFX camera node has no component template"));
		return nullptr;
	}

	FDisplayClusterConfigurationMediaICVFX& Media = Camera->CameraSettings.RenderSettings.Media;
	Media.bEnable = true;
	Media.SplitType = EDisplayClusterConfigurationMediaSplitType::UniformTiles;
	Media.TiledSplitLayout = Layout;

	return Camera;
}

void FValidationScriptSpec::Define()
{
	using namespace UE::DisplayCluster::Script::Tests::Validation;

	BeforeEach([this]()
	{
		Subsystem = GEditor ? GEditor->GetEditorSubsystem<UDisplayClusterConfiguratorEditorSubsystem>() : nullptr;
		Blueprint = DisplayClusterScriptTestUtils::CreateTestConfigAsset(2, 1);

		UDisplayClusterConfigurationData* ConfigData = Blueprint ? Blueprint->GetOrLoadConfig() : nullptr;
		Cluster = ConfigData ? ConfigData->Cluster.Get() : nullptr;

		const UDisplayClusterConfigurationClusterNode* Node0 = Cluster ? Cluster->Nodes.FindRef(TEXT("Node_0")).Get() : nullptr;
		Viewport0 = Node0 ? Node0->Viewports.FindRef(TEXT("VP_0")).Get() : nullptr;

		if (Subsystem == nullptr || Viewport0 == nullptr)
		{
			AddError(TEXT("The subsystem or the test asset (Node_0 with VP_0) is missing"));
		}
	});

	AfterEach([this]()
	{
		DisplayClusterScriptTestUtils::ResetTransactions();

		if (Blueprint)
		{
			DisplayClusterTestUtils::CleanUpAssetAndPackage(Blueprint);
			Blueprint = nullptr;
		}

		Cluster = nullptr;
		Viewport0 = nullptr;
		DisplayClusterScriptTestFiles::DeleteTestFiles(TempFiles);
	});

	Describe("ValidateConfig", [this]()
	{
		It("returns no messages for a valid asset", [this]()
		{
			if (Viewport0 == nullptr)
			{
				return;
			}

			const TArray<FDisplayClusterConfigValidationMessage> Messages = Validate();
			TestTrue(FString::Printf(TEXT("A valid asset has no messages (messages: %s)"), *MessagesToString(Messages)), Messages.IsEmpty());
		});

		It("raises for a null asset", [this]()
		{
			if (Subsystem == nullptr)
			{
				return;
			}

			DisplayClusterScriptTestUtils::FScriptCallParams Params(Subsystem, TEXT("ValidateConfig"));
			FString Error;
			TestTrue(TEXT("ValidateConfig with a null asset raises"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));
			TestTrue(TEXT("The error names the null asset"), Error.Contains(TEXT("Blueprint is null")));
		});

		It("reports viewports with the same name (existing rule)", [this]()
		{
			UDisplayClusterConfigurationClusterNode* Node1 = Cluster ? Cluster->Nodes.FindRef(TEXT("Node_1")).Get() : nullptr;
			if (Viewport0 == nullptr || Node1 == nullptr)
			{
				AddError(TEXT("The test asset has no Node_1"));
				return;
			}

			// A second viewport object named VP_0, on another node
			UDisplayClusterConfigurationViewport* Duplicate = NewObject<UDisplayClusterConfigurationViewport>(Node1, Viewport0->GetFName(), RF_Transactional | RF_ArchetypeObject | RF_Public);
			Node1->Viewports.Add(TEXT("VP_Duplicate"), Duplicate);

			const TArray<FDisplayClusterConfigValidationMessage> Messages = ExpectMessage(TEXT("Duplicate viewport name"), TEXT("uses the same name as viewport"), EDisplayClusterConfigValidationSeverity::Error, nullptr);
			const FDisplayClusterConfigValidationMessage* Match = Messages.FindByPredicate([](const FDisplayClusterConfigValidationMessage& Message)
				{
					return Message.Message.Contains(TEXT("uses the same name as viewport"));
				});
			TestTrue(TEXT("The message is about one of the two viewports"), Match != nullptr && (Match->Object == Duplicate || Match->Object == Viewport0));
		});

		It("reports an unknown primary node (existing rule)", [this]()
		{
			if (Cluster == nullptr)
			{
				return;
			}

			Cluster->PrimaryNode.Id = TEXT("NoSuchNode");
			ExpectMessage(TEXT("Unknown primary node"), TEXT("NoSuchNode"), EDisplayClusterConfigValidationSeverity::Error, nullptr);
		});

		It("reports an unknown projection policy type as an error on the viewport", [this]()
		{
			if (Viewport0 == nullptr)
			{
				return;
			}

			Viewport0->ProjectionPolicy.Type = TEXT("nonsense");
			ExpectMessage(TEXT("Unknown projection type"), TEXT("'nonsense'"), EDisplayClusterConfigValidationSeverity::Error, Viewport0);
		});

		It("reports the deprecated 'simple' type as a warning, and a missing screen as an error", [this]()
		{
			if (Viewport0 == nullptr)
			{
				return;
			}

			Viewport0->ProjectionPolicy.Type = TEXT("simple");
			ExpectMessage(TEXT("Simple projection type"), TEXT("deprecated 'simple'"), EDisplayClusterConfigValidationSeverity::Warning, Viewport0);

			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("screen"), TEXT("NoSuchScreen"));
			ExpectMessage(TEXT("Simple policy screen"), TEXT("NoSuchScreen"), EDisplayClusterConfigValidationSeverity::Error, Viewport0);
		});

		It("reports a mesh component that doesn't exist, and accepts one that does", [this]()
		{
			if (Viewport0 == nullptr || Blueprint == nullptr || Blueprint->SimpleConstructionScript == nullptr)
			{
				return;
			}

			Viewport0->ProjectionPolicy.Type = TEXT("mesh");
			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("mesh_component"), TEXT("NoSuchMesh"));
			ExpectMessage(TEXT("Missing mesh component"), TEXT("NoSuchMesh"), EDisplayClusterConfigValidationSeverity::Error, Viewport0);

			// A camera component added in the Blueprint, used as the mesh_component name
			USCS_Node* ComponentNode = Blueprint->SimpleConstructionScript->CreateNode(UDisplayClusterICVFXCameraComponent::StaticClass(), TEXT("ExistingComponent"));
			if (ComponentNode == nullptr)
			{
				AddError(TEXT("Couldn't add a component to the test asset"));
				return;
			}
			Blueprint->SimpleConstructionScript->AddNode(ComponentNode);

			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("mesh_component"), TEXT("ExistingComponent"));
			const TArray<FDisplayClusterConfigValidationMessage> Messages = Validate();
			TestTrue(FString::Printf(TEXT("An existing component isn't reported (messages: %s)"), *MessagesToString(Messages)),
				!Messages.ContainsByPredicate([](const FDisplayClusterConfigValidationMessage& Message) { return Message.Message.Contains(TEXT("ExistingComponent")); }));
		});

		It("warns about a missing MPCDI file, reports a region that isn't in the file, and accepts a valid region", [this]()
		{
			if (Viewport0 == nullptr)
			{
				return;
			}

			const FString MissingFile = DisplayClusterScriptTestFiles::MakeTempFilePath(TEXT("MissingWarp"), TEXT("mpcdi"));
			Viewport0->ProjectionPolicy.Type = TEXT("mpcdi");
			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("file"), MissingFile);
			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("buffer"), DisplayClusterScriptTestFiles::MPCDIBufferId);
			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("region"), DisplayClusterScriptTestFiles::MPCDIRegionIds[0]);
			ExpectMessage(TEXT("Missing MPCDI file"), TEXT("doesn't exist on this machine"), EDisplayClusterConfigValidationSeverity::Warning, Viewport0);

			const FString MPCDIFile = DisplayClusterScriptTestFiles::WriteTestMPCDIFile(TEXT("ValidateWarp"));
			if (MPCDIFile.IsEmpty())
			{
				AddError(TEXT("The test MPCDI file couldn't be written"));
				return;
			}
			TempFiles.Add(MPCDIFile);

			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("file"), MPCDIFile);
			const TArray<FDisplayClusterConfigValidationMessage> ValidMessages = Validate();
			TestTrue(FString::Printf(TEXT("A region of the file isn't reported (messages: %s)"), *MessagesToString(ValidMessages)), ValidMessages.IsEmpty());

			Viewport0->ProjectionPolicy.Parameters.Add(TEXT("region"), TEXT("NoSuchRegion"));
			ExpectMessage(TEXT("MPCDI region not in the file"), TEXT("NoSuchRegion"), EDisplayClusterConfigValidationSeverity::Error, Viewport0);
		});

		It("reports failover lists that name unknown nodes", [this]()
		{
			if (Cluster == nullptr)
			{
				return;
			}

			Cluster->Failover.PrimaryBackups.ItemNames = { TEXT("Node_1"), TEXT("NoSuchNode") };
			ExpectMessage(TEXT("Unknown failover backup"), TEXT("'NoSuchNode'"), EDisplayClusterConfigValidationSeverity::Error, Cluster);

			Cluster->Failover.PrimaryBackups.ItemNames.Reset();
			Cluster->Failover.CriticalNodes.ItemNames = { TEXT("NoSuchCriticalNode") };
			ExpectMessage(TEXT("Unknown critical node"), TEXT("'NoSuchCriticalNode'"), EDisplayClusterConfigValidationSeverity::Error, Cluster);
		});

		It("reports a port below 1024 and ports used twice", [this]()
		{
			if (Cluster == nullptr)
			{
				return;
			}

			Cluster->PrimaryNode.Ports.ClusterSync = 80;
			ExpectMessage(TEXT("Port 80"), TEXT("range 1024-65535"), EDisplayClusterConfigValidationSeverity::Error, Cluster);

			Cluster->PrimaryNode.Ports.ClusterSync = 41001;
			Cluster->PrimaryNode.Ports.ClusterEventsJson = 41001;
			ExpectMessage(TEXT("Duplicate ports"), TEXT("both use port 41001"), EDisplayClusterConfigValidationSeverity::Error, Cluster);
		});

		It("warns about sync policy types that aren't built in", [this]()
		{
			if (Cluster == nullptr)
			{
				return;
			}

			Cluster->Sync.RenderSyncPolicy.Type = TEXT("nvidia_pb");
			const TArray<FDisplayClusterConfigValidationMessage> BuiltInMessages = Validate();
			TestTrue(FString::Printf(TEXT("A built-in type the editor doesn't list isn't reported (messages: %s)"), *MessagesToString(BuiltInMessages)), BuiltInMessages.IsEmpty());

			Cluster->Sync.RenderSyncPolicy.Type = TEXT("NoSuchSyncPolicy");
			ExpectMessage(TEXT("Unknown render sync type"), TEXT("'NoSuchSyncPolicy'"), EDisplayClusterConfigValidationSeverity::Warning, Cluster);
		});

		It("reports a media tile layout outside 1-4 x 1-4 (existing rule)", [this]()
		{
			UDisplayClusterICVFXCameraComponent* Camera = AddTiledMediaCamera(FIntPoint(7, 1));
			if (Camera == nullptr)
			{
				return;
			}

			ExpectMessage(TEXT("Tile layout 7x1"), TEXT("invalid tiles layout"), EDisplayClusterConfigValidationSeverity::Warning, Camera);
		});

		It("reports a media tile outside its layout (existing rule)", [this]()
		{
			UDisplayClusterICVFXCameraComponent* Camera = AddTiledMediaCamera(FIntPoint(2, 2));
			if (Camera == nullptr)
			{
				return;
			}

			FDisplayClusterConfigurationMediaTiledOutputGroup& Group = Camera->CameraSettings.RenderSettings.Media.TiledMediaOutputGroups.AddDefaulted_GetRef();
			Group.ClusterNodes.ItemNames = { TEXT("Node_0") };
			Group.Tiles.AddDefaulted_GetRef().Position = FIntPoint(5, 0);

			ExpectMessage(TEXT("Tile 5,0 in a 2x2 layout"), TEXT("invalid tile (#0) coordinate"), EDisplayClusterConfigValidationSeverity::Warning, Camera);
		});
	});

	Describe("Data validation", [this]()
	{
		It("reports the config errors through EditorValidatorSubsystem", [this]()
		{
			if (Viewport0 == nullptr || GEditor == nullptr)
			{
				return;
			}

			Viewport0->ProjectionPolicy.Type = TEXT("nonsense");

			// Called through reflection, so the tests don't link the DataValidation plugin
			UClass* ValidatorSubsystemClass = FindObject<UClass>(nullptr, TEXT("/Script/DataValidation.EditorValidatorSubsystem"));
			UEditorSubsystem* ValidatorSubsystem = ValidatorSubsystemClass ? GEditor->GetEditorSubsystemBase(ValidatorSubsystemClass) : nullptr;
			if (ValidatorSubsystem == nullptr)
			{
				AddError(TEXT("EditorValidatorSubsystem doesn't exist (is the DataValidation plugin enabled?)"));
				return;
			}

			DisplayClusterScriptTestUtils::FScriptCallParams Params(ValidatorSubsystem, TEXT("IsObjectValid"));
			Params.Set<UObject*>(TEXT("InObject"), Blueprint);
			Params.Set<uint8>(TEXT("InValidationUsecase"), static_cast<uint8>(EDataValidationUsecase::Script));

			FString Error;
			TestFalse(TEXT("IsObjectValid doesn't raise"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));

			const TArray<FText>* ValidationErrors = Params.Find<TArray<FText>>(TEXT("ValidationErrors"));
			if (ValidationErrors == nullptr)
			{
				AddError(TEXT("IsObjectValid has no ValidationErrors parameter"));
				return;
			}

			TArray<FString> ErrorStrings;
			for (const FText& ValidationError : *ValidationErrors)
			{
				ErrorStrings.Add(ValidationError.ToString());
			}

			TestTrue(FString::Printf(TEXT("The unknown projection type is a data validation error (errors: %s)"), *FString::Join(ErrorStrings, TEXT(" | "))),
				ErrorStrings.ContainsByPredicate([](const FString& ErrorString) { return ErrorString.Contains(TEXT("'nonsense'")); }));
		});
	});

	Describe("GetProjectionPolicyTypes", [this]()
	{
		It("lists the registered projection policy types", [this]()
		{
			UClass* ProjectionLibraryClass = FindObject<UClass>(nullptr, TEXT("/Script/DisplayClusterProjection.DisplayClusterProjectionBlueprintLib"));
			UObject* ProjectionLibrary = ProjectionLibraryClass ? ProjectionLibraryClass->GetDefaultObject() : nullptr;
			if (ProjectionLibrary == nullptr)
			{
				AddError(TEXT("UDisplayClusterProjectionBlueprintLib doesn't exist"));
				return;
			}

			// The library class isn't exported, so the test calls it as a script would
			DisplayClusterScriptTestUtils::FScriptCallParams Params(ProjectionLibrary, TEXT("GetProjectionPolicyTypes"));
			FString Error;
			TestFalse(TEXT("GetProjectionPolicyTypes doesn't raise"), DisplayClusterScriptTestUtils::CallAndCaptureScriptError(Params, Error));

			const TArray<FString>* Types = Params.Find<TArray<FString>>(TEXT("ReturnValue"));
			if (Types == nullptr)
			{
				AddError(TEXT("GetProjectionPolicyTypes has no return value"));
				return;
			}

			for (const TCHAR* ExpectedType : { TEXT("mesh"), TEXT("mpcdi"), TEXT("camera") })
			{
				TestTrue(FString::Printf(TEXT("'%s' is listed (types: %s)"), ExpectedType, *FString::Join(*Types, TEXT(", "))), Types->Contains(ExpectedType));
			}
		});
	});
}

#endif
