// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintUndoCaptureParticipant.h"

#include "AssetToolsModule.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Factories/BlueprintFactory.h"
#include "GameFramework/Actor.h"
#include "IAssetTools.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FBlueprintUndoCaptureParticipantSpec,
	"AIAssistant.Toolsets.EditorToolset.BlueprintUndoCaptureParticipant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	UE::EditorToolset::FBlueprintUndoCaptureParticipant Participant;
	TStrongObjectPtr<UBlueprint> Blueprint;
	int32 NumCompiles = 0;
	FDelegateHandle CompiledHandle;

	// Creates an actor Blueprint with a static mesh component and counts its compiles from here on.
	UBlueprint* CreateBlueprintWithMeshComponent()
	{
		IAssetTools& AssetTools =
			FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
		Factory->ParentClass = AActor::StaticClass();
		const FString Name = FString::Printf(
			TEXT("BP_BlueprintUndoCaptureParticipantTest_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		UBlueprint* Created = Cast<UBlueprint>(AssetTools.CreateAsset(
			Name, TEXT("/Engine/Transient"), UBlueprint::StaticClass(), Factory));
		if (Created && Created->SimpleConstructionScript)
		{
			USCS_Node* Node = Created->SimpleConstructionScript->CreateNode(
				UStaticMeshComponent::StaticClass(), TEXT("Mesh"));
			Created->SimpleConstructionScript->AddNode(Node);
			FKismetEditorUtilities::CompileBlueprint(Created);
			CompiledHandle = Created->OnCompiled().AddLambda(
				[this](UBlueprint*)
				{
					++NumCompiles;
				});
		}
		return Created;
	}

END_DEFINE_SPEC(FBlueprintUndoCaptureParticipantSpec)

void FBlueprintUndoCaptureParticipantSpec::Define()
{
	BeforeEach([this]()
	{
		NumCompiles = 0;
		Blueprint.Reset(CreateBlueprintWithMeshComponent());
	});

	AfterEach([this]()
	{
		if (Blueprint.IsValid())
		{
			Blueprint->OnCompiled().Remove(CompiledHandle);
			Blueprint->ClearFlags(RF_Public | RF_Standalone);
			Blueprint->MarkAsGarbage();
		}
		Blueprint.Reset();
	});

	Describe(TEXT("IsDerivedEditorState"), [this]()
	{
		It(TEXT("leaves a Blueprint and its component templates unclaimed"), [this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			UActorComponent* Template =
				Blueprint->SimpleConstructionScript->GetAllNodes()[0]->ComponentTemplate;

			TestFalse(TEXT("Blueprint claimed"), Participant.IsDerivedEditorState(*Blueprint));
			TestFalse(TEXT("Template claimed"), Participant.IsDerivedEditorState(*Template));
		});
	});

	Describe(TEXT("PostRollback"), [this]()
	{
		It(TEXT("recompiles the Blueprint of a restored generated class"), [this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			UObject* RestoredAsset = Blueprint->GeneratedClass;

			Participant.PostRollback({RestoredAsset});

			TestEqual(TEXT("Compiles"), NumCompiles, 1);
		});

		It(TEXT("recompiles a restored Blueprint"), [this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			UObject* RestoredAsset = Blueprint.Get();

			Participant.PostRollback({RestoredAsset});

			TestEqual(TEXT("Compiles"), NumCompiles, 1);
		});

		It(TEXT("recompiles a Blueprint once when its class and the Blueprint were both restored"),
			[this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			TArray<UObject*> RestoredAssets = {Blueprint->GeneratedClass, Blueprint.Get()};

			Participant.PostRollback(RestoredAssets);

			TestEqual(TEXT("Compiles"), NumCompiles, 1);
		});

		It(TEXT("leaves a Blueprint that is already garbage alone"), [this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			UObject* RestoredAsset = Blueprint.Get();
			Blueprint->MarkAsGarbage();

			Participant.PostRollback({RestoredAsset});

			TestEqual(TEXT("Compiles"), NumCompiles, 0);
		});

		It(TEXT("keeps objects marked as garbage alive while recompiling"), [this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			UMaterial* Deleted = NewObject<UMaterial>(GetTransientPackage());
			const TWeakObjectPtr<UObject> DeletedRef(Deleted);
			Deleted->MarkAsGarbage();
			UObject* RestoredAsset = Blueprint.Get();

			Participant.PostRollback({RestoredAsset});

			TestEqual(TEXT("Compiles"), NumCompiles, 1);
			TestNotNull(TEXT("Deleted object"), DeletedRef.Get(true));
		});

		It(TEXT("leaves a restored class that no Blueprint generated alone"), [this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			UObject* RestoredAsset = AActor::StaticClass();

			Participant.PostRollback({RestoredAsset});

			TestEqual(TEXT("Compiles"), NumCompiles, 0);
		});

		It(TEXT("leaves a restored asset that is not a Blueprint alone"), [this]()
		{
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>(GetTransientPackage()));
			UObject* RestoredAsset = Material.Get();

			Participant.PostRollback({RestoredAsset});

			TestEqual(TEXT("Compiles"), NumCompiles, 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
