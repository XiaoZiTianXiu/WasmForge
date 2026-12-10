// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "NiagaraDataInterfaceArrayFloat.h"
#include "NiagaraEditorTestUtilities.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraScriptMergeManager.h"
#include "NiagaraSystem.h"
#include "UObject/StrongObjectPtr.h"

namespace NiagaraExternalEditSetParametersTests
{

FName ScriptName(ENiagaraScriptUsage Usage)
{
	return StaticEnum<ENiagaraScriptUsage>()->GetNameByValue(static_cast<int64>(Usage));
}

FString JoinErrors(const FNiagaraExternalEditContext& Context)
{
	return FString::JoinBy(Context.Errors, TEXT("; "), [](const FText& Error) { return Error.ToString(); });
}

const FNiagaraExt_StackInputValue* FindInputValue(const FNiagaraExt_ModuleInputValues& Values, FName Target)
{
	const FString TargetName = Target.ToString();
	const FNiagaraExt_StackInputValueEntry* Entry = Values.Inputs.FindByPredicate([&TargetName](const FNiagaraExt_StackInputValueEntry& Candidate)
	{
		const FString Name = Candidate.Name.ToString();
		return Name == TargetName || Name.EndsWith(TEXT(".") + TargetName);
	});
	return Entry != nullptr ? &Entry->Value : nullptr;
}

/** Whether Value holds Expected as the Niagara type, whose float vectors have no TBaseStructure for GetPtr. */
template<typename TValue>
bool HoldsValue(const FNiagaraExt_StackInputValue* Value, const FNiagaraTypeDefinition& Type, const TValue& Expected)
{
	return Value != nullptr && Value->GetScriptStruct() == Type.GetScriptStruct() && *reinterpret_cast<const TValue*>(Value->GetMemory()) == Expected;
}

}

BEGIN_DEFINE_SPEC(FNiagaraExternalEditSetParametersSpec, "Niagara.Editor.ExternalEdit.SetParameters", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TStrongObjectPtr<UNiagaraSystem> System;
	TStrongObjectPtr<UNiagaraEmitter> Emitter;

	FNiagaraExt_StackItemReference ScriptRef(ENiagaraScriptUsage Usage) const
	{
		return FNiagaraExt_StackItemReference(System.Get(), System->GetEmitterHandles()[0].GetName(), NiagaraExternalEditSetParametersTests::ScriptName(Usage));
	}

	/** Adds a Set Parameters module with Entries to the stack and reads its input values back; false if either fails. */
	bool AddAndRead(ENiagaraScriptUsage Usage, const TArray<FNiagaraExt_SetParameterEntry>& Entries, FNiagaraExt_ModuleInputValues& OutValues)
	{
		FNiagaraExt_ModuleTopology Topology;
		{
			FNiagaraExternalEditContext Context(System.Get());
			UNiagaraExternalEditUtilities::AddSetParametersModule(ScriptRef(Usage), Entries, Topology, Context);
			if (!TestTrue(FString::Printf(TEXT("The module is added (%s)"), *NiagaraExternalEditSetParametersTests::JoinErrors(Context)), Context.Errors.IsEmpty()))
			{
				return false;
			}
		}
		FNiagaraExt_StackItemReference ModuleRef = ScriptRef(Usage);
		ModuleRef.SetModule(Topology.ModuleName);
		FNiagaraExternalEditContext Context(System.Get());
		UNiagaraExternalEditUtilities::GetModuleInputValues(ModuleRef, OutValues, Context);
		return TestTrue(FString::Printf(TEXT("Its values read back (%s)"), *NiagaraExternalEditSetParametersTests::JoinErrors(Context)), Context.Errors.IsEmpty());
	}
END_DEFINE_SPEC(FNiagaraExternalEditSetParametersSpec)

void FNiagaraExternalEditSetParametersSpec::Define()
{
	using namespace NiagaraExternalEditSetParametersTests;

	BeforeEach([this]()
	{
		Emitter.Reset(FNiagaraEditorTestUtilities::CreateEmptyTestEmitter());
		System.Reset(FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(Emitter.Get()));
		System->EnsureFullyLoaded();
	});

	AfterEach([this]()
	{
		System->KillAllActiveCompilations();
		FNiagaraScriptMergeManager::Get()->ClearMergeAdapterCache();
		System.Reset();
		Emitter.Reset();
	});

	It("Takes double vector defaults for float vector parameters", [this]()
	{
		FNiagaraExt_SetParameterEntry Size;
		Size.Variable.Name = TEXT("Particles.SpriteSize");
		Size.Variable.Type = FNiagaraTypeDefinition::GetVec2Def();
		Size.DefaultValue.InitializeAs<FVector2D>(FVector2D(1000.0, 250.0));
		FNiagaraExt_SetParameterEntry Facing;
		Facing.Variable.Name = TEXT("Particles.SpriteFacing");
		Facing.Variable.Type = FNiagaraTypeDefinition::GetVec3Def();
		Facing.DefaultValue.InitializeAs<FVector>(FVector(0.0, 0.0, 1.0));

		FNiagaraExt_ModuleInputValues Values;
		if (!AddAndRead(ENiagaraScriptUsage::ParticleSpawnScript, { Size, Facing }, Values))
		{
			return;
		}
		const FNiagaraExt_StackInputValue* SizeValue = FindInputValue(Values, Size.Variable.Name);
		const FNiagaraExt_StackInputValue* FacingValue = FindInputValue(Values, Facing.Variable.Name);
		TestTrue(TEXT("The size is the float vector given"), HoldsValue(SizeValue, FNiagaraTypeDefinition::GetVec2Def(), FVector2f(1000.0f, 250.0f)));
		TestTrue(TEXT("The facing is the float vector given"), HoldsValue(FacingValue, FNiagaraTypeDefinition::GetVec3Def(), FVector3f(0.0f, 0.0f, 1.0f)));
	});

	It("Copies a supplied data interface into the new input", [this]()
	{
		UNiagaraDataInterfaceArrayFloat* Source = NewObject<UNiagaraDataInterfaceArrayFloat>(System.Get());
		Source->GetArrayReference() = { 4.5f, 6.25f };
		FNiagaraExt_SetParameterEntry Values;
		Values.Variable.Name = TEXT("Emitter.TestValues");
		Values.Variable.Type = FNiagaraTypeDefinition(UNiagaraDataInterfaceArrayFloat::StaticClass());
		FNiagaraExt_VariableValue_DataInterface& DataInterface = Values.DefaultValue.InitializeAs<FNiagaraExt_VariableValue_DataInterface>();
		DataInterface.DataInterfaceClass = UNiagaraDataInterfaceArrayFloat::StaticClass();
		DataInterface.DataInterface = Source;

		FNiagaraExt_ModuleInputValues ReadBack;
		if (!AddAndRead(ENiagaraScriptUsage::EmitterSpawnScript, { Values }, ReadBack))
		{
			return;
		}
		const FNiagaraExt_StackInputValue* Value = FindInputValue(ReadBack, Values.Variable.Name);
		const FNiagaraExt_StackInputData_DataInterface* Stored = Value != nullptr ? Value->GetPtr<FNiagaraExt_StackInputData_DataInterface>() : nullptr;
		if (!TestNotNull(TEXT("The input holds a data interface"), Stored))
		{
			return;
		}
		check(Stored);
		TestTrue(FString::Printf(TEXT("With the supplied values (%s)"), *Stored->PropertyValues), Stored->PropertyValues.Contains(TEXT("4.5")) && Stored->PropertyValues.Contains(TEXT("6.25")));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
