// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResultEditor/TransactionBufferOverride.h"
#include "Editor.h"
#include "EdGraph/EdGraphNode.h"
#include "Features/IModularFeatures.h"
#include "IMaterialEditor.h"
#include "MaterialEditingLibrary.h"
#include "MaterialEditor/DEditorScalarParameterValue.h"
#include "MaterialEditor/MaterialEditorInstanceConstant.h"
#include "MaterialGraph/MaterialGraph.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/AutomationTest.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "ToolsetRegistry/UndoCaptureParticipant.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

#include "AIAssistantAgentUndoManager.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	BEGIN_DEFINE_SPEC(
		FAIAssistantAgentUndoMaterialEditorSpec,
		"AIAssistant.Assistant.AgentUndoMaterialEditor",
		AIAssistantTest::Flags)
		TUniquePtr<FAgentUndoManager> Manager;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<UObject> EditedAsset;
		TStrongObjectPtr<UMaterial> ParentMaterial;

		IMaterialEditor* FindMaterialEditor() const
		{
			UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			IAssetEditorInstance* EditorInstance = Subsystem
				? Subsystem->FindEditorForAsset(EditedAsset.Get(), /*bFocusIfOpen=*/false)
				: nullptr;
			return EditorInstance ? static_cast<IMaterialEditor*>(EditorInstance) : nullptr;
		}

		void OpenEditor()
		{
			UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			if (TestNotNull(TEXT("AssetEditorSubsystem"), Subsystem) && Subsystem)
			{
				Subsystem->OpenEditorForAsset(EditedAsset.Get());
			}
		}

		static void DestroyAsset(UObject* Asset)
		{
			if (Asset)
			{
				Asset->ClearFlags(RF_Public | RF_Standalone);
				Asset->MarkAsGarbage();
			}
		}

		// Begin a call, run the edit in one of its spans, finalize it, and roll the
		// conversation back.
		bool CommitAndUndo(TFunctionRef<void()> Edit)
		{
			const FString ConversationId = TEXT("conv-1");
			const FString CallId = TEXT("conv-1-call");
			if (!TestTrue(
				TEXT("BeginToolCall"),
				Manager->BeginToolCall(CallId, ConversationId, TEXT("test-tool")).HasValue()))
			{
				return false;
			}
			{
				// The capture step a tool call's span installs.
				const UE::AsyncFunctionResult::FTransactionBufferOverride Span(
					Manager->GetCaptureBuffer(CallId).Get());
				Edit();
			}
			Manager->FinalizeToolCall(CallId);
			Manager->UndoAllEntries(ConversationId);
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			return true;
		}

		// Assert the open editor's working material and graph survived the rollback,
		// and that the graph shows as many expressions as the restored asset holds.
		void ExpectEditorShowsRestoredAsset(
			IMaterialEditor& MaterialEditor, int32 ExpectedExpressionCount)
		{
			UMaterial* WorkingMaterial = Cast<UMaterial>(MaterialEditor.GetMaterialInterface());
			if (!TestTrue(TEXT("WorkingMaterialValid"), IsValid(WorkingMaterial)))
			{
				return;
			}
			UMaterialGraph* WorkingGraph = WorkingMaterial->MaterialGraph;
			if (!TestTrue(TEXT("WorkingGraphValid"), IsValid(WorkingGraph)))
			{
				return;
			}
			const int32 WorkingExpressionCount = WorkingGraph->MaterialFunction
				? WorkingGraph->MaterialFunction->GetExpressions().Num()
				: WorkingMaterial->GetExpressions().Num();
			TestEqual(
				TEXT("WorkingExpressionCount"), WorkingExpressionCount, ExpectedExpressionCount);
			for (const TObjectPtr<UEdGraphNode>& Node : WorkingGraph->Nodes)
			{
				TestTrue(TEXT("WorkingGraphNodeValid"), IsValid(Node));
			}
		}

		// The value an open material instance editor shows for a scalar parameter of
		// the instance, or unset if no editor shows it.
		static TOptional<float> GetEditorScalarParameterValue(
			const UMaterialInstanceConstant& Instance, FName ParameterName)
		{
			for (TObjectIterator<UMaterialEditorInstanceConstant> It; It; ++It)
			{
				if (!IsValid(*It) || It->SourceInstance != &Instance)
				{
					continue;
				}
				for (const FEditorParameterGroup& Group : It->ParameterGroups)
				{
					for (const TObjectPtr<UDEditorParameterValue>& Parameter : Group.Parameters)
					{
						const UDEditorScalarParameterValue* Scalar =
							Cast<UDEditorScalarParameterValue>(Parameter);
						if (Scalar && Scalar->ParameterInfo.Name == ParameterName)
						{
							return Scalar->ParameterValue;
						}
					}
				}
			}
			return {};
		}
	END_DEFINE_SPEC(FAIAssistantAgentUndoMaterialEditorSpec)

	void FAIAssistantAgentUndoMaterialEditorSpec::Define()
	{
		BeforeEach([this]
		{
			// The material editor's working copy is kept out of captures, and rebuilt after a
			// rollback, by the undo capture participant the material toolset registers.
			TestTrue(
				TEXT("UndoCaptureParticipantRegistered"),
				IModularFeatures::Get().IsModularFeatureAvailable(
					UE::ToolsetRegistry::IUndoCaptureParticipant::ModularFeatureName));
			Manager = MakeUnique<FAgentUndoManager>();
			Package.Reset(CreatePackage(TEXT("/Temp/AIAssistantAgentUndoMaterialEditorSpec")));
		});

		AfterEach([this]
		{
			if (UAssetEditorSubsystem* Subsystem =
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
			{
				Subsystem->CloseAllEditorsForAsset(EditedAsset.Get());
			}
			Manager.Reset();
			DestroyAsset(EditedAsset.Get());
			EditedAsset.Reset();
			DestroyAsset(ParentMaterial.Get());
			ParentMaterial.Reset();
			Package->MarkAsGarbage();
			Package.Reset();
		});

		// Each asset starts with a wired expression, which gives the editor's graph
		// linked pins; those only resolve inside a transaction when its nodes are
		// deserialized.
		Describe(TEXT("UndoAllEntries with a material editor open"), [this]
		{
			BeforeEach([this]
			{
				UMaterial* Material = NewObject<UMaterial>(
					Package.Get(), TEXT("M_AgentUndoMaterialEditorSpec"),
					RF_Public | RF_Standalone | RF_Transactional);
				EditedAsset.Reset(Material);
				UMaterialExpression* BaseColor = UMaterialEditingLibrary::CreateMaterialExpression(
					Material, UMaterialExpressionConstant::StaticClass());
				UMaterialEditingLibrary::ConnectMaterialProperty(
					BaseColor, FString(), MP_BaseColor);
				Material->PostEditChange();
				OpenEditor();
			});

			It(TEXT("leaves the editor showing the restored material"), [this]
			{
				IMaterialEditor* MaterialEditor = FindMaterialEditor();
				if (!TestNotNull(TEXT("MaterialEditorOpen"), MaterialEditor) || !MaterialEditor)
				{
					return;
				}
				UMaterial* Material = CastChecked<UMaterial>(EditedAsset.Get());
				const int32 OriginalExpressionCount = Material->GetExpressions().Num();

				// A material tool records the asset, edits it, and then refreshes its open
				// editor, which rebuilds the editor's working copy and graph inside the call.
				const bool bCommitted = CommitAndUndo([Material]
				{
					Material->Modify();
					UMaterialEditingLibrary::CreateMaterialExpression(
						Material, UMaterialExpressionConstant::StaticClass());
					UMaterialEditingLibrary::RefreshMaterialEditor(Material);
				});
				if (!bCommitted)
				{
					return;
				}

				TestEqual(
					TEXT("AssetExpressionCount"),
					Material->GetExpressions().Num(), OriginalExpressionCount);
				ExpectEditorShowsRestoredAsset(*MaterialEditor, OriginalExpressionCount);
			});
		});

		Describe(TEXT("UndoAllEntries with a material function editor open"), [this]
		{
			BeforeEach([this]
			{
				UMaterialFunction* Function = NewObject<UMaterialFunction>(
					Package.Get(), TEXT("MF_AgentUndoMaterialEditorSpec"),
					RF_Public | RF_Standalone | RF_Transactional);
				EditedAsset.Reset(Function);
				UMaterialExpression* Constant =
					UMaterialEditingLibrary::CreateMaterialExpressionInFunction(
						Function, UMaterialExpressionConstant::StaticClass());
				UMaterialExpression* Output =
					UMaterialEditingLibrary::CreateMaterialExpressionInFunction(
						Function, UMaterialExpressionFunctionOutput::StaticClass());
				UMaterialEditingLibrary::ConnectMaterialExpressions(
					Constant, FString(), Output, FString());
				Function->PostEditChange();
				OpenEditor();
			});

			It(TEXT("leaves the editor showing the restored function"), [this]
			{
				IMaterialEditor* MaterialEditor = FindMaterialEditor();
				if (!TestNotNull(TEXT("MaterialEditorOpen"), MaterialEditor) || !MaterialEditor)
				{
					return;
				}
				UMaterialFunction* Function = CastChecked<UMaterialFunction>(EditedAsset.Get());
				const int32 OriginalExpressionCount = Function->GetExpressions().Num();

				const bool bCommitted = CommitAndUndo([Function]
				{
					Function->Modify();
					UMaterialEditingLibrary::CreateMaterialExpressionInFunction(
						Function, UMaterialExpressionConstant::StaticClass());
					UMaterialEditingLibrary::RefreshMaterialFunctionEditor(Function);
				});
				if (!bCommitted)
				{
					return;
				}

				TestEqual(
					TEXT("AssetExpressionCount"),
					Function->GetExpressions().Num(), OriginalExpressionCount);
				ExpectEditorShowsRestoredAsset(*MaterialEditor, OriginalExpressionCount);
			});
		});

		Describe(TEXT("UndoAllEntries with a material instance editor open"), [this]
		{
			static const FName ParameterName(TEXT("AgentUndoSpecScalar"));
			static constexpr float OriginalValue = 1.0f;

			BeforeEach([this]
			{
				ParentMaterial.Reset(NewObject<UMaterial>(
					Package.Get(), TEXT("M_AgentUndoMaterialEditorSpecParent"),
					RF_Public | RF_Standalone | RF_Transactional));
				UMaterialExpressionScalarParameter* Parameter =
					CastChecked<UMaterialExpressionScalarParameter>(
						UMaterialEditingLibrary::CreateMaterialExpression(
							ParentMaterial.Get(),
							UMaterialExpressionScalarParameter::StaticClass()));
				Parameter->ParameterName = ParameterName;
				Parameter->DefaultValue = OriginalValue;
				UMaterialEditingLibrary::ConnectMaterialProperty(
					Parameter, FString(), MP_Roughness);
				ParentMaterial->PostEditChange();

				UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(
					Package.Get(), TEXT("MI_AgentUndoMaterialEditorSpec"),
					RF_Public | RF_Standalone | RF_Transactional);
				EditedAsset.Reset(Instance);
				Instance->SetParentEditorOnly(ParentMaterial.Get());
				Instance->PostEditChange();
				OpenEditor();
			});

			It(TEXT("leaves the editor showing the restored parameter value"), [this]
			{
				UMaterialInstanceConstant* Instance =
					CastChecked<UMaterialInstanceConstant>(EditedAsset.Get());
				if (!TestTrue(
					TEXT("EditorShowsParameter"),
					GetEditorScalarParameterValue(*Instance, ParameterName).IsSet()))
				{
					return;
				}

				// A material instance tool records the instance, sets the value, and then
				// refreshes the open instance editor, which rebuilds the parameters it shows.
				const bool bCommitted = CommitAndUndo([Instance]
				{
					Instance->Modify();
					UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(
						Instance, ParameterName, 5.0f);
					UMaterialEditingLibrary::RefreshMaterialInstanceEditor(Instance);
				});
				if (!bCommitted)
				{
					return;
				}

				TestEqual(
					TEXT("AssetValue"),
					UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(
						Instance, ParameterName),
					OriginalValue);
				const TOptional<float> ShownValue =
					GetEditorScalarParameterValue(*Instance, ParameterName);
				if (TestTrue(TEXT("EditorStillShowsParameter"), ShownValue.IsSet()))
				{
					TestEqual(TEXT("EditorValue"), ShownValue.GetValue(), OriginalValue);
				}
			});
		});
	}
}

#endif
