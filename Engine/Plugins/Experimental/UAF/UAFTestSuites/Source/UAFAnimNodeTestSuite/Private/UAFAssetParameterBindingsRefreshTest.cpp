// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNextRigVMAsset.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableUtils.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Param/ParamType.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodeCore/UAFAssetParameterBindings.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasParameterBindings.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UObject/Package.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Tests
{
	// Friend of UUAFRigVMAsset that authors compiled variable data by hand, in place of the editor compiler.
	// The runtime half of these tests is in the UAFAnimNode low-level tests, which build without WITH_EDITOR and so cannot call Refresh.
	// Those tests have their own fixture, FAssetParameterBindingsTestFixture, in another binary.
	struct FAssetParameterBindingsRefreshTestFixture
	{
		struct FVariable
		{
			FName Name;
			EPropertyBagPropertyType Type;
			EUAFVariableScope Scope;
			const UObject* TypeObject = nullptr;
		};

		template<typename AssetType = UUAFSharedVariables>
		static AssetType* CreateAsset(TConstArrayView<FVariable> InVariables)
		{
			AssetType* Asset = NewObject<AssetType>(GetTransientPackage(), NAME_None, RF_Transient);

			TArray<FPropertyBagPropertyDesc> Descs;
			for (const FVariable& Variable : InVariables)
			{
				Descs.Emplace(Variable.Name, Variable.Type, Variable.TypeObject);
				Asset->VariableScopes.Add(Variable.Name, Variable.Scope);
			}
			Asset->VariableDefaults.AddProperties(Descs);
			Asset->RebuildVariableNameIndex();

			return Asset;
		}

		static FInstancedPropertyBag& GetVariableDefaults(UUAFRigVMAsset& InAsset)
		{
			return InAsset.VariableDefaults;
		}

		static void SetScope(UUAFRigVMAsset& InAsset, FName InName, EUAFVariableScope InScope)
		{
			InAsset.VariableScopes.FindOrAdd(InName) = InScope;
		}
	};
}

namespace UE::UAF::AnimNode::Tests
{
	namespace ParameterBindingsRefresh
	{
		using FFixture = UE::UAF::Tests::FAssetParameterBindingsRefreshTestFixture;

		// A Speed (float) and Count (int32) parameter, plus an Internal variable that must not be exposed.
		template<typename AssetType = UUAFSharedVariables>
		static AssetType* CreateParameterAsset()
		{
			AssetType* Asset = FFixture::CreateAsset<AssetType>(
				{
					{ TEXT("Speed"), EPropertyBagPropertyType::Float, EUAFVariableScope::Parameter },
					{ TEXT("Count"), EPropertyBagPropertyType::Int32, EUAFVariableScope::Parameter },
					{ TEXT("Hidden"), EPropertyBagPropertyType::Float, EUAFVariableScope::Internal },
				});

			FInstancedPropertyBag& Defaults = FFixture::GetVariableDefaults(*Asset);
			Defaults.SetValueFloat(TEXT("Speed"), 1.0f);
			Defaults.SetValueInt32(TEXT("Count"), 3);
			Defaults.SetValueFloat(TEXT("Hidden"), 2.0f);
			return Asset;
		}

		// An asset with one enum Parameter named Mode, of type InEnum, whose default is InDefault.
		static UUAFSharedVariables* CreateEnumParameterAsset(const UEnum* InEnum, int64 InDefault)
		{
			UUAFSharedVariables* Asset = FFixture::CreateAsset({ { TEXT("Mode"), EPropertyBagPropertyType::Enum, EUAFVariableScope::Parameter, InEnum } });
			FFixture::GetVariableDefaults(*Asset).SetValueEnum(TEXT("Mode"), InDefault, InEnum);
			return Asset;
		}

		// Returns the bindable of entry InName, or null after reporting a test failure.
		template<typename BindableType>
		static BindableType* GetEntry(FAutomationTestBase& InTest, FUAFAssetParameterBindings& InBindings, FName InName)
		{
			TValueOrError<BindableType*, EPropertyBagResult> Result = InBindings.Bindings.GetValueStruct<BindableType>(InName);
			if (!InTest.TestTrue(*FString::Printf(TEXT("%s entry exists"), *InName.ToString()), Result.HasValue()))
			{
				return nullptr;
			}
			return Result.GetValue();
		}

		// Gives entry InName a binding, or reports a test failure.
		static bool Bind(FAutomationTestBase& InTest, FUAFAssetParameterBindings& InBindings, FName InName)
		{
			TValueOrError<FBindableValueBase*, EPropertyBagResult> Result = InBindings.Bindings.GetValueStruct<FBindableValueBase>(InName);
			if (!InTest.TestTrue(*FString::Printf(TEXT("%s entry exists"), *InName.ToString()), Result.HasValue()))
			{
				return false;
			}
			Result.GetValue()->SetBinding(FUAFPropertyBinding());
			return true;
		}
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_MirrorsParameterVariables, "Animation.AnimNext.Editor.ParameterBindings.Refresh.MirrorsParameterVariables", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_MirrorsParameterVariables::RunTest(const FString& InParameters)
	{
		const UUAFSharedVariables* Asset = ParameterBindingsRefresh::CreateParameterAsset();

		FUAFAssetParameterBindings Bindings;
		TestTrue(TEXT("The first refresh changes the bag"), Bindings.Refresh(Asset));

		// One entry per Parameter variable, Internal variables excluded.
		TestEqual(TEXT("One entry per Parameter variable"), Bindings.Bindings.GetNumPropertiesInBag(), 2);
		const FPropertyBagPropertyDesc* SpeedDesc = Bindings.Bindings.FindPropertyDescByName(TEXT("Speed"));
		const FPropertyBagPropertyDesc* CountDesc = Bindings.Bindings.FindPropertyDescByName(TEXT("Count"));
		if (!TestNotNull(TEXT("Speed entry"), SpeedDesc) || !TestNotNull(TEXT("Count entry"), CountDesc))
		{
			return false;
		}
		TestTrue(TEXT("Speed binds through FBindableFloat"), SpeedDesc->ValueTypeObject == FBindableFloat::StaticStruct());
		TestTrue(TEXT("Count binds through FBindableInt32"), CountDesc->ValueTypeObject == FBindableInt32::StaticStruct());
		TestNull(TEXT("Internal variables get no entry"), Bindings.Bindings.FindPropertyDescByName(TEXT("Hidden")));

		// New entries take the variable's default as their constant.
		const FBindableFloat* Speed = ParameterBindingsRefresh::GetEntry<FBindableFloat>(*this, Bindings, TEXT("Speed"));
		const FBindableInt32* Count = ParameterBindingsRefresh::GetEntry<FBindableInt32>(*this, Bindings, TEXT("Count"));
		if (Speed == nullptr || Count == nullptr)
		{
			return false;
		}
		TestEqual(TEXT("Speed constant"), Speed->GetConstantValue(), 1.0f);
		TestEqual(TEXT("Count constant"), Count->GetConstantValue(), 3);

		TestFalse(TEXT("A refresh against an unchanged asset changes nothing"), Bindings.Refresh(Asset));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_KeepsEditedEntries, "Animation.AnimNext.Editor.ParameterBindings.Refresh.KeepsEditedEntries", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_KeepsEditedEntries::RunTest(const FString& InParameters)
	{
		using FFixture = ParameterBindingsRefresh::FFixture;
		UUAFSharedVariables* Asset = ParameterBindingsRefresh::CreateParameterAsset();

		FUAFAssetParameterBindings Bindings;
		Bindings.Refresh(Asset);
		FBindableFloat* Speed = ParameterBindingsRefresh::GetEntry<FBindableFloat>(*this, Bindings, TEXT("Speed"));
		if (Speed == nullptr)
		{
			return false;
		}
		Speed->SetConstantValue(9.0f);

		// Promoting Hidden adds an entry, and demoting Count removes its entry.
		FFixture::SetScope(*Asset, TEXT("Hidden"), EUAFVariableScope::Parameter);
		FFixture::SetScope(*Asset, TEXT("Count"), EUAFVariableScope::Internal);
		TestTrue(TEXT("Scope changes change the bag"), Bindings.Refresh(Asset));

		Speed = ParameterBindingsRefresh::GetEntry<FBindableFloat>(*this, Bindings, TEXT("Speed"));
		const FBindableFloat* Hidden = ParameterBindingsRefresh::GetEntry<FBindableFloat>(*this, Bindings, TEXT("Hidden"));
		if (Speed == nullptr || Hidden == nullptr)
		{
			return false;
		}
		TestEqual(TEXT("Speed keeps its authored constant"), Speed->GetConstantValue(), 9.0f);
		TestEqual(TEXT("Hidden takes its default"), Hidden->GetConstantValue(), 2.0f);
		TestNull(TEXT("Count loses its entry"), Bindings.Bindings.FindPropertyDescByName(TEXT("Count")));

		TestTrue(TEXT("A null asset changes the bag"), Bindings.Refresh(nullptr));
		TestEqual(TEXT("A null asset clears the bag"), Bindings.Bindings.GetNumPropertiesInBag(), 0);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_KeepsBindingsAcrossARebuild, "Animation.AnimNext.Editor.ParameterBindings.Refresh.KeepsBindingsAcrossARebuild", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_KeepsBindingsAcrossARebuild::RunTest(const FString& InParameters)
	{
		using FFixture = ParameterBindingsRefresh::FFixture;
		UUAFSharedVariables* Asset = ParameterBindingsRefresh::CreateParameterAsset();

		FUAFAssetParameterBindings Bindings;
		Bindings.Refresh(Asset);
		if (!ParameterBindingsRefresh::Bind(*this, Bindings, TEXT("Speed")))
		{
			return false;
		}

		// Promoting Hidden adds an entry, so the bag is rebuilt around the bound Speed entry.
		FFixture::SetScope(*Asset, TEXT("Hidden"), EUAFVariableScope::Parameter);
		TArray<FName> DroppedBindings;
		TestTrue(TEXT("A new parameter changes the bag"), Bindings.Refresh(Asset, &DroppedBindings));

		const FBindableFloat* Speed = ParameterBindingsRefresh::GetEntry<FBindableFloat>(*this, Bindings, TEXT("Speed"));
		if (Speed == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("Speed keeps its binding across the rebuild"), Speed->HasBinding());
		TestTrue(TEXT("No binding is reported dropped"), DroppedBindings.IsEmpty());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_RetypeReseedsDefault, "Animation.AnimNext.Editor.ParameterBindings.Refresh.RetypeReseedsDefault", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_RetypeReseedsDefault::RunTest(const FString& InParameters)
	{
		// Both enums bind through FBindableEnum, so the entry is carried over rather than recreated.
		const UUAFSharedVariables* TickGroupAsset = ParameterBindingsRefresh::CreateEnumParameterAsset(StaticEnum<ETickingGroup>(), TG_PostPhysics);
		const UUAFSharedVariables* ChannelAsset = ParameterBindingsRefresh::CreateEnumParameterAsset(StaticEnum<ECollisionChannel>(), ECC_Pawn);

		FUAFAssetParameterBindings Bindings;
		Bindings.Refresh(TickGroupAsset);
		if (!ParameterBindingsRefresh::Bind(*this, Bindings, TEXT("Mode")))
		{
			return false;
		}

		TArray<FName> DroppedBindings;
		TestTrue(TEXT("A retype changes the bag"), Bindings.Refresh(ChannelAsset, &DroppedBindings));

		const FBindableEnum* Mode = ParameterBindingsRefresh::GetEntry<FBindableEnum>(*this, Bindings, TEXT("Mode"));
		if (Mode == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("The entry takes the new enum"), Mode->GetEnumClass() == StaticEnum<ECollisionChannel>());
		TestEqual(TEXT("The entry takes the new default, not zero"), Mode->GetConstantValue(), static_cast<int32>(ECC_Pawn));
		TestFalse(TEXT("The binding to the old type is dropped"), Mode->HasBinding());
		TestTrue(TEXT("The dropped binding is reported"), DroppedBindings == TArray<FName>({ FName(TEXT("Mode")) }));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_RetypeToAnotherBindableReplacesEntry, "Animation.AnimNext.Editor.ParameterBindings.Refresh.RetypeToAnotherBindableReplacesEntry", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_RetypeToAnotherBindableReplacesEntry::RunTest(const FString& InParameters)
	{
		using FFixture = ParameterBindingsRefresh::FFixture;
		const UUAFSharedVariables* FloatAsset = FFixture::CreateAsset({ { TEXT("Value"), EPropertyBagPropertyType::Float, EUAFVariableScope::Parameter } });
		UUAFSharedVariables* IntAsset = FFixture::CreateAsset({ { TEXT("Value"), EPropertyBagPropertyType::Int32, EUAFVariableScope::Parameter } });
		FFixture::GetVariableDefaults(*IntAsset).SetValueInt32(TEXT("Value"), 7);

		FUAFAssetParameterBindings Bindings;
		Bindings.Refresh(FloatAsset);
		if (!ParameterBindingsRefresh::Bind(*this, Bindings, TEXT("Value")))
		{
			return false;
		}

		TArray<FName> DroppedBindings;
		TestTrue(TEXT("A retype to another bindable changes the bag"), Bindings.Refresh(IntAsset, &DroppedBindings));

		const FBindableInt32* Value = ParameterBindingsRefresh::GetEntry<FBindableInt32>(*this, Bindings, TEXT("Value"));
		if (Value == nullptr)
		{
			return false;
		}
		TestEqual(TEXT("The new entry takes the new default"), Value->GetConstantValue(), 7);
		TestFalse(TEXT("The new entry has no binding"), Value->HasBinding());
		TestTrue(TEXT("The dropped binding is reported"), DroppedBindings == TArray<FName>({ FName(TEXT("Value")) }));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_MirrorsTheAssetOrder, "Animation.AnimNext.Editor.ParameterBindings.Refresh.MirrorsTheAssetOrder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_MirrorsTheAssetOrder::RunTest(const FString& InParameters)
	{
		using FFixture = ParameterBindingsRefresh::FFixture;
		const UUAFSharedVariables* Forward = FFixture::CreateAsset(
			{
				{ TEXT("First"), EPropertyBagPropertyType::Float, EUAFVariableScope::Parameter },
				{ TEXT("Second"), EPropertyBagPropertyType::Float, EUAFVariableScope::Parameter },
			});
		const UUAFSharedVariables* Reversed = FFixture::CreateAsset(
			{
				{ TEXT("Second"), EPropertyBagPropertyType::Float, EUAFVariableScope::Parameter },
				{ TEXT("First"), EPropertyBagPropertyType::Float, EUAFVariableScope::Parameter },
			});

		FUAFAssetParameterBindings Bindings;
		Bindings.Refresh(Forward);
		TestTrue(TEXT("A reorder changes the bag"), Bindings.Refresh(Reversed));

		const UPropertyBag* BindingsStruct = Bindings.Bindings.GetPropertyBagStruct();
		if (!TestNotNull(TEXT("The bag has a layout"), BindingsStruct))
		{
			return false;
		}
		const TConstArrayView<FPropertyBagPropertyDesc> Descs = BindingsStruct->GetPropertyDescs();
		if (!TestEqual(TEXT("Both entries remain"), Descs.Num(), 2))
		{
			return false;
		}
		TestTrue(TEXT("The entries follow the asset's order"), Descs[0].Name == FName(TEXT("Second")));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_UnsupportedTypeIsSkipped, "Animation.AnimNext.Editor.ParameterBindings.Refresh.UnsupportedTypeIsSkipped", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_UnsupportedTypeIsSkipped::RunTest(const FString& InParameters)
	{
		const UUAFSharedVariables* Asset = ParameterBindingsRefresh::FFixture::CreateAsset(
			{
				{ TEXT("Label"), EPropertyBagPropertyType::String, EUAFVariableScope::Parameter },
				{ TEXT("Speed"), EPropertyBagPropertyType::Float, EUAFVariableScope::Parameter },
			});

		FUAFAssetParameterBindings Bindings;
		Bindings.Refresh(Asset);

		TestNull(TEXT("No bindable holds a string, so it gets no entry"), Bindings.Bindings.FindPropertyDescByName(TEXT("Label")));
		TestNotNull(TEXT("Supported parameters still get an entry"), Bindings.Bindings.FindPropertyDescByName(TEXT("Speed")));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FParameterBindingsRefresh_CompileKeepsBindingsWithoutAsset, "Animation.AnimNext.Editor.ParameterBindings.Refresh.CompileKeepsBindingsWithoutAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FParameterBindingsRefresh_CompileKeepsBindingsWithoutAsset::RunTest(const FString& InParameters)
	{
		UUAFAnimTree* AnimTree = ParameterBindingsRefresh::CreateParameterAsset<UUAFAnimTree>();

		FUAFAnimTreeNodeDesc Desc;
		Desc.AnimTree = AnimTree;
		TestTrue(TEXT("A desc with an asset refreshes"), RefreshParameterBindingsForCompile(Desc));
		if (!ParameterBindingsRefresh::Bind(*this, Desc.Parameters, TEXT("Speed")))
		{
			return false;
		}

		// A compile can't tell a cleared asset from one that failed to load.
		Desc.AnimTree = nullptr;
		TestFalse(TEXT("A compile leaves a desc without an asset alone"), RefreshParameterBindingsForCompile(Desc));
		TestEqual(TEXT("The entries survive"), Desc.Parameters.Bindings.GetNumPropertiesInBag(), 2);

		// An edit that clears the asset clears the bindings too.
		TArray<FName> DroppedBindings;
		TestTrue(TEXT("An edit refresh clears the bindings"), RefreshParameterBindings(Desc, &DroppedBindings));
		TestEqual(TEXT("The bag is empty"), Desc.Parameters.Bindings.GetNumPropertiesInBag(), 0);
		TestTrue(TEXT("The dropped binding is reported"), DroppedBindings == TArray<FName>({ FName(TEXT("Speed")) }));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBindableUtils_FindBindableStructForType, "Animation.AnimNext.Editor.ParameterBindings.BindableUtils.FindBindableStructForType", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FBindableUtils_FindBindableStructForType::RunTest(const FString& InParameters)
	{
		using EValueType = FAnimNextParamType::EValueType;
		using EContainerType = FAnimNextParamType::EContainerType;

		TestTrue(TEXT("A byte gets a byte binding"), BindableValue::FindBindableStructForType(FAnimNextParamType(EValueType::Byte)) == FBindableByte::StaticStruct());
		TestTrue(TEXT("A byte enum gets an enum binding"),
			BindableValue::FindBindableStructForType(FAnimNextParamType(EValueType::Enum, EContainerType::None, StaticEnum<ECollisionChannel>())) == FBindableEnum::StaticStruct());
		TestNull(TEXT("A class gets no binding"), BindableValue::FindBindableStructForType(FAnimNextParamType(EValueType::Class, EContainerType::None, UObject::StaticClass())));
		TestNull(TEXT("An array of classes gets no binding"), BindableValue::FindBindableStructForType(FAnimNextParamType(EValueType::Class, EContainerType::Array, UObject::StaticClass())));
		TestNull(TEXT("A string gets no binding"), BindableValue::FindBindableStructForType(FAnimNextParamType(EValueType::String)));
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
