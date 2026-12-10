// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/GraphDslSchemaForms.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslSchemaFormsSpec, "GraphDsl.Core.SchemaForms", GraphDslTest::Flags)

// Formats one probe field's schema type for comparison.
FString ProbeTypeText(const TCHAR* FieldName, const Schema::FPropertyTypeHook& Hook = nullptr)
{
	const FProperty* Property = FGraphDslTestSchemaProbe::StaticStruct()->FindPropertyByName(FieldName);
	if (Property == nullptr)
	{
		AddError(FString::Printf(TEXT("probe struct has no field '%s'"), FieldName));
		return FString();
	}
	return FDslFormatter::FormatInline(Schema::PropertyTypeForm(*Property, Hook));
}

END_DEFINE_SPEC(FGraphDslSchemaFormsSpec)

void FGraphDslSchemaFormsSpec::Define()
{
	Describe(TEXT("MakeNodeSchema"), [this]()
	{
		It(TEXT("renders every section in canonical order through the formatter"), [this]()
		{
			const FGraphDslNodeSchema Schema = Schema::MakeNodeSchema(TEXT("My Node"),
				{ Schema::MakeDecl(TEXT("In"), TEXT("Any")), Schema::MakeDecl(TEXT("Source"), TEXT("Point")) },
				{ Schema::MakeDecl(TEXT("Out"), TEXT("Any")) },
				{ Schema::MakeDecl(TEXT("Alpha"), TEXT("float")) },
				{ TEXT("Operation"), TEXT("Mode") });
			/** Node types, declaration names, and determining keys are external names and use backticks.
			 * Type tokens remain bare; sections appear in in/out/params/determines order. */
			TestEqualSensitive(TEXT("full render"), *Schema.SchemaDslText,
				TEXT("(node `My Node`\n")
				TEXT("  (in (`In` Any) (`Source` Point))\n")
				TEXT("  (out (`Out` Any))\n")
				TEXT("  (params (`Alpha` float))\n")
				TEXT("  (determines `Operation` `Mode`))"));
			TestEqual(TEXT("keys returned for the planner"), Schema.DeterminingKeys.Num(), 2);
			TestEqualSensitive(TEXT("first key"), *Schema.DeterminingKeys[0], TEXT("Operation"));
		});

		It(TEXT("omits empty sections"), [this]()
		{
			TestEqualSensitive(TEXT("bare node"),
				*Schema::MakeNodeSchema(TEXT("X"), {}, {}, {}, {}).SchemaDslText,
				TEXT("(node `X`)"));
			TestEqualSensitive(TEXT("keys only"),
				*Schema::MakeNodeSchema(TEXT("X"), {}, {}, {}, { TEXT("mode") }).SchemaDslText,
				TEXT("(node `X`\n  (determines `mode`))"));
		});

		It(TEXT("keeps dialect-appended decl atoms"), [this]()
		{
			// Domains may append attributes after (Name Type), such as PCG's :dynamic flag.
			FDslForm Decl = Schema::MakeDecl(TEXT("Out"), TEXT("Any"));
			Decl.Items.Add(FDslForm::MakeSymbol(TEXT(":dynamic")));
			TArray<FDslForm> Outs;
			Outs.Add(MoveTemp(Decl));
			TestEqualSensitive(TEXT("decl atom survives"),
				*Schema::MakeNodeSchema(TEXT("X"), {}, MoveTemp(Outs), {}, {}).SchemaDslText,
				TEXT("(node `X`\n  (out (`Out` Any :dynamic)))"));
		});

		It(TEXT("keeps a reserved-word decl name inline"), [this]()
		{
			// A Branch's 'else' exec output must not reflow as a statement block.
			TestEqualSensitive(TEXT("else decl inline"),
				*Schema::MakeNodeSchema(TEXT("Branch"), {},
					{ Schema::MakeDecl(TEXT("else"), TEXT("exec")) }, {}, {}).SchemaDslText,
				TEXT("(node `Branch`\n  (out (`else` exec)))"));
		});

		It(TEXT("takes a form-typed decl slot"), [this]()
		{
			const FDslForm Decl = Schema::MakeDecl(TEXT("Kind"),
				FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("Enum")), FDslForm::MakeSymbol(TEXT("A")) }));
			TestEqualSensitive(TEXT("form type renders"),
				*FDslFormatter::FormatInline(Decl), TEXT("(`Kind` (Enum A))"));
		});
	});

	Describe(TEXT("PropertyTypeForm"), [this]()
	{
		It(TEXT("maps scalar properties to friendly tokens"), [this]()
		{
			TestEqualSensitive(TEXT("bool"), *ProbeTypeText(TEXT("bFlag")), TEXT("Bool"));
			TestEqualSensitive(TEXT("int32"), *ProbeTypeText(TEXT("Count")), TEXT("Int"));
			TestEqualSensitive(TEXT("float"), *ProbeTypeText(TEXT("Alpha")), TEXT("Float"));
			TestEqualSensitive(TEXT("string"), *ProbeTypeText(TEXT("Label")), TEXT("String"));
			TestEqualSensitive(TEXT("name"), *ProbeTypeText(TEXT("Id")), TEXT("Name"));
		});

		It(TEXT("lists an enum's writable values"), [this]()
		{
			// Hidden entries and the generated MAX sentinel are not writable.
			TestEqualSensitive(TEXT("enum values"), *ProbeTypeText(TEXT("Kind")), TEXT("(Enum Alpha Beta)"));
		});

		It(TEXT("maps core structs, containers, and references"), [this]()
		{
			TestEqualSensitive(TEXT("vector token"), *ProbeTypeText(TEXT("Offset")), TEXT("Vector"));
			TestEqualSensitive(TEXT("array"), *ProbeTypeText(TEXT("Weights")), TEXT("(Array Double)"));
			TestEqualSensitive(TEXT("map"), *ProbeTypeText(TEXT("Ranks")), TEXT("(Map String Int)"));
			TestEqualSensitive(TEXT("soft object"), *ProbeTypeText(TEXT("Ref")), TEXT("(SoftObject /Script/CoreUObject.Object)"));
			TestEqualSensitive(TEXT("instanced object"), *ProbeTypeText(TEXT("Inst")), TEXT("(Instanced /Script/CoreUObject.Object)"));
			TestEqualSensitive(TEXT("class"), *ProbeTypeText(TEXT("MetaKind")), TEXT("(Class /Script/CoreUObject.Object)"));
		});

		It(TEXT("renders one field level of a plain struct"), [this]()
		{
			TestEqualSensitive(TEXT("struct fields"), *ProbeTypeText(TEXT("Inner")),
				TEXT("(Struct GraphDslTestSchemaInner (`A` Int) (`B` Vector))"));
		});

		It(TEXT("prefers the dialect hook at any depth"), [this]()
		{
			const Schema::FPropertyTypeHook Hook = [](const FProperty& Property, FDslForm& OutForm)
			{
				const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
				if (StructProperty && StructProperty->Struct == TBaseStructure<FVector>::Get())
				{
					OutForm = FDslForm::MakeSymbol(TEXT("Vec"));
					return true;
				}
				return false;
			};
			TestEqualSensitive(TEXT("top-level hook"), *ProbeTypeText(TEXT("Offset"), Hook), TEXT("Vec"));
			TestEqualSensitive(TEXT("nested hook"), *ProbeTypeText(TEXT("Inner"), Hook),
				TEXT("(Struct GraphDslTestSchemaInner (`A` Int) (`B` Vec))"));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
