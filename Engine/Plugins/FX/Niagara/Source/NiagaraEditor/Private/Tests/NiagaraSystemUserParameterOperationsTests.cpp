// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetOperations/NiagaraSystemAssetOperations.h"
#include "Curves/RichCurve.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceVectorCurve.h"
#include "NiagaraEditorTestUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraParameterStore.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "NiagaraVariant.h"
#include "ScopedTransaction.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "ViewModels/NiagaraSystemViewModel.h"

BEGIN_DEFINE_SPEC(FNiagaraSystemUserParameterOperationsSpec, "System.Plugins.Niagara.Editor.AssetOperations.UserParameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TStrongObjectPtr<UNiagaraEmitter> Emitter;
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UTransactor> OriginalTransactor;
	TStrongObjectPtr<UTransBuffer> Transactions;
	TSharedPtr<FNiagaraSystemViewModel> Model;
	FNiagaraVariable Parameter;
	FDelegateHandle StoreChangedHandle;
	int32 StoreChanges = 0;
END_DEFINE_SPEC(FNiagaraSystemUserParameterOperationsSpec)

void FNiagaraSystemUserParameterOperationsSpec::Define()
{
	using namespace UE::Niagara::AssetOperations;

	BeforeEach([this]()
	{
		OriginalTransactor.Reset(GEditor->Trans.Get());
		Transactions.Reset(CastChecked<UTransBuffer>(GEditor->CreateTrans()));
		GEditor->Trans = Transactions.Get();
		Emitter.Reset(FNiagaraEditorTestUtilities::CreateEmptyTestEmitter());
		System.Reset(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(Emitter.Get()));
		Parameter = FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), FName("User.Amount"));
		StoreChanges = 0;
	});

	AfterEach([this]()
	{
		System->GetExposedParameters().RemoveOnChangedHandler(StoreChangedHandle);
		StoreChangedHandle.Reset();
		if (Model)
		{
			Model->Cleanup();
			Model.Reset();
		}
		System->KillAllActiveCompilations();
		System.Reset();
		Emitter.Reset();
		GEditor->Trans = OriginalTransactor.Get();
		Transactions.Reset();
		OriginalTransactor.Reset();
	});

	It("Native add and default edits without a view are independently undoable", [this]()
	{
		const float Value = 23.5f;
		AddUserParameter(*System, Parameter);
		TestTrue(TEXT("Added parameter is present"), System->GetExposedParameters().IndexOf(Parameter) != INDEX_NONE);
		TestEqual(TEXT("Add records one transaction"), Transactions->GetQueueLength(), 1);
		TestTrue(TEXT("Default edit succeeds"), SetUserParameterDefaultValue(*System, Parameter, FNiagaraVariant(&Value, sizeof(Value))));
		TestEqual(TEXT("Default is stored"), System->GetExposedParameters().GetParameterValue<float>(Parameter), Value);
		TestEqual(TEXT("Default edit records another transaction"), Transactions->GetQueueLength(), 2);

		TestTrue(TEXT("Undo default succeeds"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo restores initial default"), System->GetExposedParameters().GetParameterValue<float>(Parameter), 0.0f);
		TestTrue(TEXT("Undo add succeeds"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo removes parameter membership"), System->GetExposedParameters().IndexOf(Parameter), INDEX_NONE);
		TestTrue(TEXT("Redo add succeeds"), GEditor->RedoTransaction());
		TestTrue(TEXT("Redo default succeeds"), GEditor->RedoTransaction());
		TestEqual(TEXT("Redo restores the edited default"), System->GetExposedParameters().GetParameterValue<float>(Parameter), Value);
	});

	for (bool bShouldTransact : {true, false})
	{
		It(bShouldTransact ? "Native edits join an outer transaction" : "Opted out edits still record in an outer transaction",
			[this, bShouldTransact]()
		{
			const float Value = 7.25f;
			{
				const FScopedTransaction Outer(NSLOCTEXT("NiagaraSystemUserParameterOperationsTests", "AddWithDefault", "Add parameter with default"));
				AddUserParameter(*System, Parameter, bShouldTransact);
				TestTrue(TEXT("Default edit succeeds"),
					SetUserParameterDefaultValue(*System, Parameter, FNiagaraVariant(&Value, sizeof(Value)), bShouldTransact));
			}
			TestEqual(TEXT("Outer scope groups both operations"), Transactions->GetQueueLength(), 1);
			TestTrue(TEXT("Undo grouped edit succeeds"), GEditor->UndoTransaction());
			TestEqual(TEXT("Undo removes the added parameter"), System->GetExposedParameters().IndexOf(Parameter), INDEX_NONE);
			TestTrue(TEXT("Redo grouped edit succeeds"), GEditor->RedoTransaction());
			TestEqual(TEXT("Redo restores its default"), System->GetExposedParameters().GetParameterValue<float>(Parameter), Value);
		});
	}

	It("Opted out edits retain parameter-store notifications", [this]()
	{
		StoreChangedHandle = System->GetExposedParameters().AddOnChangedHandler(
			FNiagaraParameterStore::FOnChanged::FDelegate::CreateLambda([this]() { ++StoreChanges; }));
		AddUserParameter(*System, Parameter, false);
		TestTrue(TEXT("Add notifies the store"), StoreChanges > 0);
		StoreChanges = 0;
		const float Value = 12.0f;
		TestTrue(TEXT("Default edit succeeds"),
			SetUserParameterDefaultValue(*System, Parameter, FNiagaraVariant(&Value, sizeof(Value)), false));
		TestEqual(TEXT("Default edit notifies once"), StoreChanges, 1);
		TestEqual(TEXT("Default is stored"), System->GetExposedParameters().GetParameterValue<float>(Parameter), Value);
		TestEqual(TEXT("Opted out edits create no undo entries"), Transactions->GetQueueLength(), 0);
	});

	It("Missing parameters and incorrect byte sizes are rejected without mutation", [this]()
	{
		const float Value = 19.0f;
		TestFalse(TEXT("Missing parameter is rejected"), SetUserParameterDefaultValue(*System, Parameter, FNiagaraVariant(&Value, sizeof(Value))));
		TestEqual(TEXT("Rejected default does not add a parameter"), System->GetExposedParameters().IndexOf(Parameter), INDEX_NONE);

		System->GetExposedParameters().AddParameter(Parameter);
		StoreChangedHandle = System->GetExposedParameters().AddOnChangedHandler(
			FNiagaraParameterStore::FOnChanged::FDelegate::CreateLambda([this]() { ++StoreChanges; }));
		const double WrongSizeValue = 32.0;
		TestFalse(TEXT("Wrong byte size is rejected"),
			SetUserParameterDefaultValue(*System, Parameter, FNiagaraVariant(&WrongSizeValue, sizeof(WrongSizeValue))));
		TestEqual(TEXT("Rejected default preserves the value"), System->GetExposedParameters().GetParameterValue<float>(Parameter), 0.0f);
		TestEqual(TEXT("Rejected edits create no undo entries"), Transactions->GetQueueLength(), 0);
		TestEqual(TEXT("Rejected default does not notify"), StoreChanges, 0);
	});

	// 5.9 has no view-model read-only policy (FNiagaraSystemViewModelOptions::bIsReadOnly and the
	// matching guards do not exist here), so only the writable case is exercised.
	for (bool bReadOnly : {false})
	{
		It(bReadOnly ? "Read-only editor callers still reject parameter edits" : "Editor callers retain parameter undo behavior", [this, bReadOnly]()
		{
			System->GetExposedParameters().AddParameter(Parameter);
			FNiagaraSystemViewModelOptions Options;
			Options.bCanAutoCompile = false;
			Options.bCanSimulate = false;
			Options.bCompileForEdit = false;
			Model = MakeShared<FNiagaraSystemViewModel>();
			Model->Initialize(*System, Options);

			const FNiagaraVariable Added(FNiagaraTypeDefinition::GetFloatDef(), FName("User.Added"));
			Model->AddParameter(Added);
			const float Value = 41.0f;
			TestEqual(TEXT("Default edit respects view-model access"),
				Model->SetParameterDefaultValue(Parameter, FNiagaraVariant(&Value, sizeof(Value))), !bReadOnly);
			TestEqual(TEXT("Add respects view-model access"), System->GetExposedParameters().IndexOf(Added) != INDEX_NONE, !bReadOnly);
			TestEqual(TEXT("Default respects view-model access"),
				System->GetExposedParameters().GetParameterValue<float>(Parameter), bReadOnly ? 0.0f : Value);
			TestEqual(TEXT("Editor transaction policy is preserved"), Transactions->GetQueueLength(), bReadOnly ? 0 : 2);
			if (!bReadOnly)
			{
				TestTrue(TEXT("Undo editor default succeeds"), GEditor->UndoTransaction());
				TestEqual(TEXT("Undo restores editor default"), System->GetExposedParameters().GetParameterValue<float>(Parameter), 0.0f);
				TestTrue(TEXT("Undo editor add succeeds"), GEditor->UndoTransaction());
				TestEqual(TEXT("Undo restores editor membership"), System->GetExposedParameters().IndexOf(Added), INDEX_NONE);
			}
		});
	}

	It("Existing object-reference and data-interface copy semantics are preserved", [this]()
	{
		const FNiagaraVariable ObjectParameter(FNiagaraTypeDefinition(UObject::StaticClass()), FName("User.Object"));
		const FNiagaraVariable CurveParameter(FNiagaraTypeDefinition(UNiagaraDataInterfaceCurve::StaticClass()), FName("User.Curve"));
		AddUserParameter(*System, ObjectParameter, false);
		AddUserParameter(*System, CurveParameter, false);
		UObject* Object = Emitter.Get();
		TestTrue(TEXT("Object default is accepted"),
			SetUserParameterDefaultValue(*System, ObjectParameter, FNiagaraVariant(TObjectPtr<UObject>(Object)), false));
		TestEqual(TEXT("Object reference is retained"), System->GetExposedParameters().GetUObject(ObjectParameter).Get(), Object);

		UNiagaraDataInterfaceCurve* OwnedCurve = CastChecked<UNiagaraDataInterfaceCurve>(
			System->GetExposedParameters().GetDataInterface(CurveParameter));
		TStrongObjectPtr<UNiagaraDataInterfaceCurve> SourceCurve(NewObject<UNiagaraDataInterfaceCurve>());
		SourceCurve->Curve.AddKey(0.0f, 2.0f);
		SourceCurve->Curve.AddKey(1.0f, 8.0f);
		TestTrue(TEXT("Curve default is copied"),
			SetUserParameterDefaultValue(*System, CurveParameter, FNiagaraVariant(SourceCurve.Get()), false));
		TestEqual(TEXT("Existing owned interface identity is retained"),
			System->GetExposedParameters().GetDataInterface(CurveParameter), static_cast<UNiagaraDataInterface*>(OwnedCurve));
		TestEqual(TEXT("Curve content is copied"), OwnedCurve->Curve.Eval(1.0f), 8.0f);

		TStrongObjectPtr<UNiagaraDataInterfaceVectorCurve> WrongClass(NewObject<UNiagaraDataInterfaceVectorCurve>());
		TestFalse(TEXT("Mismatched interface class is rejected"),
			SetUserParameterDefaultValue(*System, CurveParameter, FNiagaraVariant(WrongClass.Get())));
		TestEqual(TEXT("Rejected interface default preserves content"), OwnedCurve->Curve.Eval(1.0f), 8.0f);
		TestEqual(TEXT("Rejected interface default creates no transaction"), Transactions->GetQueueLength(), 0);
	});
}

#endif

