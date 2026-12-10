// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Curves/CurveVector.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Expression/LiveDebugExpressionNodes.h"
#include "LiveDebugExpression.h"
#include "LiveDebugReflection.h"
#include "LiveDebugTracker.h"
#include "LiveDebugTrackerStats.h"
#include "LiveDebugViewEvaluator.h"
#include "LiveDebugViewSendScheduler.h"
#include "LiveDebugViewResult.h"
#include "LiveDebugViewSpec.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Tests/LiveDebugViewTestActor.h"
#include "UObject/Package.h"

namespace UE::LiveDebugView::Tests
{

constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;

FValue Eval(const FString& Source, UObject* Self, FString& OutError)
{
	FExpression Expression;
	if (!Expression.Compile(Source, nullptr, OutError))
	{
		return FValue::MakeNull();
	}
	FEvalContext Context;
	Context.Self = Self;
	return Expression.Evaluate(Context, OutError).Detach();
}

double EvalNumber(FAutomationTestBase& Test, const FString& Source, UObject* Self = nullptr)
{
	FString Error;
	const FValue Value = Eval(Source, Self, Error);
	Test.TestTrue(FString::Printf(TEXT("'%s' has no error (%s)"), *Source, *Error), Error.IsEmpty());
	double Number = 0.0;
	Test.TestTrue(FString::Printf(TEXT("'%s' is a number"), *Source), Value.TryGetNumber(Number));
	return Number;
}

FString CompileError(const FString& Source, const FExpressionScope* Scope = nullptr)
{
	FExpression Expression;
	FString Error;
	Expression.Compile(Source, Scope, Error);
	return Error;
}

/** Every "path" in a describe_actor response. */
TArray<FString> DescribedPaths(const FJsonObject& Response)
{
	TArray<FString> Paths;
	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (Response.TryGetArrayField(TEXT("paths"), Entries))
	{
		for (const TSharedPtr<FJsonValue>& Entry : *Entries)
		{
			Paths.Add(Entry->AsObject()->GetStringField(TEXT("path")));
		}
	}
	return Paths;
}

/** A transient game world for evaluator and tracker tests, with helpers to place actors. */
struct FTestWorld
{
	FTestWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false, TEXT("LiveDebugViewTestWorld"));
		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);
		// Actors only run UFUNCTIONs (ProcessEvent) once their world's actors are initialized.
		World->InitializeActorsForPlay(FURL());
		Viewer = World->SpawnActor<AActor>();
	}

	~FTestWorld()
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(/*bInformEngineOfWorld*/ false);
	}

	ALiveDebugViewTestActor* Spawn(double X, float Health)
	{
		ALiveDebugViewTestActor* Actor = World->SpawnActor<ALiveDebugViewTestActor>(FVector(X, 0.0, 0.0), FRotator::ZeroRotator);
		Actor->Health = Health;
		return Actor;
	}

	UWorld* World = nullptr;
	/** At the origin, and not a test actor, so it is never one of the rows. */
	AActor* Viewer = nullptr;
};

FDebugViewSpec ParseView(FAutomationTestBase& Test, const TCHAR* Json)
{
	FDebugViewSpec Spec;
	TArray<FString> Errors;
	const bool bParsed = ParseViewSpec(Json, Spec, Errors);
	Test.TestTrue(FString::Printf(TEXT("spec parses: %s"), *FString::Join(Errors, TEXT("; "))), bParsed);
	return Spec;
}

FDatasetSpec ParseDataset(FAutomationTestBase& Test, const TCHAR* Json)
{
	FDatasetSpec Dataset;
	TArray<FString> Errors;
	const bool bParsed = ParseDatasetSpec(Json, Dataset, Errors);
	Test.TestTrue(FString::Printf(TEXT("dataset parses: %s"), *FString::Join(Errors, TEXT("; "))), bParsed);
	return Dataset;
}

/** The table row whose first cell is Name, or null. */
const TArray<FTableCell>* FindTableRow(const FViewResult& Result, const FString& Name)
{
	if (Result.Tables.IsEmpty())
	{
		return nullptr;
	}
	return Result.Tables[0].Cells.FindByPredicate([&Name](const TArray<FTableCell>& Row) { return !Row.IsEmpty() && Row[0].Text == Name; });
}

TArray<uint8> Bytes(int32 Count, uint8 Fill)
{
	TArray<uint8> Data;
	Data.Init(Fill, Count);
	return Data;
}

FPayload MakePayload(int32 Count, uint8 Fill)
{
	return MakeSerializedPayload(Bytes(Count, Fill));
}

} // namespace UE::LiveDebugView::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewExpressionTest, "LiveDebugView.Expression.Operators", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewExpressionTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;
	using namespace UE::LiveDebugView::Tests;

	TestEqual(TEXT("precedence"), EvalNumber(*this, TEXT("1 + 2 * 3")), 7.0);
	TestEqual(TEXT("parentheses"), EvalNumber(*this, TEXT("(1 + 2) * 3")), 9.0);
	TestEqual(TEXT("left associative"), EvalNumber(*this, TEXT("10 - 4 - 3")), 3.0);
	TestEqual(TEXT("unary minus"), EvalNumber(*this, TEXT("-4 + 1")), -3.0);
	TestEqual(TEXT("ternary"), EvalNumber(*this, TEXT("2 > 1 ? 10 : 20")), 10.0);
	TestEqual(TEXT("nested ternary"), EvalNumber(*this, TEXT("false ? 1 : true ? 2 : 3")), 2.0);
	TestTrue(TEXT("comparison binds tighter than &&"), EvalNumber(*this, TEXT("1 < 2 && 3 > 2")) == 1.0);
	TestEqual(TEXT("clamp"), EvalNumber(*this, TEXT("$clamp(15, 0, 10)")), 10.0);
	TestEqual(TEXT("min/max"), EvalNumber(*this, TEXT("$min(3, $max(1, 2))")), 2.0);
	TestEqual(TEXT("distance is in metres"), EvalNumber(*this, TEXT("$distance($vec(0,0,0), $vec(300,400,0))")), 5.0);
	TestEqual(TEXT("vector member"), EvalNumber(*this, TEXT("$vec(1,2,3).Z")), 3.0);
	TestEqual(TEXT("len of vector"), EvalNumber(*this, TEXT("$len($vec(3,4,0))")), 5.0);
	TestEqual(TEXT("function names are case-insensitive"), EvalNumber(*this, TEXT("$Max(1, 2)")), 2.0);

	FString Error;
	TestTrue(TEXT("division by zero is null"), Eval(TEXT("1 / 0"), nullptr, Error).IsNull() && Error.IsEmpty());
	Error.Reset();
	TestTrue(TEXT("null compares equal to null"), Eval(TEXT("null == null"), nullptr, Error).IsTruthy());
	Error.Reset();
	// The right operand is an error when evaluated, so no error means it wasn't.
	TestTrue(TEXT("&& short-circuits on null"), !Eval(TEXT("null && -\"text\""), nullptr, Error).IsTruthy() && Error.IsEmpty());
	Error.Reset();
	TestEqual(TEXT("string concat"), Eval(TEXT("\"a\" + \"b\""), nullptr, Error).ToDisplayString(), FString(TEXT("ab")));
	TestTrue(TEXT("contains is case-insensitive"), Eval(TEXT("$contains(\"TurnInPlace_L\", \"turninplace\")"), nullptr, Error).IsTruthy());
	TestEqual(TEXT("format"), Eval(TEXT("$format(2.345, \"%.1f m\")"), nullptr, Error).ToDisplayString(), FString(TEXT("2.3 m")));
	TestEqualSensitive(TEXT("strip removes prefix and suffix"), Eval(TEXT("$strip(\"IB_Patrol_Wander_C\", \"IB_\", \"_C\")"), nullptr, Error).ToDisplayString(), FString(TEXT("Patrol_Wander")));
	TestEqualSensitive(TEXT("strip leaves text without them alone"), Eval(TEXT("$strip(\"Patrol_Combat\", \"IB_\", \"_C\")"), nullptr, Error).ToDisplayString(), FString(TEXT("Patrol_Combat")));

	// E4: '+' joins text only when one side is text; other mismatches are errors rather than silent concatenation.
	Error.Reset();
	TestEqual(TEXT("text + number concatenates"), Eval(TEXT("\"hp: \" + 5"), nullptr, Error).ToDisplayString(), FString(TEXT("hp: 5")));
	TestTrue(TEXT("text + number has no error"), Error.IsEmpty());
	Error.Reset();
	TestTrue(TEXT("vector + number is null"), Eval(TEXT("$vec(1,2,3) + 1"), nullptr, Error).IsNull());
	TestTrue(FString::Printf(TEXT("vector + number is an error (%s)"), *Error), Error.Contains(TEXT("Can't apply '+'")));
	Error.Reset();
	Eval(TEXT("-\"text\""), nullptr, Error);
	TestTrue(FString::Printf(TEXT("negating text is an error (%s)"), *Error), Error.Contains(TEXT("Can't negate")));
	Error.Reset();
	TestTrue(TEXT("negating null is null without an error"), Eval(TEXT("-null"), nullptr, Error).IsNull() && Error.IsEmpty());

	// E3: numbers.
	TestEqual(TEXT("exponent"), EvalNumber(*this, TEXT("1.5e2")), 150.0);
	TestEqual(TEXT("negative exponent"), EvalNumber(*this, TEXT("25e-1")), 2.5);
	TestEqual(TEXT("leading dot"), EvalNumber(*this, TEXT(".5 * 4")), 2.0);
	TestTrue(TEXT("a second decimal point is an error"), CompileError(TEXT("1.2.3")).Contains(TEXT("more than one decimal point")));

	FExpression Expression;
	Error.Reset();
	TestFalse(TEXT("syntax error fails to compile"), Expression.Compile(TEXT("1 +"), nullptr, Error));
	TestTrue(TEXT("syntax error reports a position"), Error.Contains(TEXT("position")));

	// E1: names are resolved when compiling, not when evaluating.
	{
		const FString UnknownFunction = CompileError(TEXT("$nosuchfunction(1)"));
		TestTrue(FString::Printf(TEXT("unknown function is a compile error (%s)"), *UnknownFunction), UnknownFunction.Contains(TEXT("Unknown function")));
		TestTrue(TEXT("unknown function lists what's available"), UnknownFunction.Contains(TEXT("Available")) && UnknownFunction.Contains(TEXT("$distance")));
		const FString UnknownBuiltin = CompileError(TEXT("Controller.$Nope"));
		TestTrue(FString::Printf(TEXT("unknown builtin is a compile error (%s)"), *UnknownBuiltin), UnknownBuiltin.Contains(TEXT("Unknown builtin $Nope")));
		const FString WrongCount = CompileError(TEXT("$min(1)"));
		TestTrue(FString::Printf(TEXT("wrong argument count is a compile error (%s)"), *WrongCount), WrongCount.Contains(TEXT("takes 2 argument(s), got 1")));
	}

	// X3: the help listing is generated from the registry, so every function and builtin appears in it.
	{
		const FString Reference = GetExpressionReference();
		for (const Private::FFunctionInfo& Info : Private::GetFunctionInfos())
		{
			TestTrue(FString::Printf(TEXT("help lists $%s"), Info.Name), Reference.Contains(FString(TEXT("$")) + Info.Name + TEXT("(")));
		}
		for (const Private::FBuiltinInfo& Info : Private::GetBuiltinInfos())
		{
			TestTrue(FString::Printf(TEXT("help lists $%s"), Info.Name), Reference.Contains(FString(TEXT("$")) + Info.Name));
		}
	}

	// Depth limits: neither parsing nor evaluation may recurse without bound on forwarded input.
	Error.Reset();
	TestFalse(TEXT("deep parentheses are rejected"), Expression.Compile(FString::ChrN(200, TEXT('(')) + TEXT("1") + FString::ChrN(200, TEXT(')')), nullptr, Error));
	FString LongChain = TEXT("1");
	for (int32 Index = 0; Index < 200; ++Index)
	{
		LongChain += TEXT("+1");
	}
	Error.Reset();
	TestFalse(TEXT("long operator chains are rejected"), Expression.Compile(LongChain, nullptr, Error));
	FString LongIndexChain = TEXT("$vec(1,2,3)");
	for (int32 Index = 0; Index < 200; ++Index)
	{
		LongIndexChain += TEXT("[0]");
	}
	Error.Reset();
	TestFalse(TEXT("long index chains are rejected"), Expression.Compile(LongIndexChain, nullptr, Error));

	// Each let doubles the one before (2^30 steps uncached); each adds two nesting levels, so 30 stays under the depth limit.
	FExpressionScope Scope;
	{
		FExpression First;
		First.Compile(TEXT("1"), nullptr, Error);
		Scope.Add(TEXT("L0"), First);
	}
	for (int32 Index = 1; Index <= 30; ++Index)
	{
		FExpression Doubled;
		const FString Previous = FString::Printf(TEXT("L%d"), Index - 1);
		Error.Reset();
		TestTrue(TEXT("doubling let compiles"), Doubled.Compile(Previous + TEXT(" + ") + Previous, &Scope, Error));
		Scope.Add(FString::Printf(TEXT("L%d"), Index), Doubled);
	}
	{
		FExpressionScope DeepScope = Scope;
		FExpression TooDeep;
		for (int32 Index = 31; Index <= 40 && TooDeep.Compile(FString::Printf(TEXT("L%d + L%d"), Index - 1, Index - 1), &DeepScope, Error); ++Index)
		{
			DeepScope.Add(FString::Printf(TEXT("L%d"), Index), TooDeep);
		}
		TestTrue(TEXT("the depth limit counts nesting through lets"), Error.Contains(TEXT("levels deep")));
		Error.Reset();
	}
	FExpression Top;
	Error.Reset();
	TestTrue(TEXT("expression using the last let compiles"), Top.Compile(TEXT("L30"), &Scope, Error));
	FEvalContext Context;
	double Value = 0.0;
	TestTrue(TEXT("let chain evaluates"), Top.Evaluate(Context, Error).TryGetNumber(Value));
	TestEqual(TEXT("let chain value"), Value, FMath::Pow(2.0, 30.0));

	// S1: a let named before it's defined is an error, not a property of that name.
	{
		const TArray<FString> Later = { TEXT("Target") };
		FExpression Aim;
		Error.Reset();
		TestFalse(TEXT("a later let can't be used"), Aim.Compile(TEXT("Target.$Location"), FCompileScope{ nullptr, Later }, Error));
		TestTrue(FString::Printf(TEXT("the error says to move it (%s)"), *Error), Error.Contains(TEXT("defined after")));
	}

	// S4: uses-viewer comes from the bound tree, so the text "$Viewer" in a string doesn't count but a let using it does.
	{
		FExpression Literal;
		Literal.Compile(TEXT("\"$Viewer\""), nullptr, Error);
		TestFalse(TEXT("$Viewer in a string literal doesn't use the viewer"), Literal.UsesViewer());
		FExpressionScope ViewerScope;
		FExpression Distance;
		Distance.Compile(TEXT("$distance($Self, $Viewer)"), nullptr, Error);
		ViewerScope.Add(TEXT("Dist"), Distance);
		FExpression ThroughLet;
		ThroughLet.Compile(TEXT("Dist * 2"), &ViewerScope, Error);
		TestTrue(TEXT("using a let that uses $Viewer uses the viewer"), ThroughLet.UsesViewer());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewValueTest, "LiveDebugView.Expression.Values", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewValueTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;

	// V2: number formats.
	TestEqual(TEXT("%% is a literal percent"), FValue::MakeNumber(75.0).ToDisplayString(TEXT("%.0f%%")), FString(TEXT("75%")));
	TestEqual(TEXT("+ flag"), FValue::MakeNumber(2.46).ToDisplayString(TEXT("%+.1f")), FString(TEXT("+2.5")));
	TestEqual(TEXT("negative keeps its sign"), FValue::MakeNumber(-2.46).ToDisplayString(TEXT("%+.1f")), FString(TEXT("-2.5")));
	TestEqual(TEXT("zero padding"), FValue::MakeNumber(2.5).ToDisplayString(TEXT("%05.1f")), FString(TEXT("002.5")));
	TestEqual(TEXT("width"), FValue::MakeNumber(7.0).ToDisplayString(TEXT("[%3d]")), FString(TEXT("[  7]")));
	TestEqual(TEXT("no negative zero"), FValue::MakeNumber(-0.01).ToDisplayString(TEXT("%.1f")), FString(TEXT("0.0")));
	TestEqual(TEXT("%% before the conversion"), FValue::MakeNumber(3.0).ToDisplayString(TEXT("100%% x %d")), FString(TEXT("100% x 3")));

	// V3: non-finite numbers can't be JSON numbers.
	{
		const TSharedPtr<FJsonValue> NaN = FValue::MakeNumber(std::numeric_limits<double>::quiet_NaN()).ToJson();
		TestTrue(TEXT("NaN becomes a string"), NaN->Type == EJson::String && NaN->AsString() == TEXT("NaN"));
		const TSharedPtr<FJsonValue> Infinity = FValue::MakeNumber(-std::numeric_limits<double>::infinity()).ToJson();
		TestTrue(TEXT("-inf becomes a string"), Infinity->Type == EJson::String && Infinity->AsString() == TEXT("-inf"));
		TestEqual(TEXT("NaN displays as NaN"), FValue::MakeNumber(std::numeric_limits<double>::quiet_NaN()).ToDisplayString(), FString(TEXT("NaN")));
	}

	// V1: FVector subtypes such as FVector_NetQuantize read as vectors.
	{
		FHitResult Hit;
		Hit.Location = FVector(1.0, 2.0, 3.0);
		const FProperty* LocationProperty = FHitResult::StaticStruct()->FindPropertyByName(TEXT("Location"));
		const FValue Location = FValue::FromProperty(LocationProperty, LocationProperty->ContainerPtrToValuePtr<void>(&Hit), /*bDetach*/ false);
		TestTrue(TEXT("FVector_NetQuantize is a vector"), Location.GetType() == EValueType::Vector);
		TestTrue(TEXT("with the right value"), Location.TryGetVector() != nullptr && Location.TryGetVector()->Equals(FVector(1.0, 2.0, 3.0)));
	}

	// V5: storage changes don't change behaviour.
	TestTrue(TEXT("null object is null"), FValue::MakeObject(nullptr).IsNull());
	TestTrue(TEXT("bools are numbers"), [] { double Number = 0.0; return FValue::MakeBool(true).TryGetNumber(Number) && Number == 1.0; }());
	TestFalse(TEXT("empty string is falsy"), FValue::MakeString(FString()).IsTruthy());

	// E5: closing braces in templates.
	{
		FTextTemplate Template;
		FString Error;
		TestTrue(TEXT("template with }} compiles"), Template.Compile(TEXT("{{a}} = {1 + 1}"), nullptr, Error));
		FEvalContext Context;
		TestEqual(TEXT("}} is a literal }"), Template.Evaluate(Context, Error), FString(TEXT("{a} = 2")));
	}

	// E6: hex colours.
	FColor Color;
	TestTrue(TEXT("named colour"), ParseColor(TEXT("orange"), Color) && Color == FColor::Orange);
	TestTrue(TEXT("hex colour"), ParseColor(TEXT("#FF0000"), Color) && Color == FColor::Red);
	TestFalse(TEXT("non-hex digits are rejected"), ParseColor(TEXT("#zzzzzz"), Color));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewReflectionTest, "LiveDebugView.Expression.Reflection", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewReflectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;
	using namespace UE::LiveDebugView::Tests;

	USceneComponent* Component = NewObject<USceneComponent>(GetTransientPackage());

	FString Error;
	TestTrue(TEXT("reads a bitfield UPROPERTY"), Eval(TEXT("bVisible"), Component, Error).IsTruthy());
	TestTrue(TEXT("no error reading a property"), Error.IsEmpty());

	Error.Reset();
	const FValue Location = Eval(TEXT("K2_GetComponentLocation()"), Component, Error);
	TestTrue(TEXT("calls a const UFUNCTION"), Location.GetType() == EValueType::Vector && Error.IsEmpty());

	Error.Reset();
	TestEqual(TEXT("$Class builtin"), Eval(TEXT("$Class"), Component, Error).ToDisplayString(), FString(TEXT("SceneComponent")));

	Error.Reset();
	Eval(TEXT("SetVisibility()"), Component, Error);
	TestTrue(TEXT("functions with parameters are refused"), Error.Contains(TEXT("can't be called")));

	Error.Reset();
	Eval(TEXT("NoSuchProperty"), Component, Error);
	TestTrue(TEXT("unknown property names the class"), Error.Contains(TEXT("SceneComponent")) && Error.Contains(TEXT("NoSuchProperty")));

	Error.Reset();
	TestTrue(TEXT("null part-way along a path is null, not an error"), Eval(TEXT("$Owner.$Name"), Component, Error).IsNull() && Error.IsEmpty());

	FTextTemplate Template;
	Error.Reset();
	TestTrue(TEXT("template compiles"), Template.Compile(TEXT("{1 + 1} hp {{x} {2.6|%.0f}"), nullptr, Error));
	FEvalContext Context;
	TestEqual(TEXT("template evaluates"), Template.Evaluate(Context, Error), FString(TEXT("2 hp {x} 3")));

	// R4: fixed-size C arrays (UCurveVector::FloatCurves[3]) index like arrays, in expressions and in describe.
	{
		UCurveVector* Curve = NewObject<UCurveVector>(GetTransientPackage());
		Curve->FloatCurves[2].DefaultValue = 7.0f;
		TestEqual(TEXT("static array element member"), EvalNumber(*this, TEXT("FloatCurves[2].DefaultValue"), Curve), 7.0);
		Error.Reset();
		TestTrue(TEXT("out of range is null"), Eval(TEXT("FloatCurves[3]"), Curve, Error).IsNull() && Error.IsEmpty());

		FDescribeOptions Options;
		Options.Filter = TEXT("FloatCurves");
		Options.bCallFunctions = false;
		const TArray<FString> Paths = DescribedPaths(*DescribeObject(Curve, Options));
		TestTrue(FString::Printf(TEXT("describe lists FloatCurves[2] (%s)"), *FString::Join(Paths, TEXT(", "))), Paths.Contains(TEXT("FloatCurves[2]")));

		// The whole fixed-size array's value is a JSON array, not display text.
		const TSharedRef<FJsonObject> Response = DescribeObject(Curve, Options);
		const TArray<TSharedPtr<FJsonValue>>& Entries = Response->GetArrayField(TEXT("paths"));
		const TSharedPtr<FJsonValue>* WholeArray = Entries.FindByPredicate([](const TSharedPtr<FJsonValue>& Entry) { return Entry->AsObject()->GetStringField(TEXT("path")) == TEXT("FloatCurves"); });
		const TSharedPtr<FJsonValue> WholeArrayValue = WholeArray != nullptr ? (*WholeArray)->AsObject()->TryGetField(TEXT("value")) : nullptr;
		TestTrue(TEXT("FloatCurves value is a JSON array"), WholeArrayValue.IsValid() && WholeArrayValue->Type == EJson::Array);
	}

	// R1: at depth 2, arrays of objects list their elements by class.
	{
		USceneComponent* Parent = NewObject<USceneComponent>(GetTransientPackage());
		USceneComponent* Child = NewObject<USceneComponent>(GetTransientPackage());
		const FArrayProperty* ChildrenProperty = CastField<FArrayProperty>(USceneComponent::StaticClass()->FindPropertyByName(TEXT("AttachChildren")));
		if (TestNotNull(TEXT("AttachChildren exists"), ChildrenProperty))
		{
			FScriptArrayHelper Children(ChildrenProperty, ChildrenProperty->ContainerPtrToValuePtr<void>(Parent));
			const int32 ChildIndex = Children.AddValue();
			CastFieldChecked<FObjectPropertyBase>(ChildrenProperty->Inner)->SetObjectPropertyValue(Children.GetRawPtr(ChildIndex), Child);

			FDescribeOptions Options;
			Options.Filter = TEXT("AttachChildren");
			Options.Depth = 2;
			Options.bCallFunctions = false;
			Options.bIncludeEngineBase = true;
			const TArray<FString> Paths = DescribedPaths(*DescribeObject(Parent, Options));
			TestTrue(FString::Printf(TEXT("describe lists AttachChildren[SceneComponent] (%s)"), *FString::Join(Paths, TEXT(", "))), Paths.Contains(TEXT("AttachChildren[SceneComponent]")));

			// A class key is only listed when no other element is named like that class, since names resolve first.
			USphereComponent* Sphere = NewObject<USphereComponent>(Parent);
			USceneComponent* NamedLikeSphere = NewObject<USceneComponent>(Parent, TEXT("SphereComponent"));
			const FObjectPropertyBase* ChildrenInner = CastFieldChecked<FObjectPropertyBase>(ChildrenProperty->Inner);
			ChildrenInner->SetObjectPropertyValue(Children.GetRawPtr(Children.AddValue()), Sphere);
			ChildrenInner->SetObjectPropertyValue(Children.GetRawPtr(Children.AddValue()), NamedLikeSphere);
			const TArray<FString> NamedPaths = DescribedPaths(*DescribeObject(Parent, Options));
			TestTrue(FString::Printf(TEXT("a class key shadowed by a name is listed by index (%s)"), *FString::Join(NamedPaths, TEXT(", "))),
				NamedPaths.Contains(TEXT("AttachChildren[1]")) && !NamedPaths.Contains(TEXT("AttachChildren[SphereComponent]")));
			TestFalse(TEXT("three children are not truncated"), DescribeObject(Parent, Options)->GetBoolField(TEXT("truncated")));

			// Elements past the per-array limit mark the result truncated.
			while (Children.Num() <= 8)
			{
				ChildrenInner->SetObjectPropertyValue(Children.GetRawPtr(Children.AddValue()), Child);
			}
			TestTrue(TEXT("array element cap truncates"), DescribeObject(Parent, Options)->GetBoolField(TEXT("truncated")));

			// R5: hitting the visited-object cap marks the result truncated.
			Options.MaxVisitedObjects = 0;
			TestTrue(TEXT("visited cap truncates"), DescribeObject(Parent, Options)->GetBoolField(TEXT("truncated")));

			Children.EmptyValues();
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewSpecTest, "LiveDebugView.Spec.Parsing", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewSpecTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;

	auto Parse = [](const TCHAR* Json, FDebugViewSpec& OutSpec)
	{
		TArray<FString> Errors;
		ParseViewSpec(Json, OutSpec, Errors);
		return FString::Join(Errors, TEXT("; "));
	};

	{
		FDebugViewSpec Spec;
		const FString Errors = Parse(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent", "near": {"location": "$Viewer", "radius_m": 10}},
			"columns": [{"name": "Vis", "expr": "bVisible"}], "sort": "Vis",
			"views": [{"type": "table", "rules": [{"column": "Vis", "eq": true, "color": "Red"}]}, {"type": "sphere", "color": "Cyan"}]})J"), Spec);
		TestTrue(FString::Printf(TEXT("valid spec parses: %s"), *Errors), Errors.IsEmpty());
		TestEqual(TEXT("two views"), Spec.Views.Num(), 2);
		TestTrue(TEXT("near makes the view depend on the viewer"), Spec.bUsesViewer);
		TestEqual(TEXT("near radius"), Spec.Dataset.Select.Near.RadiusMeters, 10.0);
	}

	// Mismatched or unbalanced brackets are rejected before the engine reader sees them.
	for (const TCHAR* Json : { TEXT(R"J({"id": "t", "select": [})J"), TEXT(R"J({"id": "t", "select": {"class": "Pawn"})J"), TEXT(R"J({"id": "t"}])J") })
	{
		FDebugViewSpec Spec;
		const FString Errors = Parse(Json, Spec);
		TestTrue(FString::Printf(TEXT("bad brackets rejected: %s"), Json), Errors.Contains(TEXT("brackets don't match")));
	}
	{
		FDebugViewSpec Spec;
		const FString Errors = Parse(TEXT(R"J({"id": "t", "select": {"class": "Pawn", "name": "a}]["}, "views": [{"type": "table"}]})J"), Spec);
		TestFalse(FString::Printf(TEXT("brackets inside strings are ignored: %s"), *Errors), Errors.Contains(TEXT("brackets don't match")));
	}

	// SEL1: "near" as a string orders without a radius.
	{
		FDebugViewSpec Spec;
		const FString Errors = Parse(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent", "near": "$Viewer"}, "views": [{"type": "sphere"}]})J"), Spec);
		TestTrue(FString::Printf(TEXT("near shorthand parses: %s"), *Errors), Errors.IsEmpty());
		TestTrue(TEXT("near shorthand has a location"), Spec.Dataset.Select.Near.Location.IsValid());
		TestEqual(TEXT("near shorthand has no radius"), Spec.Dataset.Select.Near.RadiusMeters, 0.0);
	}

	// S4: "$Viewer" inside a string literal doesn't make a view per-viewer.
	{
		FDebugViewSpec Spec;
		const FString Errors = Parse(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "columns": [{"name": "Label", "expr": "\"$Viewer\""}], "views": [{"type": "table"}]})J"), Spec);
		TestTrue(FString::Printf(TEXT("string column parses: %s"), *Errors), Errors.IsEmpty());
		TestFalse(TEXT("a $Viewer string literal doesn't use the viewer"), Spec.bUsesViewer);

		FDebugViewSpec Distance;
		Parse(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "let": {"D": "$distance($Self, $Viewer)"}, "columns": [{"name": "Dist", "expr": "D"}], "views": [{"type": "table"}]})J"), Distance);
		TestTrue(TEXT("a column using a $Viewer let uses the viewer"), Distance.bUsesViewer);
	}

	auto ExpectError = [this](const TCHAR* Json, const TCHAR* ExpectedText)
	{
		FDebugViewSpec Spec;
		TArray<FString> Errors;
		const bool bParsed = ParseViewSpec(Json, Spec, Errors);
		const FString Joined = FString::Join(Errors, TEXT("; "));
		TestFalse(FString::Printf(TEXT("rejected: %s"), Json), bParsed);
		TestTrue(FString::Printf(TEXT("error mentions '%s' (got: %s)"), ExpectedText, *Joined), Joined.Contains(ExpectedText));
	};

	ExpectError(TEXT(R"J({"select": {"class": "SceneComponent"}, "views": [{"type": "sphere"}]})J"), TEXT("spec.id"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "views": [{"type": "hologram"}]})J"), TEXT("not a view type"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "NoSuchClassAnywhere"}, "views": [{"type": "sphere"}]})J"), TEXT("no loaded class"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "columns": [{"name": "A", "expr": "1"}], "sort": "B", "views": [{"type": "table"}]})J"), TEXT("spec.sort"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "let": {"A": "1"}, "columns": [{"name": "A", "expr": "2"}], "views": [{"type": "table"}]})J"), TEXT("same name as a let"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "views": [{"type": "line"}]})J"), TEXT("spec.views[0].to"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "columns": ["$nosuchfunction()"], "views": [{"type": "table"}]})J"), TEXT("Unknown function"));

	// S1: lets in written order.
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "let": {"Aim": "Target.$Location", "Target": "$Owner"}, "views": [{"type": "sphere"}]})J"), TEXT("spec.let.Aim: 'Target' is a let defined after this one"));

	// S2: strict schema.
	ExpectError(TEXT(R"J({"id": "t", "select": {"clas": "SceneComponent"}, "views": [{"type": "sphere"}]})J"), TEXT("spec.select.clas: unknown field; did you mean \"class\"?"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent", "max": "50"}, "views": [{"type": "sphere"}]})J"), TEXT("spec.select.max: expected a number, got a string"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "columns": ["1"], "views": [{"type": "table", "anchor": "Middle"}]})J"), TEXT("spec.views[0].anchor: unknown anchor 'Middle'"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "columns": [{"name": "HP", "expr": "1"}], "views": [{"type": "table", "rules": [{"column": "Health", "lt": 30}]}]})J"), TEXT("rules[0].column: no column named 'Health'"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "columns": [{"name": "A", "expr": "1"}, {"name": "A", "expr": "2"}], "views": [{"type": "table"}]})J"), TEXT("'A' is already a column"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "views": [{"type": "sphere", "raduis": 5}]})J"), TEXT("did you mean \"radius\"?"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "views": [{"type": "rings", "radii_m": [10, -5]}]})J"), TEXT("radii_m[1]"));

	// SEL1: the old flat form gets a correction.
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent", "near": "$Viewer", "radius_m": 20}, "views": [{"type": "sphere"}]})J"), TEXT("moved into near; write \"near\": {\"location\": \"$Viewer\", \"radius_m\": 20}"));

	auto ExpectTrackerError = [this](const TCHAR* Json, const TCHAR* ExpectedText)
	{
		FTrackerSpec Tracker;
		TArray<FString> Errors;
		const bool bParsed = ParseTrackerSpec(Json, Tracker, Errors);
		const FString Joined = FString::Join(Errors, TEXT("; "));
		TestFalse(FString::Printf(TEXT("rejected: %s"), Json), bParsed);
		TestTrue(FString::Printf(TEXT("error mentions '%s' (got: %s)"), ExpectedText, *Joined), Joined.Contains(ExpectedText));
	};

	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "my metric", "sample": "1"}]})J"), TEXT("must be an identifier"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "b", "history": "1", "keep": 0}]})J"), TEXT("must be between 1 and"));
	// Limits: ordering operands must be numbers, ring radii are bounded, stats can't be shown twice, history keep counts toward the budget.
	ExpectError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "columns": [{"name": "D", "expr": "1"}], "views": [{"type": "table", "rules": [{"column": "D", "lt": "-", "color": "Red"}]}]})J"), TEXT("expected a number"));
	ExpectError(TEXT(R"J({"id": "t", "select": {"viewer": true}, "views": [{"type": "rings", "radii_m": [1e100]}]})J"), TEXT("at most 100000"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}], "table": {"show": ["hp", "hp"]}})J"), TEXT("'hp' is shown twice"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent", "max": 1000}, "max_rows": 2000, "metrics": [{"name": "a", "history": "1", "keep": 50}, {"name": "b", "history": "1", "keep": 50}, {"name": "c", "history": "1", "keep": 50}, {"name": "d", "history": "1", "keep": 50}]})J"), TEXT("plus history values kept"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "b", "sample": "1", "keep": 3}]})J"), TEXT("only history metrics"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "b", "history": "1"}, {"name": "b_history", "sample": "1"}]})J"), TEXT("'b_history' is used twice"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}], "table": {"show": ["hp_mena"]}})J"), TEXT("'hp_mena' is not a stat of this tracker; did you mean \"hp_mean\"?"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}], "computed": ["hp * 2"]})J"), TEXT("tracker.computed[0]: expected an object"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}], "table": {"rules": [{"column": "armor", "lt": 1}]}})J"), TEXT("no stat named 'armor'"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}], "window": 5})J"), TEXT("tracker.window: unknown field"));

	// Limits that keep a spec from exhausting the server, and stat names that would clash.
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}], "window_s": 600, "rate_hz": 120})J"), TEXT("samples per row"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "a", "sample": "1"}, {"name": "b", "sample": "1"}], "max_rows": 2000, "window_s": 200, "rate_hz": 30})J"), TEXT("the limit is 4000000"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "_alive", "sample": "1"}]})J"), TEXT("not starting with _"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "true", "sample": "1"}]})J"), TEXT("true/false/null"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1", "history": "1"}]})J"), TEXT("not several"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent", "max": 50}, "metrics": [{"name": "hp", "sample": "1"}], "max_rows": 10})J"), TEXT("below select.max"));
	ExpectTrackerError(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}], "table": {"show": ["hp", 3]}})J"), TEXT("tracker.table.show"));
	{
		const FString LongName = FString::ChrN(300, TEXT('a'));
		const FString Json = FString::Printf(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "%s"}]})J"), *LongName);
		ExpectTrackerError(*Json, TEXT("the limit is 256"));
	}

	{
		FTrackerSpec Tracker;
		TArray<FString> Errors;
		const bool bParsed = ParseTrackerSpec(TEXT(R"J({"id": "t", "select": {"class": "SceneComponent"}, "metrics": [{"name": "hp", "sample": "1"}],
			"table": {"show": ["hp", "hp_max"], "anchor": "BottomLeft", "rules": [{"column": "hp_max", "gt": 0, "color": "Red"}]}})J"), Tracker, Errors);
		TestTrue(FString::Printf(TEXT("valid tracker parses: %s"), *FString::Join(Errors, TEXT("; "))), bParsed);
		TestTrue(TEXT("tracker anchor"), Tracker.Anchor == EScreenAnchor::BottomLeft);
	}

	FTableRuleSpec Rule;
	Rule.Column = TEXT("HP");
	Rule.Operator = ERuleOperator::Less;
	Rule.Operand = FValue::MakeNumber(30.0);
	TestTrue(TEXT("lt rule matches below"), DoesRuleMatch(Rule, FValue::MakeNumber(10.0)));
	TestFalse(TEXT("lt rule doesn't match above"), DoesRuleMatch(Rule, FValue::MakeNumber(50.0)));
	TestFalse(TEXT("rules never match null"), DoesRuleMatch(Rule, FValue::MakeNull()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewSerializationTest, "LiveDebugView.Replication.Serialization", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewSerializationTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;

	FViewResult Original;
	// Built as locals and copied in: a reference from AddDefaulted_GetRef would dangle once the array grows.
	FShape Line;
	Line.Type = EShapeType::Line;
	Line.A = FVector(1.0, 2.0, 3.0);
	Line.B = FVector(4.0, 5.0, 6.0);
	Line.Color = FColor::Red;
	Original.Shapes.Add(Line);
	FShape Text;
	Text.Type = EShapeType::Text;
	Text.Text = TEXT("60 hp");
	Original.Shapes.Add(Text);
	FShape Box;
	Box.Type = EShapeType::Box;
	Box.A = FVector(10.0, 20.0, 30.0);
	Box.B = FVector(0.0, 45.0, 0.0);
	Box.Extent = FVector(500.0, 250.0, 100.0);
	Original.Shapes.Add(Box);
	FTableResult& Table = Original.Tables.AddDefaulted_GetRef();
	Table.Title = TEXT("Robots");
	Table.Anchor = EScreenAnchor::BottomLeft;
	Table.Headers = { TEXT("Name"), TEXT("HP") };
	Table.Cells = { { FTableCell{ TEXT("Robot_0"), FColor::White }, FTableCell{ TEXT("30"), FColor::Red } } };
	for (int32 Index = 0; Index < 8; ++Index)
	{
		Original.Errors.Add(FString::Printf(TEXT("error %d"), Index));
	}
	Original.CandidateCount = 7;
	Original.bTruncated = true;

	TArray<uint8> Payload;
	FMemoryWriter Writer(Payload);
	SerializeDrawable(Writer, Original);

	FViewResult Copy;
	FMemoryReader Reader(Payload);
	SerializeDrawable(Reader, Copy);

	TestFalse(TEXT("round trip reads cleanly"), Reader.IsError());
	if (!TestEqual(TEXT("shape count"), Copy.Shapes.Num(), 3)
		|| !TestEqual(TEXT("table count"), Copy.Tables.Num(), 1)
		|| !TestTrue(TEXT("table cells"), Copy.Tables[0].Cells.Num() == 1 && Copy.Tables[0].Cells[0].Num() == 2))
	{
		return false;
	}
	TestTrue(TEXT("line end points"), Copy.Shapes[0].A.Equals(Line.A) && Copy.Shapes[0].B.Equals(Line.B));
	TestEqual(TEXT("line colour"), Copy.Shapes[0].Color, FColor::Red);
	TestEqual(TEXT("text"), Copy.Shapes[1].Text, FString(TEXT("60 hp")));
	TestTrue(TEXT("box centre, rotation and extent"), Copy.Shapes[2].A.Equals(Box.A) && Copy.Shapes[2].B.Equals(Box.B) && Copy.Shapes[2].Extent.Equals(Box.Extent));
	TestEqual(TEXT("table title"), Copy.Tables[0].Title, FString(TEXT("Robots")));
	TestTrue(TEXT("table anchor"), Copy.Tables[0].Anchor == EScreenAnchor::BottomLeft);
	TestEqual(TEXT("table cell text"), Copy.Tables[0].Cells[0][1].Text, FString(TEXT("30")));
	TestEqual(TEXT("table cell colour"), Copy.Tables[0].Cells[0][1].Color, FColor::Red);
	TestEqual(TEXT("only the first five errors are sent"), Copy.Errors.Num(), 5);
	TestEqual(TEXT("candidate count"), Copy.CandidateCount, 7);
	TestTrue(TEXT("truncated flag"), Copy.bTruncated);

	// SaveDrawable caps shapes without touching the source result.
	{
		TArray<uint8> Capped;
		FMemoryWriter CappedWriter(Capped);
		SaveDrawable(CappedWriter, Original, 1, TEXT("only one shape"));
		FViewResult CappedCopy;
		FMemoryReader CappedReader(Capped);
		SerializeDrawable(CappedReader, CappedCopy);
		TestFalse(TEXT("capped payload reads cleanly"), CappedReader.IsError());
		TestEqual(TEXT("capped to one shape"), CappedCopy.Shapes.Num(), 1);
		TestEqual(TEXT("cap note comes first"), CappedCopy.Errors.Num() > 0 ? CappedCopy.Errors[0] : FString(), FString(TEXT("only one shape")));
		TestEqual(TEXT("still at most five errors"), CappedCopy.Errors.Num(), 5);
		TestEqual(TEXT("source result keeps its shapes"), Original.Shapes.Num(), 3);
	}

	TArray<uint8> Corrupt = Payload;
	Corrupt[0] = 99;
	FViewResult Rejected;
	FMemoryReader CorruptReader(Corrupt);
	SerializeDrawable(CorruptReader, Rejected);
	TestTrue(TEXT("an unknown version is rejected"), CorruptReader.IsError());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewEvaluatorTest, "LiveDebugView.Runtime.Evaluator", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewEvaluatorTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;
	using namespace UE::LiveDebugView::Tests;

	FTestWorld TestWorld;
	UWorld& World = *TestWorld.World;
	ALiveDebugViewTestActor* Near = TestWorld.Spawn(100.0, 10.0f);
	ALiveDebugViewTestActor* Middle = TestWorld.Spawn(200.0, 60.0f);
	ALiveDebugViewTestActor* Far = TestWorld.Spawn(500.0, 80.0f);

	// near: radius and nearest-first ordering.
	{
		FViewResult Result;
		EvaluateDataset(ParseDataset(*this, TEXT(R"J({"select": {"class": "LiveDebugViewTestActor", "near": {"location": "$Viewer", "radius_m": 3}}, "columns": ["Health"]})J")),
			World, TestWorld.Viewer, Result);
		TestEqual(TEXT("radius keeps two"), Result.Rows.Num(), 2);
		TestTrue(TEXT("nearest first"), Result.Rows.Num() == 2 && Result.Rows[0].Object.Get() == Near && Result.Rows[1].Object.Get() == Middle);
	}

	// where.
	{
		FViewResult Result;
		EvaluateDataset(ParseDataset(*this, TEXT(R"J({"select": {"class": "LiveDebugViewTestActor", "where": "Health > 50"}, "columns": ["Health"]})J")), World, TestWorld.Viewer, Result);
		TestEqual(TEXT("where keeps two"), Result.Rows.Num(), 2);
	}

	// A where that fails keeps no rows, even when its null result negates to true.
	{
		FViewResult Result;
		EvaluateDataset(ParseDataset(*this, TEXT(R"J({"select": {"class": "LiveDebugViewTestActor", "where": "!NoSuchProperty"}, "columns": ["Health"]})J")), World, TestWorld.Viewer, Result);
		TestEqual(TEXT("failed where keeps none"), Result.Rows.Num(), 0);
		const FString Errors = FString::Join(Result.Errors, TEXT("; "));
		TestTrue(FString::Printf(TEXT("failed where is reported (%s)"), *Errors), Errors.Contains(TEXT("NoSuchProperty")));
	}

	// A shape param that isn't a location reports why its shape is missing; long cell text is clipped.
	{
		const FDebugViewSpec Spec = ParseView(*this, TEXT(R"J({"id": "t", "select": {"class": "LiveDebugViewTestActor"},
			"columns": [{"name": "Long", "expr": "\"xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx\""}],
			"views": [{"type": "point", "center": "Health"}, {"type": "table"}]})J"));
		FViewResult Result;
		EvaluateView(Spec, World, TestWorld.Viewer, Result);
		TestEqual(TEXT("no points"), Result.Shapes.Num(), 0);
		const FString Errors = FString::Join(Result.Errors, TEXT("; "));
		TestTrue(FString::Printf(TEXT("non-location center is reported (%s)"), *Errors), Errors.Contains(TEXT("isn't a location")));
		const bool bHasCell = Result.Tables.Num() == 1 && Result.Tables[0].Cells.Num() > 0 && Result.Tables[0].Cells[0].Num() == 1;
		TestTrue(TEXT("table cells are clipped"), bHasCell && Result.Tables[0].Cells[0][0].Text.Len() <= MaxCellCharactersDrawn);
	}

	// S3: sorting over candidates cut by select.max.
	{
		FViewResult Result;
		EvaluateDataset(ParseDataset(*this, TEXT(R"J({"select": {"class": "LiveDebugViewTestActor", "max": 2}, "columns": ["Health"], "sort": "Health"})J")), World, TestWorld.Viewer, Result);
		const FString Errors = FString::Join(Result.Errors, TEXT("; "));
		TestTrue(FString::Printf(TEXT("sort over truncated candidates is noted (%s)"), *Errors), Errors.Contains(TEXT("sorted over 2 of 3 candidates")));
	}

	// EV2: without a sort the limit applies before columns; with one, only the sort column sees every candidate.
	{
		ALiveDebugViewTestActor::CountedValueCalls = 0;
		FViewResult Result;
		EvaluateDataset(ParseDataset(*this, TEXT(R"J({"select": {"class": "LiveDebugViewTestActor"}, "columns": [{"name": "C", "expr": "GetCountedValue()"}], "limit": 2})J")), World, TestWorld.Viewer, Result);
		TestEqual(TEXT("limit without sort"), Result.Rows.Num(), 2);
		TestEqual(TEXT("columns only evaluated for the rows kept"), ALiveDebugViewTestActor::CountedValueCalls, 2);

		ALiveDebugViewTestActor::CountedValueCalls = 0;
		FViewResult Sorted;
		EvaluateDataset(ParseDataset(*this, TEXT(R"J({"select": {"class": "LiveDebugViewTestActor"}, "columns": ["Health", {"name": "C", "expr": "GetCountedValue()"}], "sort": "Health", "descending": true, "limit": 2})J")),
			World, TestWorld.Viewer, Sorted);
		TestTrue(TEXT("sorted then limited: the two healthiest"), Sorted.Rows.Num() == 2 && Sorted.Rows[0].Object.Get() == Far && Sorted.Rows[1].Object.Get() == Middle);
		TestEqual(TEXT("non-sort columns only evaluated for the rows kept"), ALiveDebugViewTestActor::CountedValueCalls, 2);
	}

	// EV1: a let is evaluated once per row, however many columns, params and templates use it.
	{
		const FDebugViewSpec Spec = ParseView(*this, TEXT(R"J({"id": "t", "select": {"class": "LiveDebugViewTestActor"}, "let": {"C": "GetCountedValue()"},
			"columns": [{"name": "A", "expr": "C"}, {"name": "B", "expr": "C + 1"}],
			"views": [{"type": "label", "text": "{A} {C} {B}", "offset_z": "C * 10"}]})J"));
		ALiveDebugViewTestActor::CountedValueCalls = 0;
		FViewResult Result;
		EvaluateView(Spec, World, TestWorld.Viewer, Result);
		TestEqual(TEXT("three labels"), Result.Shapes.Num(), 3);
		TestEqual(TEXT("each let evaluated once per row"), ALiveDebugViewTestActor::CountedValueCalls, 3);
		TestEqual(TEXT("templates read column values"), Result.Shapes.Num() > 0 ? Result.Shapes[0].Text : FString(), FString(TEXT("1 1 2")));
	}

	// EV3: component classes are found through the object hash, limited to this world.
	{
		FViewResult Result;
		EvaluateDataset(ParseDataset(*this, TEXT(R"J({"select": {"class": "SceneComponent", "name": "TestRoot"}, "columns": ["$Name"]})J")), World, TestWorld.Viewer, Result);
		TestEqual(TEXT("one root component per test actor"), Result.Rows.Num(), 3);
	}

	// T1: rows outlive the selection, are dimmed while out of it, die with their object, and are evicted past max_rows.
	{
		FTrackerSpec TrackerSpec;
		TArray<FString> Errors;
		TestTrue(TEXT("tracker parses"), ParseTrackerSpec(TEXT(R"J({"id": "churn", "select": {"class": "LiveDebugViewTestActor", "near": "$Viewer", "max": 2}, "max_rows": 3,
			"metrics": [{"name": "hp", "sample": "Health"}]})J"), TrackerSpec, Errors));
		FTracker Tracker(MoveTemp(TrackerSpec), 0.0);

		World.TimeSeconds = 1.0;
		Tracker.Tick(World, TestWorld.Viewer, 1.1f);
		TestEqual(TEXT("two nearest selected"), Tracker.GetRowCount(), 2);

		// Two new actors become the nearest: the old rows stay, out of the selection, until max_rows forces one out.
		ALiveDebugViewTestActor* Closer = TestWorld.Spawn(50.0, 20.0f);
		ALiveDebugViewTestActor* Closest = TestWorld.Spawn(25.0, 30.0f);
		World.TimeSeconds = 3.0;
		Tracker.Tick(World, TestWorld.Viewer, 1.1f);
		TestEqual(TEXT("capped at max_rows"), Tracker.GetRowCount(), 3);
		const TArray<FTableCell>* CloserRow = FindTableRow(Tracker.GetResult(), Closer->GetName());
		TestTrue(TEXT("selected rows are white"), CloserRow != nullptr && (*CloserRow)[0].Color == FTracker::SelectedRowColor);
		const TArray<FTableCell>* KeptOld = FindTableRow(Tracker.GetResult(), Near->GetName());
		if (KeptOld == nullptr)
		{
			KeptOld = FindTableRow(Tracker.GetResult(), Middle->GetName());
		}
		TestTrue(TEXT("one old row kept, dimmed"), KeptOld != nullptr && (*KeptOld)[0].Color == FTracker::UnselectedRowColor);

		// Destroying its object marks the old row dead; it keeps its stats.
		if (KeptOld != nullptr)
		{
			const FString OldName = (*KeptOld)[0].Text;
			(OldName == Near->GetName() ? Near : Middle)->Destroy();
			World.TimeSeconds = 5.0;
			Tracker.Tick(World, TestWorld.Viewer, 1.1f);
			const TArray<FTableCell>* DeadRow = FindTableRow(Tracker.GetResult(), OldName);
			TestTrue(TEXT("dead rows are silver"), DeadRow != nullptr && (*DeadRow)[0].Color == FTracker::DeadRowColor);
		}
		TestNotNull(TEXT("closest is tracked"), FindTableRow(Tracker.GetResult(), Closest->GetName()));
	}
	// T2: history keeps the latest distinct values in order, beyond the window, and counts only real changes.
	{
		FTrackerSpec TrackerSpec;
		TArray<FString> Errors;
		TestTrue(TEXT("history tracker parses"), ParseTrackerSpec(TEXT(R"J({"id": "flow", "select": {"class": "LiveDebugViewTestActor", "near": "$Viewer", "max": 1}, "window_s": 1, "rate_hz": 10,
			"metrics": [{"name": "state", "history": "Health > 50 ? \"Healthy\" : \"Hurt\"", "keep": 3}]})J"), TrackerSpec, Errors));
		FTracker Tracker(MoveTemp(TrackerSpec), 0.0);
		ALiveDebugViewTestActor* Subject = TestWorld.Spawn(10.0, 80.0f);
		const float Healths[] = { 80.0f, 80.0f, 20.0f, 90.0f, 10.0f, 10.0f };
		double Time = 10.0;
		for (const float Health : Healths)
		{
			Subject->Health = Health;
			Time += 2.0;
			World.TimeSeconds = Time;
			Tracker.Tick(World, TestWorld.Viewer, 2.0f);
		}
		const TSharedRef<FJsonObject> Stats = Tracker.GetStatsJson(World, TestWorld.Viewer);
		const TSharedPtr<FJsonObject>* SubjectRow = nullptr;
		for (const TSharedPtr<FJsonValue>& Row : Stats->GetArrayField(TEXT("rows")))
		{
			if (Row->AsObject()->GetStringField(TEXT("_object")) == Subject->GetName())
			{
				SubjectRow = &Row->AsObject();
			}
		}
		TestNotNull(TEXT("subject has a stats row"), SubjectRow);
		if (SubjectRow != nullptr)
		{
			TestEqual(TEXT("history text"), (*SubjectRow)->GetStringField(TEXT("state_history")), FString(TEXT("Hurt > Healthy > Hurt")));
			TestEqual(TEXT("three changes, the first value isn't one"), (*SubjectRow)->GetNumberField(TEXT("state_changes")), 3.0);
			TestEqual(TEXT("in the current value since it began"), (*SubjectRow)->GetNumberField(TEXT("state_ago")), 2.0);
			const TSharedPtr<FJsonObject>* Timelines = nullptr;
			TestTrue(TEXT("stats carry the timeline"), (*SubjectRow)->TryGetObjectField(TEXT("_history"), Timelines));
			if (Timelines != nullptr)
			{
				const TArray<TSharedPtr<FJsonValue>>& Timeline = (*Timelines)->GetArrayField(TEXT("state"));
				TestEqual(TEXT("timeline length"), Timeline.Num(), 3);
				TestEqual(TEXT("timeline starts when Hurt began"), Timeline.Num() > 0 ? Timeline[0]->AsObject()->GetNumberField(TEXT("t")) : -1.0, 16.0);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewTrackerStatsTest, "LiveDebugView.Runtime.TrackerStats", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewTrackerStatsTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;
	using namespace UE::LiveDebugView::TrackerStats;

	double Amount = 0.0;
	TestTrue(TEXT("rising counts an increase"), IsTransition(ECountMode::Rising, FValue::MakeNumber(1.0), FValue::MakeNumber(3.0), Amount) && Amount == 2.0);
	TestFalse(TEXT("rising ignores a decrease"), IsTransition(ECountMode::Rising, FValue::MakeNumber(3.0), FValue::MakeNumber(1.0), Amount));
	TestTrue(TEXT("falling on a bool means turning false"), IsTransition(ECountMode::Falling, FValue::MakeBool(true), FValue::MakeBool(false), Amount));
	TestTrue(TEXT("losing a value is a change"), IsTransition(ECountMode::Change, FValue::MakeString(TEXT("a")), FValue::MakeNull(), Amount));
	TestFalse(TEXT("rising never counts null"), IsTransition(ECountMode::Rising, FValue::MakeNull(), FValue::MakeNumber(1.0), Amount));
	TestTrue(TEXT("text changes count"), IsTransition(ECountMode::Change, FValue::MakeString(TEXT("Idle")), FValue::MakeString(TEXT("Run")), Amount));

	TArray<double> Values;
	for (int32 Value = 20; Value >= 1; --Value)
	{
		Values.Add(Value);
	}
	FSampleStats Stats;
	TestTrue(TEXT("stats from samples"), ComputeSampleStats(Values, Stats));
	TestEqual(TEXT("min"), Stats.Min, 1.0);
	TestEqual(TEXT("max"), Stats.Max, 20.0);
	TestEqual(TEXT("mean"), Stats.Mean, 10.5);
	TestEqual(TEXT("p95 (nearest rank)"), Stats.P95, 19.0);
	TArray<double> NoValues;
	TestFalse(TEXT("no samples, no stats"), ComputeSampleStats(NoValues, Stats));

	const TArray<double> Totals = { 2.0, 4.0, 9.0 };
	TestEqual(TEXT("counts add up"), Combine(GetCombine(TEXT("_rate"), true), Totals), 15.0);
	TestEqual(TEXT("sample means average"), Combine(GetCombine(TEXT("_mean"), false), Totals), 5.0);
	TestEqual(TEXT("_ago takes the most recent"), Combine(GetCombine(TEXT("_ago"), true), Totals), 2.0);
	TestEqual(TEXT("_p95 takes the largest"), Combine(GetCombine(TEXT("_p95"), false), Totals), 9.0);

	// T4: recent errors only, with counts, capped.
	FRecentErrors Errors;
	Errors.Add(TEXT("a"), 0.0);
	Errors.Add(TEXT("a"), 0.5);
	Errors.Add(TEXT("b"), 1.0);
	TArray<FString> Strings = Errors.ToStrings();
	TestEqual(TEXT("most recent first, with counts"), FString::Join(Strings, TEXT("|")), FString(TEXT("b|a (x2)")));
	Errors.Prune(5.75);
	TestEqual(TEXT("old errors expire"), FString::Join(Errors.ToStrings(), TEXT("|")), FString(TEXT("b")));
	for (int32 Index = 0; Index < 30; ++Index)
	{
		Errors.Add(FString::Printf(TEXT("error %d"), Index), 10.0 + Index);
	}
	const TArray<FString> CappedStrings = Errors.ToStrings();
	if (TestEqual(TEXT("capped"), CappedStrings.Num(), FRecentErrors::MaxMessages))
	{
		TestEqual(TEXT("the newest are kept"), CappedStrings[0], FString(TEXT("error 29")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLiveDebugViewSendSchedulerTest, "LiveDebugView.Replication.SendScheduler", UE::LiveDebugView::Tests::TestFlags)

bool FLiveDebugViewSendSchedulerTest::RunTest(const FString& Parameters)
{
	using namespace UE::LiveDebugView;
	using namespace UE::LiveDebugView::Tests;

	auto PopAll = [](FSendScheduler& Scheduler, double Now)
	{
		TArray<FOutgoingChunk> Chunks;
		FOutgoingChunk Chunk;
		while (Scheduler.PopChunk(Now, Chunk))
		{
			Chunks.Add(Chunk);
		}
		return Chunks;
	};

	// Only changed payloads are sent, one in flight per id.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(1e6, 1.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.QueuePending(0.0);
		TArray<FOutgoingChunk> Sent = PopAll(Scheduler, 0.0);
		if (!TestEqual(TEXT("first payload sent"), Sent.Num(), 1))
		{
			return false;
		}

		Scheduler.SetPending(TEXT("v"), MakePayload(100, 2));
		Scheduler.QueuePending(0.1);
		TestEqual(TEXT("nothing new while the previous is unacked"), PopAll(Scheduler, 0.1).Num(), 0);

		Scheduler.Acknowledge(TEXT("v"), Sent[0].Number);
		Scheduler.QueuePending(0.2);
		Sent = PopAll(Scheduler, 0.2);
		if (!TestTrue(TEXT("newest version sent after the ack"), Sent.Num() == 1 && Sent[0].Data.Num() > 0 && Sent[0].Data[0] == 2))
		{
			return false;
		}
		Scheduler.Acknowledge(TEXT("v"), Sent[0].Number);

		Scheduler.SetPending(TEXT("v"), MakePayload(100, 2));
		Scheduler.QueuePending(0.3);
		TestEqual(TEXT("unchanged payloads aren't resent"), PopAll(Scheduler, 0.3).Num(), 0);
	}

	// RP2: an unacked payload is resent after the ack timeout, even when unchanged.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(1e6, 1.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.QueuePending(0.0);
		PopAll(Scheduler, 0.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.QueuePending(1.0);
		TestEqual(TEXT("not resent before the timeout"), PopAll(Scheduler, 1.0).Num(), 0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.QueuePending(FSendScheduler::AckTimeoutSeconds + 1.0);
		TestEqual(TEXT("resent after the timeout"), PopAll(Scheduler, FSendScheduler::AckTimeoutSeconds + 1.0).Num(), 1);
	}

	// An unacked payload is resent after the timeout even when nothing set it again.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(1e6, 1.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.QueuePending(0.0);
		PopAll(Scheduler, 0.0);
		Scheduler.QueuePending(FSendScheduler::AckTimeoutSeconds + 1.0);
		TestEqual(TEXT("resent without a new SetPending"), PopAll(Scheduler, FSendScheduler::AckTimeoutSeconds + 1.0).Num(), 1);
	}

	// A payload the client never acks stops being resent after MaxAckTimeoutsPerPayload timeouts; a new one is sent.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(1e6, 1.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.QueuePending(0.0);
		PopAll(Scheduler, 0.0);
		const double Step = FSendScheduler::AckTimeoutSeconds + 1.0;
		int32 Resends = 0;
		for (int32 Timeout = 1; Timeout <= FSendScheduler::MaxAckTimeoutsPerPayload + 1; ++Timeout)
		{
			Scheduler.QueuePending(Step * Timeout);
			Resends += PopAll(Scheduler, Step * Timeout).Num();
		}
		TestEqual(TEXT("resent until the timeout cap"), Resends, FSendScheduler::MaxAckTimeoutsPerPayload - 1);
		const double Later = Step * (FSendScheduler::MaxAckTimeoutsPerPayload + 2);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 2));
		Scheduler.QueuePending(Later);
		TestEqual(TEXT("a changed payload is sent after giving up"), PopAll(Scheduler, Later).Num(), 1);
	}

	// A removed id is removed on the client even when its ack timed out and it hasn't been re-queued since.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(1e6, 1.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.QueuePending(0.0);
		PopAll(Scheduler, 0.0);
		Scheduler.QueuePending(FSendScheduler::AckTimeoutSeconds + 1.0);
		Scheduler.RemoveInactive([](const FString&) { return false; });
		const TArray<FOutgoingChunk> Sent = PopAll(Scheduler, FSendScheduler::AckTimeoutSeconds + 1.0);
		TestTrue(TEXT("removal sent after an ack timeout, and the resend dropped"), Sent.Num() == 1 && Sent[0].Kind == EOutgoingKind::Removal && Sent[0].Id == TEXT("v"));
	}

	// Removals are queued, not sent all at once, and go after responses but ahead of result chunks.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(1e6, 1.0);
		for (int32 Index = 0; Index < 3; ++Index)
		{
			Scheduler.SetPending(FString::Printf(TEXT("v%d"), Index), MakePayload(100, 1));
		}
		Scheduler.QueuePending(0.0);
		for (const FOutgoingChunk& Sent : PopAll(Scheduler, 0.0))
		{
			Scheduler.Acknowledge(Sent.Id, Sent.Number);
		}
		Scheduler.RemoveInactive([](const FString& Id) { return Id == TEXT("v0"); });
		Scheduler.SetPending(TEXT("v0"), MakePayload(100, 2));
		Scheduler.QueuePending(0.1);
		Scheduler.QueueResponse(1, Bytes(10, 'x'));

		FOutgoingChunk Chunk;
		TestTrue(TEXT("removals wait in the queue until popped"), Scheduler.HasQueuedChunks());
		TArray<EOutgoingKind> Kinds;
		while (Scheduler.PopChunk(0.1, Chunk))
		{
			Kinds.Add(Chunk.Kind);
		}
		const TArray<EOutgoingKind> Expected = { EOutgoingKind::Response, EOutgoingKind::Removal, EOutgoingKind::Removal, EOutgoingKind::Result };
		TestTrue(TEXT("response, then removals, then results"), Kinds == Expected);
	}

	// Every chunk is charged; view chunks stop once the budget is spent.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(5000.0, 1.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(10000, 1));
		Scheduler.QueuePending(0.0);
		TestEqual(TEXT("two chunks fit a 5000 byte budget"), PopAll(Scheduler, 0.0).Num(), 2);
		Scheduler.AddBudget(5000.0, 1.0);
		TestEqual(TEXT("the rest goes when budget returns"), PopAll(Scheduler, 1.0).Num(), 1);
	}

	// Responses go first and may borrow up to one second of budget, no more.
	{
		FSendScheduler Scheduler;
		Scheduler.AddBudget(FSendScheduler::ChunkSize, 0.0);
		Scheduler.SetPending(TEXT("v"), MakePayload(100, 1));
		Scheduler.AddBudget(FSendScheduler::ChunkSize, 1.0);
		Scheduler.QueuePending(0.0);
		Scheduler.QueueResponse(7, Bytes(3 * FSendScheduler::ChunkSize, 'x'));
		TArray<FOutgoingChunk> Sent = PopAll(Scheduler, 0.0);
		TestTrue(TEXT("RP3: responses before view data"), !Sent.IsEmpty() && Sent[0].Kind == EOutgoingKind::Response);
		TestEqual(TEXT("borrowing stops at one second of budget"), Sent.Num(), 2);
	}

	// Busy replies stop queuing at MaxBusyResponsesQueued.
	{
		FSendScheduler Scheduler;
		int32 Queued = 0;
		for (int32 RequestId = 0; RequestId < 3 * FSendScheduler::MaxBusyResponsesQueued; ++RequestId)
		{
			Queued += Scheduler.QueueBusyResponse(RequestId) ? 1 : 0;
		}
		TestEqual(TEXT("busy replies capped"), Queued, FSendScheduler::MaxBusyResponsesQueued);
	}

	// RP1: at most four responses in flight, and a cap on queued response bytes.
	{
		FSendScheduler Scheduler;
		for (int32 RequestId = 0; RequestId < FSendScheduler::MaxResponsesInFlight; ++RequestId)
		{
			TestTrue(TEXT("accepts while under the limit"), Scheduler.CanAcceptRequest());
			Scheduler.QueueResponse(RequestId, Bytes(10, 'x'));
		}
		TestFalse(TEXT("refuses at the limit"), Scheduler.CanAcceptRequest());
		Scheduler.AddBudget(1e6, 1.0);
		PopAll(Scheduler, 0.0);
		TestTrue(TEXT("accepts again once sent"), Scheduler.CanAcceptRequest());

		const int32 Big = 3 * 1024 * 1024;
		Scheduler.QueueResponse(10, Bytes(Big, 'x'));
		Scheduler.QueueResponse(11, Bytes(Big, 'x'));
		Scheduler.QueueResponse(12, Bytes(Big, 'x'));
		FOutgoingChunk Last;
		FOutgoingChunk Chunk;
		Scheduler.AddBudget(1e9, 1.0);
		while (Scheduler.PopChunk(0.0, Chunk))
		{
			Last = Chunk;
		}
		TestEqual(TEXT("past the byte cap the reply is replaced"), Last.Number, 12u);
		TestTrue(TEXT("with a short busy error"), Last.Count == 1 && Last.Data.Num() < 1024);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
