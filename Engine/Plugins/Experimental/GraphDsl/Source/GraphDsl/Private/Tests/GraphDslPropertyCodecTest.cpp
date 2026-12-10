// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Package.h"

#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslValueForms.h"
#include "GraphDsl/GraphDslPropertyCodec.h"
#include "Tests/GraphDslCodecTestObject.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslPropertyCodecSpec, "GraphDsl.Core.PropertyCodec", GraphDslTest::Flags)
	UGraphDslCodecTestObject* Target = nullptr;

	FProperty* Prop(const TCHAR* Name) const
	{
		return UGraphDslCodecTestObject::StaticClass()->FindPropertyByName(FName(Name));
	}

	bool Write(const TCHAR* Name, const FDslForm& Value, FString* OutError = nullptr)
	{
		FString Error;
		const bool bOk = Props::WriteProperty(Target, Prop(Name), Value, Error);
		if (OutError)
		{
			*OutError = Error;
		}
		return bOk;
	}

	Props::EReadResult Read(const TCHAR* Name, FDslForm& OutForm)
	{
		FString Error;
		return Props::ReadProperty(Target, Prop(Name), GetDefault<UGraphDslCodecTestObject>(), OutForm, Error);
	}
END_DEFINE_SPEC(FGraphDslPropertyCodecSpec)

void FGraphDslPropertyCodecSpec::Define()
{
	BeforeEach([this]()
	{
		Target = NewObject<UGraphDslCodecTestObject>(GetTransientPackage());
	});

	Describe(TEXT("ScalarsAndDefaults"), [this]()
	{
		It(TEXT("round-trips scalars and omits values at the CDO default"), [this]()
		{
			FDslForm Form;
			TestTrue(TEXT("untouched int is at default"), Read(TEXT("Count"), Form) == Props::EReadResult::AtDefault);

			TestTrue(TEXT("write bool"), Write(TEXT("bFlag"), FDslForm::MakeBool(true)));
			TestTrue(TEXT("write int"), Write(TEXT("Count"), FDslForm::MakeInt(42)));
			TestTrue(TEXT("write float"), Write(TEXT("Scale"), FDslForm::MakeFloat(0.25)));
			TestTrue(TEXT("write string"), Write(TEXT("Label"), FDslForm::MakeString(TEXT("hello there"))));
			TestTrue(TEXT("write name"), Write(TEXT("Id"), FDslForm::MakeSymbol(TEXT("MyName"))));

			TestTrue(TEXT("bool reads"), Read(TEXT("bFlag"), Form) == Props::EReadResult::Value && Form.bBoolValue);
			TestTrue(TEXT("int reads"), Read(TEXT("Count"), Form) == Props::EReadResult::Value && Form.IntValue == 42);
			TestTrue(TEXT("float reads"), Read(TEXT("Scale"), Form) == Props::EReadResult::Value && Form.FloatValue == 0.25);
			TestTrue(TEXT("string reads"), Read(TEXT("Label"), Form) == Props::EReadResult::Value && Form.StringValue == TEXT("hello there"));
			TestTrue(TEXT("name reads as symbol"), Read(TEXT("Id"), Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::Symbol && Form.StringValue == TEXT("MyName"));
		});

		// Key reuse on an edit is the engine's call (GetTextIdForEdit), so only the codec's own rules are checked.
		It(TEXT("keeps unchanged text as it was and writes edited text as localizable"), [this]()
		{
			Target->Caption = FText::AsLocalizable_Advanced(TEXT("Ns"), TEXT("Key"), TEXT("hello"));
			TestTrue(TEXT("write same text"), Write(TEXT("Caption"), FDslForm::MakeString(TEXT("hello"))));
			TestEqual(TEXT("unchanged text keeps its key"), FTextInspector::GetKey(Target->Caption).Get(FString()), FString(TEXT("Key")));
			TestTrue(TEXT("write edited text"), Write(TEXT("Caption"), FDslForm::MakeString(TEXT("bye"))));
			TestEqual(TEXT("edited text has the new source"), Target->Caption.BuildSourceString(), FString(TEXT("bye")));
			TestTrue(TEXT("edited text is localizable"), !Target->Caption.IsCultureInvariant() && !FTextInspector::GetKey(Target->Caption).Get(FString()).IsEmpty());
		});

		It(TEXT("reads a struct that differs only in a transient field as at default"), [this]()
		{
			Target->Nested.bShown = true;
			FDslForm Form;
			TestTrue(TEXT("at default"), Read(TEXT("Nested"), Form) == Props::EReadResult::AtDefault);
		});

		It(TEXT("reads a name that cannot stand as a bare atom as a string"), [this]()
		{
			/** FName values use string literals when their text cannot be represented as a bare atom.
			 * The rendering must still parse as one value. */
			TestTrue(TEXT("write name"), Write(TEXT("Id"), FDslForm::MakeString(TEXT("My Name"))));
			FDslForm Form;
			TestTrue(TEXT("reads as a string"), Read(TEXT("Id"), Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::String && Form.StringValue == TEXT("My Name"));

			const FString Text = FDslFormatter::FormatInline(Form);
			TestEqual(TEXT("renders as a string literal"), Text, FString(TEXT("\"My Name\"")));
			const TArray<FDslForm> Reparsed = GraphDslTest::ParseOk(Text);
			if (TestEqual(TEXT("one atom"), Reparsed.Num(), 1))
			{
				TestTrue(TEXT("round-trips to the same form"), Reparsed[0].Equals(Form));
			}
		});

		It(TEXT("reads an enum entry whose name spells a literal as a string"), [this]()
		{
			Target->Kind = EGraphDslCodecTestKind::Inf;
			FDslForm Form;
			TestTrue(TEXT("reads as a string"), Read(TEXT("Kind"), Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::String && Form.StringValue == TEXT("Inf"));

			const TArray<FDslForm> Reparsed = GraphDslTest::ParseOk(FDslFormatter::FormatInline(Form));
			if (TestEqual(TEXT("one atom"), Reparsed.Num(), 1))
			{
				TestTrue(TEXT("round-trips to the same form"), Reparsed[0].Equals(Form));
			}
			Target->Kind = EGraphDslCodecTestKind::Normal;
			TestTrue(TEXT("write entry"), Write(TEXT("Kind"), Form));
			TestTrue(TEXT("entry selected"), Target->Kind == EGraphDslCodecTestKind::Inf);
		});

		It(TEXT("rejects an out-of-range integer without writing"), [this]()
		{
			FString Error;
			TestFalse(TEXT("300 into a byte fails"), Write(TEXT("Byte"), FDslForm::MakeInt(300), &Error));
			TestTrue(TEXT("names the range"), Error.Contains(TEXT("out of range")));
			FDslForm Form;
			TestTrue(TEXT("byte untouched"), Read(TEXT("Byte"), Form) == Props::EReadResult::AtDefault);
		});
	});

	Describe(TEXT("StructsAndContainers"), [this]()
	{
		It(TEXT("round-trips a vector tuple and a generic struct form"), [this]()
		{
			TestTrue(TEXT("write vector"), Write(TEXT("Location"), FDslForm::MakeList({
				FDslForm::MakeInt(1), FDslForm::MakeInt(2), FDslForm::MakeInt(3)})));
			FDslForm Form;
			TestTrue(TEXT("vector reads as tuple"), Read(TEXT("Location"), Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::List && Form.Items.Num() == 3
				&& Form.Items[2].Kind == EDslFormKind::Float && Form.Items[2].FloatValue == 3.0);

			TestTrue(TEXT("write struct form"), Write(TEXT("Nested"), FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("struct")),
				FDslForm::MakeSymbol(TEXT(":Count")), FDslForm::MakeInt(9),
				FDslForm::MakeSymbol(TEXT(":Label")), FDslForm::MakeString(TEXT("x"))})));
			TestTrue(TEXT("struct reads with non-default fields"), Read(TEXT("Nested"), Form) == Props::EReadResult::Value
				&& Form.Items.Num() == 5 && Form.Items[0].StringValue == TEXT("struct"));
		});

		It(TEXT("carries a struct field's keyword as a name so the author's spelling survives"), [this]()
		{
			TestTrue(TEXT("write struct form"), Write(TEXT("Nested"), FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("struct")),
				FDslForm::MakeSymbol(TEXT(":Count")), FDslForm::MakeInt(9),
				FDslForm::MakeSymbol(TEXT(":Label")), FDslForm::MakeString(TEXT("x"))})));
			FDslForm Form;
			if (!TestTrue(TEXT("struct reads"), Read(TEXT("Nested"), Form) == Props::EReadResult::Value))
			{
				return;
			}
			for (int32 Index = 1; Index + 1 < Form.Items.Num(); Index += 2)
			{
				TestTrue(*FString::Printf(TEXT("%s is a name"), *Form.Items[Index].StringValue),
					Form.Items[Index].bExternalName);
			}
			const TArray<FDslForm> Reparsed = GraphDslTest::ParseOk(FDslFormatter::FormatInline(Form));
			if (TestEqual(TEXT("one form"), Reparsed.Num(), 1))
			{
				TestTrue(TEXT("round-trips to the same form"), Reparsed[0].Equals(Form));
			}

			/** Backticks keep a multi-word field name inside one keyword instead of splitting it into
			 * separate atoms. */
			const FDslForm Spaced = FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("struct")),
				FDslForm::MakeExternalName(TEXT(":My Field")), FDslForm::MakeInt(9)});
			const TArray<FDslForm> SpacedBack = GraphDslTest::ParseOk(FDslFormatter::FormatInline(Spaced));
			if (!TestEqual(TEXT("one spaced form"), SpacedBack.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("is a struct form"), Values::IsStructForm(SpacedBack[0]));
			TArray<TPair<FString, const FDslForm*>> Pairs;
			if (TestTrue(TEXT("pairs parse"), Values::ParseStructPairs(SpacedBack[0], Pairs))
				&& TestEqual(TEXT("one pair"), Pairs.Num(), 1))
			{
				TestEqual(TEXT("field name intact"), Pairs[0].Key, FString(TEXT("My Field")));
				TestEqual(TEXT("field value intact"), Pairs[0].Value->IntValue, (int64)9);
			}
		});

		It(TEXT("round-trips array, set, and map"), [this]()
		{
			TestTrue(TEXT("write array"), Write(TEXT("Values"), FDslForm::MakeArray({
				FDslForm::MakeInt(1), FDslForm::MakeInt(2)})));
			TestTrue(TEXT("write set"), Write(TEXT("Tags"), FDslForm::MakeArray({
				FDslForm::MakeSymbol(TEXT("A")), FDslForm::MakeSymbol(TEXT("B"))})));
			TestTrue(TEXT("write map"), Write(TEXT("Weights"), FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("map")),
				FDslForm::MakeList({FDslForm::MakeString(TEXT("a")), FDslForm::MakeInt(1)}),
				FDslForm::MakeList({FDslForm::MakeString(TEXT("b")), FDslForm::MakeInt(2)})})));

			FDslForm Form;
			TestTrue(TEXT("array reads"), Read(TEXT("Values"), Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::Array && Form.Items.Num() == 2);
			TestTrue(TEXT("set reads"), Read(TEXT("Tags"), Form) == Props::EReadResult::Value && Form.Items.Num() == 2);
			TestTrue(TEXT("map reads in order"), Read(TEXT("Weights"), Form) == Props::EReadResult::Value
				&& Form.Items.Num() == 3 && Form.Items[1].Items[0].StringValue == TEXT("a"));
		});

		It(TEXT("reads and writes a bare struct value and names a tuple's struct by arity"), [this]()
		{
			FString Error;
			FVector Vector = FVector::ZeroVector;
			TestTrue(TEXT("write tuple"), Props::WriteStructValue(TBaseStructure<FVector>::Get(), &Vector,
				FDslForm::MakeList({ FDslForm::MakeInt(1), FDslForm::MakeInt(2), FDslForm::MakeInt(3) }), Error));
			TestTrue(TEXT("vector written"), Vector == FVector(1.0, 2.0, 3.0));
			FDslForm Form;
			TestTrue(TEXT("vector reads as a tuple"),
				Props::ReadStructValue(TBaseStructure<FVector>::Get(), &Vector, Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::List && Form.Items.Num() == 3 && Form.Items[1].FloatValue == 2.0);
			FRotator Rotator = FRotator::ZeroRotator;
			TestTrue(TEXT("write rotator struct form"), Props::WriteStructValue(TBaseStructure<FRotator>::Get(), &Rotator,
				FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("struct")), FDslForm::MakeSymbol(TEXT(":Yaw")), FDslForm::MakeInt(90) }), Error));
			TestTrue(TEXT("rotator written"), Rotator.Yaw == 90.0);
			TestTrue(TEXT("rotator reads as a struct form with default fields omitted"),
				Props::ReadStructValue(TBaseStructure<FRotator>::Get(), &Rotator, Form) == Props::EReadResult::Value
				&& Values::IsStructForm(Form) && Form.Items.Num() == 3);
			TestTrue(TEXT("three components denote a vector"), Props::TupleStruct(3) == TBaseStructure<FVector>::Get());
			TestTrue(TEXT("two components denote a 2D vector"), Props::TupleStruct(2) == TBaseStructure<FVector2D>::Get());
			TestTrue(TEXT("four components are ambiguous"), Props::TupleStruct(4) == nullptr);
		});

		// Split pins name a nested Transform's members as MakeTransform does, at any depth.
		It(TEXT("spells a bare value's nested members as native Make/Break parameters"), [this]()
		{
			FString Error;
			FGraphDslCodecTestPose Pose;
			TestTrue(TEXT("a nested :Location writes"), Props::WriteStructValue(FGraphDslCodecTestPose::StaticStruct(), &Pose,
				FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("struct")), FDslForm::MakeSymbol(TEXT(":Transform")),
					FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("struct")), FDslForm::MakeSymbol(TEXT(":Location")),
						FDslForm::MakeList({ FDslForm::MakeInt(1), FDslForm::MakeInt(2), FDslForm::MakeInt(3) }) }) }), Error));
			TestTrue(TEXT("translation written"), Pose.Transform.GetTranslation() == FVector(1.0, 2.0, 3.0));
			FDslForm Form;
			TestTrue(TEXT("reads back as :Location"),
				Props::ReadStructValue(FGraphDslCodecTestPose::StaticStruct(), &Pose, Form) == Props::EReadResult::Value
				&& Form.Items.Num() == 3 && Form.Items[2].Items.Num() == 3 && Form.Items[2].Items[1].StringValue == TEXT(":Location"));
		});

		/** GameplayTag's Break returns the tag name rather than exposing outputs, and its Make takes
		 *  the tag itself, so neither can carry the value. Found by path: GraphDsl does not link GameplayTags. */
		It(TEXT("round-trips a bare value whose native Make/Break cannot carry it"), [this]()
		{
			const UScriptStruct* TagStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/GameplayTags.GameplayTag"));
			const FNameProperty* TagName = TagStruct ? CastField<FNameProperty>(TagStruct->FindPropertyByName(TEXT("TagName"))) : nullptr;
			if (!TagStruct || !TagName)
			{
				AddError(TEXT("GameplayTag has no TagName field"));
				return;
			}
			const FName Expected(TEXT("GraphDsl.CodecTest.UnusableNativePair"));
			Props::FStructScratch Source(*TagStruct);
			TagName->SetPropertyValue_InContainer(Source.Get(), Expected);
			FDslForm Form;
			TestTrue(TEXT("tag reads"), Props::ReadStructValue(TagStruct, Source.Get(), Form) == Props::EReadResult::Value);
			TestTrue(TEXT("tag reads with its name"), Values::IsStructForm(Form) && Form.Items.Num() == 3);
			FString Error;
			Props::FStructScratch Written(*TagStruct);
			TestTrue(TEXT("tag writes back"), Props::WriteStructValue(TagStruct, Written.Get(), Form, Error));
			TestEqual(TEXT("tag name survives"), TagName->GetPropertyValue_InContainer(Written.Get()), Expected);
		});

		// Native Make/Break take float components, so a stored property must not pass through them.
		It(TEXT("rewrites a rotator and a transform property exactly from their own text"), [this]()
		{
			const FRotator Rotation(0.0, 12.3456789012, 0.0);
			const FTransform Transform(FQuat(FVector(1.0, 2.0, 3.0).GetSafeNormal(), 0.7), FVector(1.0, 2.0, 3.0), FVector(1.0, 1.0, 2.0));
			Target->Rotation = Rotation;
			Target->Transform = Transform;
			FDslForm RotationForm;
			FDslForm TransformForm;
			TestTrue(TEXT("rotator reads"), Read(TEXT("Rotation"), RotationForm) == Props::EReadResult::Value);
			TestTrue(TEXT("transform reads"), Read(TEXT("Transform"), TransformForm) == Props::EReadResult::Value);
			Target->Rotation = FRotator::ZeroRotator;
			Target->Transform = FTransform::Identity;
			TestTrue(TEXT("rotator writes"), Write(TEXT("Rotation"), RotationForm));
			TestTrue(TEXT("transform writes"), Write(TEXT("Transform"), TransformForm));
			TestTrue(TEXT("rotator is unchanged"), Target->Rotation == Rotation);
			TestTrue(TEXT("transform is unchanged"), Target->Transform.Equals(Transform, 0.0));
		});

		It(TEXT("round-trips an instanced struct as its type and fields"), [this]()
		{
			const FString Text = TEXT("(struct:/Script/GraphDsl.GraphDslCodecTestStruct :`Count` 9 :`Label` \"x\")");
			FString Error;
			TestTrue(TEXT("writes"), Write(TEXT("Instanced"), GraphDslTest::ParseOk(Text)[0], &Error));
			FDslForm Form;
			TestTrue(TEXT("reads"), Read(TEXT("Instanced"), Form) == Props::EReadResult::Value);
			TestEqual(TEXT("same text"), FDslFormatter::FormatInline(Form), Text);

			TestTrue(TEXT("null writes"), Write(TEXT("Instanced"), FDslForm::MakeSymbol(TEXT("null"))));
			TestTrue(TEXT("an empty instanced struct is at default"), Read(TEXT("Instanced"), Form) == Props::EReadResult::AtDefault);
			AddExpectedMessagePlain(TEXT("Failed to find object 'ScriptStruct /Script/GraphDsl.NoSuchStruct'"), ELogVerbosity::Warning);
			TestFalse(TEXT("an unknown type is refused"), Write(TEXT("Instanced"),
				GraphDslTest::ParseOk(TEXT("(struct:/Script/GraphDsl.NoSuchStruct)"))[0]));
			TestFalse(TEXT("a type outside the property's base struct is refused"), Write(TEXT("TypedInstanced"),
				GraphDslTest::ParseOk(TEXT("(struct:/Script/GraphDsl.GraphDslCodecTestPose)"))[0]));
			TestTrue(TEXT("the base struct itself is accepted"), Write(TEXT("TypedInstanced"),
				GraphDslTest::ParseOk(TEXT("(struct:/Script/GraphDsl.GraphDslCodecTestStruct :`Count` 1)"))[0]));
		});

		It(TEXT("refuses an instanced struct whose type has no loadable path"), [this]()
		{
			FInstancedPropertyBag Bag;
			Bag.AddProperty(TEXT("A"), EPropertyBagPropertyType::Int32);
			Target->Instanced.InitializeAs(Bag.GetPropertyBagStruct(), Bag.GetValue().GetMemory());
			FDslForm Form;
			TestTrue(TEXT("unsupported"), Read(TEXT("Instanced"), Form) == Props::EReadResult::Unsupported);
		});
	});

	/** Fixed-size C arrays must round-trip every element because the scalar FProperty operations
	 * address only one element at a time. */
	Describe(TEXT("StaticArrays"), [this]()
	{
		It(TEXT("an untouched static array reads as at-default"), [this]()
		{
			FDslForm Form;
			TestTrue(TEXT("untouched Slots is at default"), Read(TEXT("Slots"), Form) == Props::EReadResult::AtDefault);
		});

		It(TEXT("round-trips every element, including ones after an unchanged element 0"), [this]()
		{
			/** Element 0 remains at its default, ensuring default comparison inspects the later
			 * non-default element. */
			TestTrue(TEXT("write [0 5 0 0]"), Write(TEXT("Slots"), FDslForm::MakeArray({
				FDslForm::MakeInt(0), FDslForm::MakeInt(5), FDslForm::MakeInt(0), FDslForm::MakeInt(0) })));
			FDslForm Form;
			TestTrue(TEXT("reads back all four elements"), Read(TEXT("Slots"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("[0 5 0 0]"));
		});

		It(TEXT("a non-default element 0 does not hide the elements after it"), [this]()
		{
			TestTrue(TEXT("write [9 5 0 0]"), Write(TEXT("Slots"), FDslForm::MakeArray({
				FDslForm::MakeInt(9), FDslForm::MakeInt(5), FDslForm::MakeInt(0), FDslForm::MakeInt(0) })));
			FDslForm Form;
			TestTrue(TEXT("reads back all four elements"), Read(TEXT("Slots"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("[9 5 0 0]"));
		});

		It(TEXT("rejects an [array] literal with the wrong element count"), [this]()
		{
			FString Error;
			TestFalse(TEXT("three elements for a 4-slot array fails"), Write(TEXT("Slots"), FDslForm::MakeArray({
				FDslForm::MakeInt(1), FDslForm::MakeInt(2), FDslForm::MakeInt(3) }), &Error));
			TestTrue(TEXT("names the expected count"), Error.Contains(TEXT("4 elements")));
		});

		It(TEXT("round-trips a static array of a non-POD struct element"), [this]()
		{
			/** Points exercises non-trivial elements whose nested struct writer also uses scratch
			 * storage. CopySingleValue must keep that nested copy within the current element. */
			TestTrue(TEXT("write [(0 0 0) (4 5 6)]"), Write(TEXT("Points"), FDslForm::MakeArray({
				FDslForm::MakeList({ FDslForm::MakeInt(0), FDslForm::MakeInt(0), FDslForm::MakeInt(0) }),
				FDslForm::MakeList({ FDslForm::MakeInt(4), FDslForm::MakeInt(5), FDslForm::MakeInt(6) }) })));
			FDslForm Form;
			const bool bShapeOk = Read(TEXT("Points"), Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::Array && Form.Items.Num() == 2
				&& Form.Items[0].Kind == EDslFormKind::List && Form.Items[0].Items.Num() == 3
				&& Form.Items[1].Kind == EDslFormKind::List && Form.Items[1].Items.Num() == 3;
			if (TestTrue(TEXT("reads back as two 3-component vectors"), bShapeOk))
			{
				TestEqual(TEXT("element 0.x"), Form.Items[0].Items[0].FloatValue, 0.0);
				TestEqual(TEXT("element 0.y"), Form.Items[0].Items[1].FloatValue, 0.0);
				TestEqual(TEXT("element 0.z"), Form.Items[0].Items[2].FloatValue, 0.0);
				TestEqual(TEXT("element 1.x"), Form.Items[1].Items[0].FloatValue, 4.0);
				TestEqual(TEXT("element 1.y"), Form.Items[1].Items[1].FloatValue, 5.0);
				TestEqual(TEXT("element 1.z"), Form.Items[1].Items[2].FloatValue, 6.0);
			}
		});

		It(TEXT("keeps a static array intact when a later element fails to write"), [this]()
		{
			TestTrue(TEXT("seed"), Write(TEXT("Slots"), FDslForm::MakeArray({
				FDslForm::MakeInt(1), FDslForm::MakeInt(2), FDslForm::MakeInt(3), FDslForm::MakeInt(4) })));
			FString Error;
			TestFalse(TEXT("write failed"), Write(TEXT("Slots"), FDslForm::MakeArray({
				FDslForm::MakeInt(9), FDslForm::MakeInt(9), FDslForm::MakeInt(9),
				FDslForm::MakeList({ FDslForm::MakeInt(1) }) }), &Error));
			FDslForm Form;
			TestTrue(TEXT("all four previous elements survive"), Read(TEXT("Slots"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("[1 2 3 4]"));
		});
	});

	// Failed multi-step writes must leave the current property value unchanged.
	Describe(TEXT("FailureAtomicity"), [this]()
	{
		It(TEXT("keeps a vector tuple intact when a component fails to write"), [this]()
		{
			TestTrue(TEXT("seed vector"), Write(TEXT("Location"), FDslForm::MakeList({
				FDslForm::MakeFloat(1.5), FDslForm::MakeFloat(2.5), FDslForm::MakeFloat(3.5)})));
			FString Error;
			TestFalse(TEXT("write failed"), Write(TEXT("Location"), FDslForm::MakeList({
				FDslForm::MakeFloat(4.0), FDslForm::MakeFloat(5.0), FDslForm::MakeString(TEXT("x"))}), &Error));
			FDslForm Form;
			TestTrue(TEXT("vector kept its previous value"), Read(TEXT("Location"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("(1.5 2.5 3.5)"));
		});

		It(TEXT("keeps a struct intact when a later field fails to write"), [this]()
		{
			TestTrue(TEXT("seed struct"), Write(TEXT("Nested"), FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("struct")),
				FDslForm::MakeSymbol(TEXT(":Count")), FDslForm::MakeInt(45)})));
			FString Error;
			TestFalse(TEXT("write failed"), Write(TEXT("Nested"), FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("struct")),
				FDslForm::MakeSymbol(TEXT(":Label")), FDslForm::MakeString(TEXT("applied")),
				FDslForm::MakeSymbol(TEXT(":Count")), FDslForm::MakeString(TEXT("x"))}), &Error));
			TestEqual(TEXT("count kept its previous value"), Target->Nested.Count, 45);
			TestEqual(TEXT("label stayed at its default"), Target->Nested.Label, FString());
		});

		It(TEXT("keeps an array intact when a later element fails to write"), [this]()
		{
			TestTrue(TEXT("seed array"), Write(TEXT("Values"), FDslForm::MakeArray({
				FDslForm::MakeInt(1), FDslForm::MakeInt(2)})));
			FString Error;
			TestFalse(TEXT("write failed"), Write(TEXT("Values"), FDslForm::MakeArray({
				FDslForm::MakeInt(3), FDslForm::MakeList({FDslForm::MakeInt(1)})}), &Error));
			FDslForm Form;
			TestTrue(TEXT("array kept both previous elements"), Read(TEXT("Values"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("[1 2]"));
		});

		It(TEXT("keeps a set intact and usable when a later element fails to write"), [this]()
		{
			TestTrue(TEXT("seed set"), Write(TEXT("Tags"), FDslForm::MakeArray({
				FDslForm::MakeSymbol(TEXT("A")), FDslForm::MakeSymbol(TEXT("B"))})));
			FString Error;
			TestFalse(TEXT("failing write failed"), Write(TEXT("Tags"), FDslForm::MakeArray({
				FDslForm::MakeSymbol(TEXT("C")), FDslForm::MakeList({FDslForm::MakeInt(1)})}), &Error));
			FDslForm Form;
			TestTrue(TEXT("set kept its previous elements"), Read(TEXT("Tags"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("[A B]"));
			TestTrue(TEXT("subsequent write succeeded"), Write(TEXT("Tags"), FDslForm::MakeArray({
				FDslForm::MakeSymbol(TEXT("X")), FDslForm::MakeSymbol(TEXT("Y"))})));
			TestTrue(TEXT("rewrite landed"), Read(TEXT("Tags"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("[X Y]"));
		});

		It(TEXT("rejects a duplicate set element instead of writing a structurally invalid set"), [this]()
		{
			/** Rehash does not deduplicate a script set. Duplicate values must fail now rather than
			 * collapse during later serialization and invalidate the recorded session state. */
			TestTrue(TEXT("seed set"), Write(TEXT("Tags"), FDslForm::MakeArray({ FDslForm::MakeSymbol(TEXT("Keep")) })));
			FString Error;
			TestFalse(TEXT("duplicate element fails"), Write(TEXT("Tags"), FDslForm::MakeArray({
				FDslForm::MakeSymbol(TEXT("X")), FDslForm::MakeSymbol(TEXT("X")) }), &Error));
			TestTrue(TEXT("names the duplicate"), Error.Contains(TEXT("duplicate set element")));
			FDslForm Form;
			TestTrue(TEXT("previous value survives"), Read(TEXT("Tags"), Form) == Props::EReadResult::Value
				&& DescribeForm(Form) == TEXT("[Keep]"));
		});

		It(TEXT("leaves the live map untouched when a later pair fails"), [this]()
		{
			TestTrue(TEXT("seed map"), Write(TEXT("Weights"), FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("map")),
				FDslForm::MakeList({FDslForm::MakeString(TEXT("keep")), FDslForm::MakeInt(1)})})));
			FString Error;
			TestFalse(TEXT("duplicate key fails"), Write(TEXT("Weights"), FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("map")),
				FDslForm::MakeList({FDslForm::MakeString(TEXT("x")), FDslForm::MakeInt(1)}),
				FDslForm::MakeList({FDslForm::MakeString(TEXT("x")), FDslForm::MakeInt(2)})}), &Error));
			TestTrue(TEXT("names the duplicate"), Error.Contains(TEXT("duplicate key")));
			FDslForm Form;
			TestTrue(TEXT("previous value survives"), Read(TEXT("Weights"), Form) == Props::EReadResult::Value
				&& Form.Items.Num() == 2 && Form.Items[1].Items[0].StringValue == TEXT("keep"));
		});
	});

	Describe(TEXT("DomainHooks"), [this]()
	{
		It(TEXT("routes a claimed struct through the hook in both directions at any depth"), [this]()
		{
			Props::FDslPropertyCodecHooks Hooks;
			Hooks.IsCustomStruct = [](const UScriptStruct* Struct)
			{
				return Struct == FGraphDslCodecTestStruct::StaticStruct();
			};
			Hooks.WriteCustomStruct = [](const UScriptStruct*, void* StructPtr, const FDslForm& Value, FString& OutError)
			{
				FGraphDslCodecTestStruct* Typed = static_cast<FGraphDslCodecTestStruct*>(StructPtr);
				if (Value.Kind != EDslFormKind::Int)
				{
					OutError = TEXT("hook expects an int");
					return false;
				}
				Typed->Count = static_cast<int32>(Value.IntValue);
				Typed->Label = TEXT("via-hook");
				return true;
			};
			Hooks.ReadCustomStruct = [](const UScriptStruct*, const void* StructPtr, FDslForm& OutForm)
			{
				OutForm = FDslForm::MakeInt(static_cast<const FGraphDslCodecTestStruct*>(StructPtr)->Count);
				return Props::EReadResult::Value;
			};

			FString Error;
			TestTrue(TEXT("hook write"), Props::WriteProperty(Target, Prop(TEXT("Nested")), FDslForm::MakeInt(5), Error, &Hooks));
			TestEqual(TEXT("hook applied"), Target->Nested.Label, FString(TEXT("via-hook")));

			FDslForm Form;
			TestTrue(TEXT("hook read"), Props::ReadProperty(Target, Prop(TEXT("Nested")), nullptr, Form, Error, &Hooks) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::Int && Form.IntValue == 5);

			TestTrue(TEXT("generic read without hooks"), Read(TEXT("Nested"), Form) == Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::List);
		});

		It(TEXT("lets a claimed struct define its own at-default compare"), [this]()
		{
			Props::FDslPropertyCodecHooks Hooks;
			Hooks.IsCustomStruct = [](const UScriptStruct* Struct)
			{
				return Struct == FGraphDslCodecTestStruct::StaticStruct();
			};
			Hooks.WriteCustomStruct = [](const UScriptStruct*, void*, const FDslForm&, FString&)
			{
				return true;
			};
			Hooks.ReadCustomStruct = [](const UScriptStruct*, const void* StructPtr, FDslForm& OutForm)
			{
				OutForm = FDslForm::MakeInt(static_cast<const FGraphDslCodecTestStruct*>(StructPtr)->Count);
				return Props::EReadResult::Value;
			};
			Hooks.IsCustomStructAtDefault = [](const UScriptStruct* Struct, const void* StructPtr, const void* DefaultPtr) -> TOptional<bool>
			{
				if (Struct != FGraphDslCodecTestStruct::StaticStruct())
				{
					return TOptional<bool>();
				}
				return static_cast<const FGraphDslCodecTestStruct*>(StructPtr)->Count
					== static_cast<const FGraphDslCodecTestStruct*>(DefaultPtr)->Count;
			};

			FString Error;
			FDslForm Form;
			const UGraphDslCodecTestObject* Defaults = GetDefault<UGraphDslCodecTestObject>();

			Target->Nested.Label = TEXT("cache-noise");
			TestTrue(TEXT("ignored-field drift alone reads at-default"),
				Props::ReadProperty(Target, Prop(TEXT("Nested")), Defaults, Form, Error, &Hooks)
					== Props::EReadResult::AtDefault);

			Target->Nested.Count = 7;
			TestTrue(TEXT("semantic change reads through the hook"),
				Props::ReadProperty(Target, Prop(TEXT("Nested")), Defaults, Form, Error, &Hooks)
					== Props::EReadResult::Value
				&& Form.Kind == EDslFormKind::Int && Form.IntValue == 7);

			Hooks.IsCustomStructAtDefault = [](const UScriptStruct*, const void*, const void*)
			{
				return TOptional<bool>();
			};
			Target->Nested = Defaults->Nested;
			TestTrue(TEXT("unset verdict falls back to the standard comparison"),
				Props::ReadProperty(Target, Prop(TEXT("Nested")), Defaults, Form, Error, &Hooks)
					== Props::EReadResult::AtDefault);
		});

		It(TEXT("exposes the read side's at-default decision"), [this]()
		{
			/** Writers reuse IsPropertyAtDefault for omission. Hook results take precedence, and a
			 * missing default is never equal. */
			Props::FDslPropertyCodecHooks Hooks;
			Hooks.IsCustomStructAtDefault = [](const UScriptStruct* Struct, const void* StructPtr, const void* DefaultPtr) -> TOptional<bool>
			{
				if (Struct != FGraphDslCodecTestStruct::StaticStruct())
				{
					return TOptional<bool>();
				}
				return static_cast<const FGraphDslCodecTestStruct*>(StructPtr)->Count
					== static_cast<const FGraphDslCodecTestStruct*>(DefaultPtr)->Count;
			};
			const UGraphDslCodecTestObject* Defaults = GetDefault<UGraphDslCodecTestObject>();
			const FProperty* Nested = Prop(TEXT("Nested"));
			const void* Value = Nested->ContainerPtrToValuePtr<void>(Target);
			const void* Default = Nested->ContainerPtrToValuePtr<void>(Defaults);

			Target->Nested.Label = TEXT("cache-noise");
			TestFalse(TEXT("cache drift is not at-default without the hook"),
				Props::IsPropertyAtDefault(Nested, Value, Default));
			TestTrue(TEXT("the hook verdict wins over the standard comparison"),
				Props::IsPropertyAtDefault(Nested, Value, Default, &Hooks));
			Target->Nested.Count = 7;
			TestFalse(TEXT("a semantic change is not at-default"),
				Props::IsPropertyAtDefault(Nested, Value, Default, &Hooks));
			TestFalse(TEXT("no default pointer is never at-default"),
				Props::IsPropertyAtDefault(Nested, Value, nullptr, &Hooks));
			Target->Nested = Defaults->Nested;
		});
	});

	Describe(TEXT("InstancedSelectorPairing"), [this]()
	{
		It(TEXT("skips the selector callback on a same-class rewrite and resets omitted fields"), [this]()
		{
			UGraphDslCodecTestSelectorOwner* Owner = NewObject<UGraphDslCodecTestSelectorOwner>(GetTransientPackage());
			FProperty* Payload = UGraphDslCodecTestSelectorOwner::StaticClass()->FindPropertyByName(TEXT("Payload"));
			auto MakeClassForm = [](UClass* Class, TArray<FDslForm> Extra)
			{
				TArray<FDslForm> Items;
				Items.Add(FDslForm::MakeSymbol(FString::Printf(TEXT("class:%s"), *Class->GetPathName())));
				Items.Append(MoveTemp(Extra));
				return FDslForm::MakeList(MoveTemp(Items));
			};
			FString Error;

			// The first write changes the class (null to payload), so the callback builds the instance.
			TestTrue(TEXT("first write"), Props::WriteProperty(Owner, Payload,
				MakeClassForm(UGraphDslCodecTestPayload::StaticClass(),
					{ FDslForm::MakeSymbol(TEXT(":Amount")), FDslForm::MakeInt(3) }), Error));
			TestEqual(TEXT("class change fires the callback"), Owner->SelectorCallbackCount, 1);

			// A same-class rewrite skips the callback, and omitted fields land at class defaults.
			TestTrue(TEXT("second write"), Props::WriteProperty(Owner, Payload,
				MakeClassForm(UGraphDslCodecTestPayload::StaticClass(),
					{ FDslForm::MakeSymbol(TEXT(":Amount")), FDslForm::MakeInt(5) }), Error));
			TestEqual(TEXT("same-class rewrite skips the callback"), Owner->SelectorCallbackCount, 1);
			TestNotNull(TEXT("instance survives"), Owner->Payload.Get());
			TestEqual(TEXT("listed field applied"), Owner->Payload->Amount, 5);
			TestFalse(TEXT("omitted field is the class default, not the factory value"),
				Owner->Payload->bFactoryFlag);

			// A genuine class switch still routes through the callback.
			TestTrue(TEXT("variant write"), Props::WriteProperty(Owner, Payload,
				MakeClassForm(UGraphDslCodecTestPayloadVariant::StaticClass(), {}), Error));
			TestEqual(TEXT("class switch fires the callback"), Owner->SelectorCallbackCount, 2);
			TestTrue(TEXT("variant installed"), Owner->Payload != nullptr
				&& Owner->Payload->GetClass() == UGraphDslCodecTestPayloadVariant::StaticClass());
		});

		It(TEXT("omits a reference to the instance's own subobject"), [this]()
		{
			UGraphDslCodecTestSelectorOwner* Owner = NewObject<UGraphDslCodecTestSelectorOwner>(GetTransientPackage());
			FProperty* Payload = UGraphDslCodecTestSelectorOwner::StaticClass()->FindPropertyByName(TEXT("Payload"));
			Owner->Payload = NewObject<UGraphDslCodecTestPayloadWithPart>(Owner);
			Owner->Payload->Amount = 3;
			FDslForm Form;
			FString Error;
			TestTrue(TEXT("reads"), Props::ReadProperty(Owner, Payload, GetDefault<UGraphDslCodecTestSelectorOwner>(), Form, Error) == Props::EReadResult::Value);
			TestEqual(TEXT("the own-subobject reference is left out"), FDslFormatter::FormatInline(Form),
				FString(TEXT("(class:/Script/GraphDsl.GraphDslCodecTestPayloadWithPart :`Amount` 3)")));
		});

		It(TEXT("reads, writes and compares only the fields the domain chooses"), [this]()
		{
			UGraphDslCodecTestSelectorOwner* Owner = NewObject<UGraphDslCodecTestSelectorOwner>(GetTransientPackage());
			const UGraphDslCodecTestSelectorOwner* Defaults = GetDefault<UGraphDslCodecTestSelectorOwner>();
			FProperty* Payload = UGraphDslCodecTestSelectorOwner::StaticClass()->FindPropertyByName(TEXT("Payload"));
			Owner->Payload = NewObject<UGraphDslCodecTestPayload>(Owner);
			Owner->Payload->bFactoryFlag = true;
			Owner->Payload->Amount = 3;
			Props::FDslPropertyCodecHooks Hooks;
			Hooks.IsSubobjectField = [](const FProperty& Field) { return Field.GetFName() == TEXT("Amount"); };
			FDslForm Form;
			FString Error;
			TestTrue(TEXT("reads"), Props::ReadProperty(Owner, Payload, Defaults, Form, Error, &Hooks) == Props::EReadResult::Value);
			TestEqual(TEXT("only the chosen field"), FDslFormatter::FormatInline(Form),
				FString(TEXT("(class:/Script/GraphDsl.GraphDslCodecTestPayload :`Amount` 3)")));

			TObjectPtr<UGraphDslCodecTestPayload> Other = NewObject<UGraphDslCodecTestPayload>(Owner);
			Other->Amount = 3;
			TestTrue(TEXT("an unchosen field does not count as a difference"), Props::IsPropertyAtDefault(Payload,
				Payload->ContainerPtrToValuePtr<void>(Owner), &Other, &Hooks));
			TestFalse(TEXT("the default rule sees the difference"), Props::IsPropertyAtDefault(Payload,
				Payload->ContainerPtrToValuePtr<void>(Owner), &Other));
		});
	});

	// An object path is held in names, and building a name longer than NAME_SIZE is fatal.
	Describe(TEXT("PathsTooLongForAName"), [this]()
	{
		const FString TooLong = FString::ChrN(1100, TEXT('L'));

		auto WriteReference = [](const TCHAR* PropertyName, const FString& Path, FString& OutError)
		{
			UGraphDslCodecTestReferences* Owner = NewObject<UGraphDslCodecTestReferences>(GetTransientPackage());
			FProperty* Property = UGraphDslCodecTestReferences::StaticClass()->FindPropertyByName(PropertyName);
			return Props::WriteProperty(Owner, Property, FDslForm::MakeString(Path), OutError);
		};

		It(TEXT("refuses an object path too long for a name"), [this, TooLong, WriteReference]()
		{
			FString Error;
			TestFalse(TEXT("refused"), WriteReference(TEXT("ObjectRef"), TEXT("/Game/") + TooLong + TEXT(".") + TooLong, Error));
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});

		It(TEXT("refuses a class path too long for a name"), [this, TooLong, WriteReference]()
		{
			FString Error;
			TestFalse(TEXT("refused"), WriteReference(TEXT("ClassRef"), TEXT("/Script/Engine.") + TooLong, Error));
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});

		It(TEXT("refuses a soft object path too long for a name"), [this, TooLong, WriteReference]()
		{
			FString Error;
			TestFalse(TEXT("refused"), WriteReference(TEXT("SoftObjectRef"), TEXT("/Game/") + TooLong + TEXT(".") + TooLong, Error));
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});

		It(TEXT("refuses a soft class path too long for a name"), [this, TooLong, WriteReference]()
		{
			FString Error;
			TestFalse(TEXT("refused"), WriteReference(TEXT("SoftClassRef"), TEXT("/Script/Engine.") + TooLong, Error));
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});

		It(TEXT("refuses an instanced struct type path too long for a name"), [this, TooLong]()
		{
			const FDslForm Value = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("struct:/Script/GraphDsl.") + TooLong) });
			FString Error;
			TestFalse(TEXT("refused"), Write(TEXT("Instanced"), Value, &Error));
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});

		It(TEXT("refuses an instanced object class path too long for a name"), [this, TooLong]()
		{
			UGraphDslCodecTestSelectorOwner* Owner = NewObject<UGraphDslCodecTestSelectorOwner>(GetTransientPackage());
			FProperty* Payload = UGraphDslCodecTestSelectorOwner::StaticClass()->FindPropertyByName(TEXT("Payload"));
			const FDslForm Value = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("class:/Script/GraphDsl.") + TooLong) });
			FString Error;
			TestFalse(TEXT("refused"), Props::WriteProperty(Owner, Payload, Value, Error));
			TestTrue(FString::Printf(TEXT("names the limit (got: %s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});
	});

	// A soft path keeps its package and asset in separate names and its subobject part in a string,
	// so only each of those names is limited, not the whole path.
	Describe(TEXT("SoftPathsLongerThanAName"), [this]()
	{
		const FString Long = FString::ChrN(600, TEXT('L'));
		const FString TooLong = FString::ChrN(1100, TEXT('L'));

		// Writes Path into a fresh owner and reads the property back; OutRead is the text read back.
		auto WriteAndRead = [](const TCHAR* PropertyName, const FString& Path, FString& OutRead, FString& OutError)
		{
			UGraphDslCodecTestReferences* Owner = NewObject<UGraphDslCodecTestReferences>(GetTransientPackage());
			FProperty* Property = UGraphDslCodecTestReferences::StaticClass()->FindPropertyByName(PropertyName);
			if (!Props::WriteProperty(Owner, Property, FDslForm::MakeString(Path), OutError))
			{
				return false;
			}
			FDslForm Form;
			return Props::ReadProperty(Owner, Property, nullptr, Form, OutError) == Props::EReadResult::Value
				&& Forms::TryValueText(Form, OutRead);
		};

		It(TEXT("keeps a soft object path longer than a name whose package and asset names fit"), [this, Long, WriteAndRead]()
		{
			const FString Path = TEXT("/Game/") + Long + TEXT(".") + Long;
			FString ReadBack;
			FString Error;
			const bool bKept = WriteAndRead(TEXT("SoftObjectRef"), Path, ReadBack, Error);
			TestTrue(FString::Printf(TEXT("accepted and read (error: %s)"), *Error.Left(300)), bKept);
			TestTrue(TEXT("path is longer than a name"), Path.Len() >= NAME_SIZE);
			TestEqual(TEXT("reads back as written"), ReadBack, Path);
		});

		It(TEXT("keeps a soft object path with a subobject part longer than a name"), [this, TooLong, WriteAndRead]()
		{
			const FString Path = TEXT("/Game/Package.Asset:") + TooLong;
			FString ReadBack;
			FString Error;
			const bool bKept = WriteAndRead(TEXT("SoftObjectRef"), Path, ReadBack, Error);
			TestTrue(FString::Printf(TEXT("accepted and read (error: %s)"), *Error.Left(300)), bKept);
			TestEqual(TEXT("reads back as written"), ReadBack, Path);
		});

		It(TEXT("keeps a soft class path longer than a name whose package and asset names fit"), [this, Long, WriteAndRead]()
		{
			const FString Path = TEXT("/Game/") + Long + TEXT(".") + Long + TEXT("_C");
			FString ReadBack;
			FString Error;
			const bool bKept = WriteAndRead(TEXT("SoftClassRef"), Path, ReadBack, Error);
			TestTrue(FString::Printf(TEXT("accepted and read (error: %s)"), *Error.Left(300)), bKept);
			TestTrue(TEXT("path is longer than a name"), Path.Len() >= NAME_SIZE);
			TestEqual(TEXT("reads back as written"), ReadBack, Path);
		});

		It(TEXT("refuses a soft path whose package name alone is too long for a name"), [this, TooLong, WriteAndRead]()
		{
			for (const TCHAR* PropertyName : { TEXT("SoftObjectRef"), TEXT("SoftClassRef") })
			{
				for (const FString& Path : { TEXT("/Game/") + TooLong + TEXT(".Asset"), TEXT("/Game/") + TooLong })
				{
					FString ReadBack;
					FString Error;
					TestFalse(FString::Printf(TEXT("%s refused"), PropertyName), WriteAndRead(PropertyName, Path, ReadBack, Error));
					TestTrue(FString::Printf(TEXT("%s names the limit (got: %s)"), PropertyName, *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
				}
			}
		});

		It(TEXT("refuses a soft path whose asset name alone is too long for a name"), [this, TooLong, WriteAndRead]()
		{
			for (const TCHAR* PropertyName : { TEXT("SoftObjectRef"), TEXT("SoftClassRef") })
			{
				for (const FString& Path : { TEXT("/Game/Package.") + TooLong, TEXT("/Game/Package.") + TooLong + TEXT(":Sub") })
				{
					FString ReadBack;
					FString Error;
					TestFalse(FString::Printf(TEXT("%s refused"), PropertyName), WriteAndRead(PropertyName, Path, ReadBack, Error));
					TestTrue(FString::Printf(TEXT("%s names the limit (got: %s)"), PropertyName, *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
				}
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
