// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialUndoCaptureParticipant.h"

#include "MaterialEditor/PreviewMaterial.h"
#include "MaterialGraph/MaterialGraph.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialFunction.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FMaterialUndoCaptureParticipantSpec,
	"AIAssistant.Toolsets.EditorToolset.MaterialUndoCaptureParticipant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	UE::EditorToolset::FMaterialUndoCaptureParticipant Participant;

END_DEFINE_SPEC(FMaterialUndoCaptureParticipantSpec)

void FMaterialUndoCaptureParticipantSpec::Define()
{
	Describe(TEXT("IsDerivedEditorState"), [this]()
	{
		It(TEXT("claims a preview material and the objects inside it"), [this]()
		{
			TStrongObjectPtr<UPreviewMaterial> PreviewMaterial(NewObject<UPreviewMaterial>(
				GetTransientPackage(), NAME_None, RF_Transactional));
			UMaterialExpression* Expression =
				NewObject<UMaterialExpressionConstant>(PreviewMaterial.Get());

			TestTrue(TEXT("Preview claimed"), Participant.IsDerivedEditorState(*PreviewMaterial));
			TestTrue(TEXT("Inner claimed"), Participant.IsDerivedEditorState(*Expression));
		});

		It(TEXT("claims a material graph and the objects inside it"), [this]()
		{
			TStrongObjectPtr<UMaterialGraph> Graph(NewObject<UMaterialGraph>(
				GetTransientPackage(), NAME_None, RF_Transactional));
			UMaterialExpression* Expression = NewObject<UMaterialExpressionConstant>(Graph.Get());

			TestTrue(TEXT("Graph claimed"), Participant.IsDerivedEditorState(*Graph));
			TestTrue(TEXT("Inner claimed"), Participant.IsDerivedEditorState(*Expression));
		});

		It(TEXT("claims a transient material that owns a material graph"), [this]()
		{
			TStrongObjectPtr<UMaterial> FunctionPreview(NewObject<UMaterial>(
				GetTransientPackage(), NAME_None, RF_Transactional));
			FunctionPreview->MaterialGraph = NewObject<UMaterialGraph>(FunctionPreview.Get());

			TestTrue(
				TEXT("Function preview claimed"),
				Participant.IsDerivedEditorState(*FunctionPreview));
		});

		It(TEXT("claims a transient function copy whose parent is the edited function"), [this]()
		{
			TStrongObjectPtr<UMaterialFunction> EditedFunction(
				NewObject<UMaterialFunction>(GetTransientPackage()));
			TStrongObjectPtr<UMaterialFunction> WorkingCopy(
				NewObject<UMaterialFunction>(GetTransientPackage()));
			WorkingCopy->ParentFunction = EditedFunction.Get();

			TestTrue(TEXT("Working copy claimed"), Participant.IsDerivedEditorState(*WorkingCopy));
			TestFalse(
				TEXT("Edited function claimed"), Participant.IsDerivedEditorState(*EditedFunction));
		});

		It(TEXT("leaves a material that is not an editor's working copy unclaimed"), [this]()
		{
			TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>(GetTransientPackage()));

			TestFalse(TEXT("Material claimed"), Participant.IsDerivedEditorState(*Material));
		});

		It(TEXT("leaves an asset material unclaimed whatever it references"), [this]()
		{
			UPackage* Package = CreatePackage(TEXT("/Temp/MaterialUndoCaptureParticipantSpec"));
			TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>(
				Package, TEXT("M_MaterialUndoCaptureParticipantSpec"), RF_Transactional));
			Material->MaterialGraph = NewObject<UMaterialGraph>(GetTransientPackage());

			TestFalse(TEXT("Asset claimed"), Participant.IsDerivedEditorState(*Material));

			Material->MaterialGraph = nullptr;
			Material->MarkAsGarbage();
			Package->MarkAsGarbage();
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
