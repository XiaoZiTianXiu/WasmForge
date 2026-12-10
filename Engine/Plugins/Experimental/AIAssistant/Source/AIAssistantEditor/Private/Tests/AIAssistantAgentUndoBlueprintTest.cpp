// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResultEditor/TransactionBufferOverride.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Features/IModularFeatures.h"
#include "GameFramework/Actor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Templates/UniquePtr.h"
#include "ToolsetRegistry/UndoCaptureParticipant.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "AIAssistantAgentUndoManager.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	BEGIN_DEFINE_SPEC(
		FAIAssistantAgentUndoBlueprintSpec,
		"AIAssistant.Assistant.AgentUndoBlueprint",
		AIAssistantTest::Flags)
		TUniquePtr<FAgentUndoManager> Manager;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<UBlueprint> Blueprint;
		TStrongObjectPtr<UStaticMesh> OriginalMesh;
		TStrongObjectPtr<UStaticMesh> EditedMesh;
		int32 CompileCount = 0;
		FDelegateHandle CompiledHandle;

		UStaticMeshComponent* FindMeshTemplate() const
		{
			if (!Blueprint.IsValid() || !Blueprint->SimpleConstructionScript)
			{
				return nullptr;
			}
			for (const USCS_Node* Node : Blueprint->SimpleConstructionScript->GetAllNodes())
			{
				if (UStaticMeshComponent* Template =
					Cast<UStaticMeshComponent>(Node->ComponentTemplate))
				{
					return Template;
				}
			}
			return nullptr;
		}
	END_DEFINE_SPEC(FAIAssistantAgentUndoBlueprintSpec)

	void FAIAssistantAgentUndoBlueprintSpec::Define()
	{
		BeforeEach([this]
		{
			// The Blueprint is recompiled after a rollback by the undo capture participant the
			// editor toolset registers.
			TestTrue(
				TEXT("UndoCaptureParticipantRegistered"),
				IModularFeatures::Get().IsModularFeatureAvailable(
					UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName));
			Manager = MakeUnique<FAgentUndoManager>();
			Package.Reset(CreatePackage(TEXT("/Temp/AIAssistantAgentUndoBlueprintSpec")));

			OriginalMesh.Reset(
				LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			EditedMesh.Reset(
				LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
			TestNotNull(TEXT("OriginalMesh"), OriginalMesh.Get());
			TestNotNull(TEXT("EditedMesh"), EditedMesh.Get());

			Blueprint.Reset(FKismetEditorUtilities::CreateBlueprint(
				AActor::StaticClass(), Package.Get(), TEXT("AgentUndoSpecBlueprint"),
				BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
			if (TestNotNull(TEXT("Blueprint"), Blueprint.Get()))
			{
				USCS_Node* Node = Blueprint->SimpleConstructionScript->CreateNode(
					UStaticMeshComponent::StaticClass(), TEXT("Mesh"));
				Blueprint->SimpleConstructionScript->AddNode(Node);
				CastChecked<UStaticMeshComponent>(Node->ComponentTemplate)
					->SetStaticMesh(OriginalMesh.Get());
				FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());

				CompileCount = 0;
				CompiledHandle = Blueprint->OnCompiled().AddLambda([this](UBlueprint*)
				{
					++CompileCount;
				});
			}
		});

		AfterEach([this]
		{
			Manager.Reset();
			if (Blueprint.IsValid())
			{
				Blueprint->OnCompiled().Remove(CompiledHandle);
				Blueprint->ClearFlags(RF_Public | RF_Standalone);
				Blueprint->MarkAsGarbage();
			}
			Blueprint.Reset();
			EditedMesh.Reset();
			OriginalMesh.Reset();
			Package->MarkAsGarbage();
			Package.Reset();
		});

		Describe(
			TEXT("UndoAllEntries after a call changed a component template of a Blueprint"),
			[this]
		{
			It(TEXT("restores the template and recompiles the Blueprint"), [this]
			{
				UStaticMeshComponent* Template = FindMeshTemplate();
				if (!TestNotNull(TEXT("Template"), Template))
				{
					return;
				}

				const FString ConversationId = TEXT("conv-1");
				const FString CallId = TEXT("conv-1-call");
				if (!TestTrue(
					TEXT("BeginToolCall"),
					Manager->BeginToolCall(CallId, ConversationId, TEXT("test-tool")).HasValue()))
				{
					return;
				}
				{
					// The capture step a tool call's span installs.
					const UE::AsyncFunctionResult::FTransactionBufferOverride Span(
						Manager->GetCaptureBuffer(CallId).Get());
					Template->Modify();
					Template->SetStaticMesh(EditedMesh.Get());
					FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
				}
				Manager->FinalizeToolCall(CallId);
				const int32 CompileCountAfterCall = CompileCount;
				TestEqual(TEXT("CompileCountAfterCall"), CompileCountAfterCall, 1);

				Manager->UndoAllEntries(ConversationId);

				Template = FindMeshTemplate();
				if (TestNotNull(TEXT("TemplateAfterUndo"), Template))
				{
					TestTrue(
						TEXT("TemplateShowsOriginalMeshAfterUndo"),
						Template->GetStaticMesh() == OriginalMesh.Get());
				}
				TestEqual(
					TEXT("CompilesTriggeredByUndo"), CompileCount - CompileCountAfterCall, 1);
			});
		});
	}
}

#endif
