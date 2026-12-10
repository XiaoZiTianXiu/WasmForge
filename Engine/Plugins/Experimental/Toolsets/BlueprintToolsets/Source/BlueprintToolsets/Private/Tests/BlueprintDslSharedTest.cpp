// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslRaise.h"
#include "BlueprintDslShared.h"

#include "GraphDsl/DslCommentHeader.h"
#include "GraphDsl/DslFormatter.h"
#include "K2Node_CallFunction.h"
#include "K2Node_VariableSet.h"
#include "Kismet/KismetMathLibrary.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslSharedTestScope
{

using namespace BlueprintDslTest;
using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

FBpPinFacts Facts(EBpPinCategory Category, bool bIsReference = false)
{
	FBpPinFacts Result;
	Result.Category = Category;
	Result.bIsReference = bIsReference;
	return Result;
}

// Unit coverage for helpers shared by raise and lower.
BEGIN_DEFINE_SPEC(FBlueprintDslSharedSpec, "GraphDsl.Blueprint.Shared", BlueprintDslTest::SpecFlags)
	FBlueprintFixtures Fixtures;
END_DEFINE_SPEC(FBlueprintDslSharedSpec)

void FBlueprintDslSharedSpec::Define()
{
	AfterEach([this]() { Fixtures.Release(); });

	Describe(TEXT("Helpers"), [this]()
	{
		It(TEXT("orders numbered paths numerically"), [this]()
		{
			// Hoist emission order must survive object auto-numbering past _9.
			TestTrue(TEXT("9 before 10"), NumericPathLess(TEXT("/T/Node_9"), TEXT("/T/Node_10")));
			TestFalse(TEXT("10 not before 9"), NumericPathLess(TEXT("/T/Node_10"), TEXT("/T/Node_9")));
			TestTrue(TEXT("2 before 10"), NumericPathLess(TEXT("/T/Node_2"), TEXT("/T/Node_10")));
			TestTrue(TEXT("later run decides"), NumericPathLess(TEXT("/T/A10B2"), TEXT("/T/A10B10")));
			TestTrue(TEXT("non-digit tail compares as text"), NumericPathLess(TEXT("/T/Alpha"), TEXT("/T/Beta")));
			TestTrue(TEXT("prefix sorts first"), NumericPathLess(TEXT("/T/Node"), TEXT("/T/Node_2")));
			TestFalse(TEXT("equal is not less"), NumericPathLess(TEXT("/T/Node_3"), TEXT("/T/Node_3")));
			// Equal values with different leading zeros stay a total order.
			TestTrue(TEXT("fewer leading zeros first"), NumericPathLess(TEXT("/T/Node_2"), TEXT("/T/Node_002")));
			TestFalse(TEXT("and not the reverse"), NumericPathLess(TEXT("/T/Node_002"), TEXT("/T/Node_2")));
		});

		It(TEXT("maps generic operator ids to sugar and back"), [this]()
		{
			auto Generic = [](const FString& TypeId) -> FString
			{
				const FString* Found = FindOpForTypeId(TypeId);
				return Found ? *Found : FString(TEXT("<none>"));
			};
			/** Only the generic ids are creatable, so only they resolve to sugar. A concrete
			 *  overload's display title never reaches the text. */
			TestEqualSensitive(TEXT("tabled operator"), Generic(TEXT("Utilities|Operators|Divide")), FString(TEXT("/")));
			TestEqualSensitive(TEXT("comparison"), Generic(TEXT("Utilities|Operators|Equal(==)")), FString(TEXT("==")));
			const UFunction* BooleanAnd = UKismetMathLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetMathLibrary, BooleanAND));
			TestEqualSensitive(TEXT("boolean op"), BooleanAnd ? Generic(UE::BlueprintReferences::GetMemberReference(*BooleanAnd, nullptr)) : FString(), FString(TEXT("and")));
			TestEqualSensitive(TEXT("overload title is not an id"), Generic(TEXT("Math|Float|float+float")), FString(TEXT("<none>")));
			TestEqualSensitive(TEXT("plain function stays a call"), Generic(TEXT("Math|Float|SafeDivide")), FString(TEXT("<none>")));
			const FString* Equality = GenericTypeIdForOp(TEXT("=="));
			TestEqualSensitive(TEXT("op back to generic id"), Equality ? *Equality : FString(TEXT("<none>")),
				FString(TEXT("Utilities|Operators|Equal(==)")));
		});

		It(TEXT("classifies pin defaults by pin facts"), [this]()
		{
			auto Rendered = [](const TCHAR* Value, EBpPinCategory Category, bool bIsReference = false)
			{
				return FDslFormatter::FormatInline(PinDefaultForm(Value, TEXT(""), Facts(Category, bIsReference)));
			};
			TestEqualSensitive(TEXT("bool true"), Rendered(TEXT("true"), EBpPinCategory::Bool), FString(TEXT("true")));
			TestEqualSensitive(TEXT("bool True"), Rendered(TEXT("True"), EBpPinCategory::Bool), FString(TEXT("true")));
			TestEqualSensitive(TEXT("bool false"), Rendered(TEXT("false"), EBpPinCategory::Bool), FString(TEXT("false")));
			TestEqualSensitive(TEXT("string"), Rendered(TEXT("hi"), EBpPinCategory::String), FString(TEXT("\"hi\"")));
			TestEqualSensitive(TEXT("by-ref string"), Rendered(TEXT("alpha"), EBpPinCategory::String, true), FString(TEXT("\"alpha\"")));
			TestEqualSensitive(TEXT("name"), Rendered(TEXT("MyName"), EBpPinCategory::Name), FString(TEXT("\"MyName\"")));
			TestEqualSensitive(TEXT("text"), Rendered(TEXT("hello"), EBpPinCategory::Text), FString(TEXT("\"hello\"")));
			TestEqualSensitive(TEXT("float"), Rendered(TEXT("3.14"), EBpPinCategory::Real), FString(TEXT("3.14")));
			TestEqualSensitive(TEXT("int"), Rendered(TEXT("42"), EBpPinCategory::Int), FString(TEXT("42")));
			TestEqualSensitive(TEXT("empty real"), Rendered(TEXT(""), EBpPinCategory::Real), FString(TEXT("0.0")));
			TestEqualSensitive(TEXT("real stored as a whole number"), Rendered(TEXT("360"), EBpPinCategory::Real), FString(TEXT("360.0")));
			TestEqualSensitive(TEXT("empty int"), Rendered(TEXT(""), EBpPinCategory::Int), FString(TEXT("0")));
			TestEqualSensitive(TEXT("enum quoted"), Rendered(TEXT("AlwaysSpawn"), EBpPinCategory::Byte), FString(TEXT("\"AlwaysSpawn\"")));
			TestEqualSensitive(TEXT("class path quoted"), Rendered(TEXT("/Script/Engine.StaticMeshActor"), EBpPinCategory::Object), FString(TEXT("\"/Script/Engine.StaticMeshActor\"")));
			// An unset reference reads as null; lowering stores it as an empty default.
			TestEqualSensitive(TEXT("empty object reference"), Rendered(TEXT(""), EBpPinCategory::Object), FString(TEXT("null")));
			TestEqualSensitive(TEXT("empty class reference"), Rendered(TEXT(""), EBpPinCategory::Class), FString(TEXT("null")));
			TestEqualSensitive(TEXT("empty soft object reference"), Rendered(TEXT(""), EBpPinCategory::SoftObject), FString(TEXT("null")));
			TestEqualSensitive(TEXT("empty soft class reference"), Rendered(TEXT(""), EBpPinCategory::SoftClass), FString(TEXT("null")));
			TestEqualSensitive(TEXT("empty interface"), Rendered(TEXT(""), EBpPinCategory::Interface), FString(TEXT("null")));
			TestEqualSensitive(TEXT("empty by-ref object"), Rendered(TEXT(""), EBpPinCategory::Object, true), FString(TEXT("null")));
			// A numeric pin keeps the numeric spelling, by-ref qualifier or not.
			TestEqualSensitive(TEXT("empty by-ref float"), Rendered(TEXT(""), EBpPinCategory::Real, true), FString(TEXT("0.0")));
		});

		It(TEXT("classifies stored pin text with the core atom grammar"), [this]()
		{
			auto Kind = [](const TCHAR* Value)
			{
				return PinDefaultForm(Value, TEXT("int"), FBpPinFacts()).Kind;
			};
			TestTrue(TEXT("1_0 is Int"), Kind(TEXT("1_0")) == EDslFormKind::Int);
			TestEqual(TEXT("1_0 canonicalizes"), PinDefaultForm(TEXT("1_0"), TEXT("int"), FBpPinFacts()).IntValue, static_cast<int64>(10));
			TestTrue(TEXT("_1 quotes"), Kind(TEXT("_1")) == EDslFormKind::String);
			TestTrue(TEXT("1__0 quotes"), Kind(TEXT("1__0")) == EDslFormKind::String);
			TestTrue(TEXT("1_ quotes"), Kind(TEXT("1_")) == EDslFormKind::String);
			TestTrue(TEXT("' 1 ' quotes (padding is part of the text)"), Kind(TEXT(" 1 ")) == EDslFormKind::String);
			TestTrue(TEXT("+5 is Int"), Kind(TEXT("+5")) == EDslFormKind::Int);
			TestTrue(TEXT("1.5 is Float"), Kind(TEXT("1.5")) == EDslFormKind::Float);
			TestTrue(TEXT(".5 is Float"), Kind(TEXT(".5")) == EDslFormKind::Float);
			TestTrue(TEXT("5. is Float"), Kind(TEXT("5.")) == EDslFormKind::Float);
			TestTrue(TEXT(". quotes"), Kind(TEXT(".")) == EDslFormKind::String);
			TestTrue(TEXT("+.5 is Float"), Kind(TEXT("+.5")) == EDslFormKind::Float);
			TestTrue(TEXT("1e+5 is Float"), Kind(TEXT("1e+5")) == EDslFormKind::Float);
			TestTrue(TEXT("1e quotes"), Kind(TEXT("1e")) == EDslFormKind::String);
			TestTrue(TEXT("inf is Float"), Kind(TEXT("inf")) == EDslFormKind::Float);
			TestTrue(TEXT("Infinity is Float"), Kind(TEXT("Infinity")) == EDslFormKind::Float);
			TestTrue(TEXT("nan is Float"), Kind(TEXT("nan")) == EDslFormKind::Float);
			TestTrue(TEXT("e5 quotes"), Kind(TEXT("e5")) == EDslFormKind::String);
			TestTrue(TEXT("1_0.5 is Float"), Kind(TEXT("1_0.5")) == EDslFormKind::Float);
			TestTrue(TEXT("FALSE quotes on a generic pin"), Kind(TEXT("FALSE")) == EDslFormKind::String);
			TestTrue(TEXT("beyond int64 is Float"), Kind(TEXT("99999999999999999999")) == EDslFormKind::Float);
		});

		It(TEXT("delimits graph-owned names and keeps safe local names bare"), [this]()
		{
			auto Emitted = [](const FDslForm& Form)
			{
				return FDslFormatter::FormatInline(Form);
			};
			// A graph-owned name carries backticks whether or not its text could stand bare.
			TestEqualSensitive(TEXT("graph name"), Emitted(GraphName(TEXT("MyVar"))), FString(TEXT("`MyVar`")));
			TestEqualSensitive(TEXT("spaced graph name"), Emitted(GraphName(TEXT("My Var"))), FString(TEXT("`My Var`")));
			TestEqualSensitive(TEXT("type id"), Emitted(GraphName(TEXT("KismetSystemLibrary.PrintString"))),
				FString(TEXT("`KismetSystemLibrary.PrintString`")));
			TestEqualSensitive(TEXT("pin keyword"), Emitted(KeywordName(TEXT("Is Valid"))), FString(TEXT(":`Is Valid`")));
			// A local name stays bare while it can be represented safely as one atom.
			TestEqualSensitive(TEXT("plain local"), Emitted(LocalName(TEXT("_value"))), FString(TEXT("_value")));
			TestEqualSensitive(TEXT("unicode local"), Emitted(LocalName(TEXT("Vélocité"))), FString(TEXT("Vélocité")));
			TestEqualSensitive(TEXT("spaced local"), Emitted(LocalName(TEXT("My Var"))), FString(TEXT("`My Var`")));
			TestEqualSensitive(TEXT("int-lookalike local"), Emitted(LocalName(TEXT("01"))), FString(TEXT("`01`")));
			TestEqualSensitive(TEXT("bool-lookalike local"), Emitted(LocalName(TEXT("true"))), FString(TEXT("`true`")));
			TestEqualSensitive(TEXT("float-lookalike local"), Emitted(LocalName(TEXT("inf"))), FString(TEXT("`inf`")));
			// An unsafe type path is a string value, not a backticked graph name.
			TestEqualSensitive(TEXT("type path"), Emitted(Values::BareOrString(TEXT("/Script/Engine.Actor"))), FString(TEXT("/Script/Engine.Actor")));
			TestEqualSensitive(TEXT("spaced type path"), Emitted(Values::BareOrString(TEXT("Foo Structure"))), FString(TEXT("\"Foo Structure\"")));
		});

		It(TEXT("renders comment tags through the core emitter with the dialect's default color"), [this]()
		{
			auto Lines = [](const FString& Text, const FLinearColor& Color, int32 FontSize)
			{
				return BuildCommentHeaderLines(Text, Color, FontSize, BpDefaultCommentColor);
			};
			TestEqualSensitive(TEXT("five-slot white 48"), Lines(TEXT("Setup"), FLinearColor(1, 1, 1, 1), 48)[0], FString(TEXT("[1 1 1 1 48] Setup")));
			TestEqualSensitive(TEXT("three-slot opaque"), Lines(TEXT("Setup"), FLinearColor(0.2f, 0.5f, 1.0f, 1.0f), 18)[0], FString(TEXT("[0.2 0.5 1] Setup")));
			TestEqualSensitive(TEXT("four-slot translucent"), Lines(TEXT("Setup"), FLinearColor(0.2f, 0.5f, 1.0f, 0.25f), 18)[0], FString(TEXT("[0.2 0.5 1 0.25] Setup")));
			TestEqualSensitive(TEXT("default color emits no tag"), Lines(TEXT("Setup"), FLinearColor(0.15f, 0.15f, 0.15f, 0.5f), 18)[0], FString(TEXT("Setup")));
		});

		It(TEXT("sanitizes pin names and increments/inverts expressions"), [this]()
		{
			TestEqualSensitive(TEXT("sanitize spaced"), SanitizePinName(TEXT("As Static Mesh Actor")), FString(TEXT("as_static_mesh_actor")));
			TestEqualSensitive(TEXT("sanitize return"), SanitizePinName(TEXT("Return Value")), FString(TEXT("return_value")));
			TestEqualSensitive(TEXT("sanitize empty"), SanitizePinName(TEXT("")), FString(TEXT("tmp")));
			auto Rendered = [](const FDslForm& Form)
			{
				return FDslFormatter::FormatInline(Form);
			};
			TestEqualSensitive(TEXT("increment int"), Rendered(IncrementExpr(FDslForm::MakeInt(4))), FString(TEXT("5")));
			TestEqualSensitive(TEXT("increment expr"), Rendered(IncrementExpr(FDslForm::MakeSymbol(TEXT("n")))), FString(TEXT("(+ n 1)")));
			TestEqualSensitive(TEXT("invert wraps"), Rendered(InvertExpr(FDslForm::MakeSymbol(TEXT("x")))), FString(TEXT("(not x)")));
			const FDslForm NotX = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("not")), FDslForm::MakeSymbol(TEXT("x")) });
			TestEqualSensitive(TEXT("invert strips"), Rendered(InvertExpr(NotX)), FString(TEXT("x")));
		});
	});

	// A node the library cannot name reads as a bare-| marker and never expands against the palette.
	Describe(TEXT("TypeIdResolution"), [this]()
	{
		It(TEXT("keeps a bare name as the unresolved marker instead of completing it"), [this]()
		{
			TestKit::TGraphDslAssetFixture<UBlueprint> Fixture(TEXT("/Temp/GraphDslSharedPalette"), TEXT("PaletteBP"),
				[this](UPackage* Package, const TCHAR* AssetName) { return Fixtures.Make(Package, AssetName); });
			FBlueprintDslOps Ops;
			FBlueprintDslRaise::FSetup Setup;
			Setup.Ops = &Ops;
			Setup.Graph = FBlueprintEditorUtils::FindEventGraph(Fixture.Asset);
			FBlueprintDslRaise Raiser(Setup);
			// A unique palette title would once have completed to its member reference.
			for (const TCHAR* Marker : { TEXT("|MakeLiteralInt"), TEXT("|IsValid"), TEXT("|K2_AddActorWorldOffset"), TEXT("|DslWhatever") })
			{
				FBlueprintDslNodeInfo Info;
				Info.TypeId = Marker;
				Info.NodeClass = UK2Node_CallFunction::StaticClass()->GetName();
				TestEqualSensitive(FString::Printf(TEXT("%s stays as written"), Marker), Raiser.ResolveEmitTypeId(Info), FString(Marker));
			}
		});

		It(TEXT("labels entries from the library's entry identities"), [this]()
		{
			using namespace UE::BlueprintReferences;
			TestKit::TGraphDslAssetFixture<UBlueprint> Fixture(TEXT("/Temp/GraphDslSharedEntries"), TEXT("EntriesBP"),
				[this](UPackage* Package, const TCHAR* AssetName) { return Fixtures.Make(Package, AssetName); });
			FBlueprintDslOps Ops;
			UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Fixture.Asset);
			FString Error;
			const FString Fire = FString(UE::BlueprintReferences::CustomEventPrefix) + TEXT("Fire");
			UEdGraphNode* Custom = CreateEntryPoint(*Graph, MakeReference(EReferenceVerb::Entry, Fire), FVector2D::ZeroVector, Error);
			if (TestNotNull(*Error, Custom))
			{
				const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Custom);
				TestEqualSensitive(TEXT("the type id is the library's reference"), Info.TypeId, GetNodeReference(*Custom));
				TestEqualSensitive(TEXT("a custom event labels bare"), EntryLabelFor(Info), FString(TEXT("Fire")));
			}
			const FString Odd = FString(UE::BlueprintReferences::CustomEventPrefix) + TEXT("My|Event");
			UEdGraphNode* Dotted = CreateEntryPoint(*Graph, MakeReference(EReferenceVerb::Entry, Odd), FVector2D::ZeroVector, Error);
			if (TestNotNull(*Error, Dotted))
			{
				TestEqualSensitive(TEXT("a name that would read as another entry keeps its prefix"), EntryLabelFor(Ops.GetNodeInfo(Dotted)), Odd);
			}
		});

		It(TEXT("emits a reference with its verb split off"), [this]()
		{
			FBlueprintDslNodeInfo Info;
			Info.NodeClass = UK2Node_VariableSet::StaticClass()->GetName();
			Info.TypeId = UE::BlueprintReferences::MakeReference(UE::BlueprintReferences::EReferenceVerb::Set, FString(UE::BlueprintReferences::SelfOwner) + UE::BlueprintReferences::MemberSeparator + TEXT("Health"));
			FBlueprintDslRaise::FSetup Setup;
			FBlueprintDslRaise Raiser(Setup);
			TestEqualSensitive(TEXT("the head is the member"), Raiser.ResolveEmitTypeId(Info), FString(UE::BlueprintReferences::SelfOwner) + UE::BlueprintReferences::MemberSeparator + TEXT("Health"));
			TestEqualSensitive(TEXT("the verb is the library's word"), FString(FBlueprintDslRaise::EmitVerbFor(Info)), FString(UE::BlueprintReferences::VerbWord(UE::BlueprintReferences::EReferenceVerb::Set)));
		});
	});
}
} // namespace BlueprintDslSharedTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
