// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Count.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "MetasoundEditorDataTypes.h"
#include "MetasoundEditorGraphBuilder.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundFrontendDataTypeRegistry.h"

BEGIN_DEFINE_SPEC(
	FMetaSoundEditorDataTypesSpec,
	TEXT("Audio.Editor.MetaSoundEditorSubsystem.DataTypes"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	const FName LfoShapeType = TEXT("Enum:LfoWaveshapeType");

	FString CaptureErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	void ExpectRaise(const FString& Expected, TFunction<void()>&& Call)
	{
		AddExpectedMessagePlain(Expected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureErrors(MoveTemp(Call));
		// Expected stays out of the description: the filter above would swallow the failure.
		if (!TestTrue(TEXT("Raised the expected error"), Raised.Contains(Expected)))
		{
			AddInfo(FString::Printf(TEXT("Raised: '%s'"), *Raised));
		}
	}

	static TArray<FName> TypeNamesOf(TConstArrayView<FMetaSoundDataTypeInfo> Infos)
	{
		TArray<FName> Names;
		for (const FMetaSoundDataTypeInfo& Info : Infos)
		{
			Names.Add(Info.DataTypeName);
		}
		return Names;
	}

END_DEFINE_SPEC(FMetaSoundEditorDataTypesSpec)

void FMetaSoundEditorDataTypesSpec::Define()
{
	Describe(TEXT("GetGraphMemberDataTypes"), [this]()
	{
		It(TEXT("returns every member type"), [this]()
		{
			using namespace Metasound::Frontend;

			const IDataTypeRegistry& Registry = IDataTypeRegistry::Get();
			TArray<FName> Registered;
			Registry.GetRegisteredDataTypeNames(Registered);
			const int32 Expected = static_cast<int32>(Algo::CountIf(Registered, [&Registry](FName DataTypeName)
			{
				const IDataTypeRegistryEntry* Entry = Registry.FindDataTypeRegistryEntry(DataTypeName);
				return Entry && Metasound::Editor::FGraphBuilder::IsGraphMemberDataType(Entry->GetDataTypeInfo());
			}));

			const TArray<FName> Names = TypeNamesOf(UMetaSoundEditorSubsystem::GetGraphMemberDataTypes());
			TestEqual(TEXT("Count"), Names.Num(), Expected);
			TestTrue(TEXT("Has Float"), Names.Contains(FName(TEXT("Float"))));
			TestTrue(TEXT("Has Audio"), Names.Contains(FName(TEXT("Audio"))));
			TestFalse(TEXT("Drops Float:Array"), Names.Contains(FName(TEXT("Float:Array"))));
			TestFalse(TEXT("Drops Float:Variable"), Names.Contains(FName(TEXT("Float:Variable"))));
			TestFalse(TEXT("Drops Audio:Mono"), Names.Contains(FName(TEXT("Audio:Mono"))));
		});

		It(TEXT("sorts by name"), [this]()
		{
			const TArray<FName> Names = TypeNamesOf(UMetaSoundEditorSubsystem::GetGraphMemberDataTypes());
			for (int32 Index = 1; Index < Names.Num(); ++Index)
			{
				TestTrue(*FString::Printf(TEXT("'%s' sorts after '%s'"), *Names[Index].ToString(), *Names[Index - 1].ToString()),
					Names[Index - 1].LexicalLess(Names[Index]));
			}
		});

		It(TEXT("returns the same details as GetDataTypeInfo"), [this]()
		{
			const TArray<FMetaSoundDataTypeInfo> DataTypes = UMetaSoundEditorSubsystem::GetGraphMemberDataTypes();
			const FMetaSoundDataTypeInfo* Shape = DataTypes.FindByPredicate([this](const FMetaSoundDataTypeInfo& Info) { return Info.DataTypeName == LfoShapeType; });
			if (TestNotNull(TEXT("Has the LFO shape enum"), Shape))
			{
				TestEqual(TEXT("Literal"), Shape->PreferredLiteralType, EMetasoundFrontendLiteralType::Integer);
				TestEqual(TEXT("Entries"), Shape->EnumEntries.Num(), UMetaSoundEditorSubsystem::GetDataTypeInfo(LfoShapeType).EnumEntries.Num());
			}
		});
	});

	Describe(TEXT("GetDataTypeInfo"), [this]()
	{
		It(TEXT("lists an enum's entries in declaration order"), [this]()
		{
			FMetaSoundDataTypeInfo Info;
			const FString Raised = CaptureErrors([this, &Info]() { Info = UMetaSoundEditorSubsystem::GetDataTypeInfo(LfoShapeType); });
			TestEqual(TEXT("Raised"), Raised, FString());
			TestEqual(TEXT("DataTypeName"), Info.DataTypeName, LfoShapeType);
			TestTrue(TEXT("Is an enum"), Info.bIsEnum);
			if (TestEqual(TEXT("Entries"), Info.EnumEntries.Num(), 4))
			{
				const FMetaSoundEnumEntry& Square = Info.EnumEntries[3];
				TestTrue(TEXT("Square name"), Square.Name.ToString().EndsWith(TEXT("Square")));
				TestEqual(TEXT("Square display name"), Square.DisplayName, FString(TEXT("Square")));
				TestEqual(TEXT("Square description"), Square.Description, FString(TEXT("Square shape Low Frequency Oscillator")));
				TestEqual(TEXT("Square value"), Square.Value, 3);
			}
		});

		It(TEXT("reports a scalar type"), [this]()
		{
			const FMetaSoundDataTypeInfo Info = UMetaSoundEditorSubsystem::GetDataTypeInfo(TEXT("Float"));
			TestFalse(TEXT("Not an enum"), Info.bIsEnum);
			TestFalse(TEXT("Not an array"), Info.bIsArrayType);
			TestTrue(TEXT("Has an array type"), Info.bHasArrayType);
			TestTrue(TEXT("Constructor type"), Info.bIsConstructorType);
			TestTrue(TEXT("No entries"), Info.EnumEntries.IsEmpty());
		});

		It(TEXT("reports an array type"), [this]()
		{
			const FMetaSoundDataTypeInfo Info = UMetaSoundEditorSubsystem::GetDataTypeInfo(TEXT("Float:Array"));
			TestTrue(TEXT("Is an array"), Info.bIsArrayType);
			TestFalse(TEXT("No array of arrays"), Info.bHasArrayType);
			TestEqual(TEXT("Literal"), Info.PreferredLiteralType, EMetasoundFrontendLiteralType::FloatArray);
		});

		It(TEXT("reports types without an array type or constructor pins"), [this]()
		{
			TestFalse(TEXT("Enum has no array type"), UMetaSoundEditorSubsystem::GetDataTypeInfo(LfoShapeType).bHasArrayType);
			const FMetaSoundDataTypeInfo Audio = UMetaSoundEditorSubsystem::GetDataTypeInfo(TEXT("Audio"));
			TestFalse(TEXT("Audio has no array type"), Audio.bHasArrayType);
			TestFalse(TEXT("Audio is not a constructor type"), Audio.bIsConstructorType);
		});

		It(TEXT("reports a type that members cannot use"), [this]()
		{
			FMetaSoundDataTypeInfo Info;
			const FString Raised = CaptureErrors([&Info]() { Info = UMetaSoundEditorSubsystem::GetDataTypeInfo(TEXT("Audio:Mono")); });
			TestEqual(TEXT("Raised"), Raised, FString());
			TestEqual(TEXT("DataTypeName"), Info.DataTypeName, FName(TEXT("Audio:Mono")));
		});

		It(TEXT("rejects an unregistered type"), [this]()
		{
			ExpectRaise(TEXT("GetDataTypeInfo: No registered MetaSound data type 'NoSuchDataType'"), []() { UMetaSoundEditorSubsystem::GetDataTypeInfo(TEXT("NoSuchDataType")); });
		});

		It(TEXT("rejects a variable type"), [this]()
		{
			ExpectRaise(TEXT("GetDataTypeInfo: No registered MetaSound data type 'Float:Variable'"), []() { UMetaSoundEditorSubsystem::GetDataTypeInfo(TEXT("Float:Variable")); });
		});

		It(TEXT("rejects no type name"), [this]()
		{
			ExpectRaise(TEXT("GetDataTypeInfo: No registered MetaSound data type 'None'"), []() { UMetaSoundEditorSubsystem::GetDataTypeInfo(NAME_None); });
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
