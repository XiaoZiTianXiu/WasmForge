// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewSpec.h"

#include "Algo/Count.h"
#include "Algo/Find.h"
#include "Containers/ArrayView.h"
#include "Dom/JsonObject.h"
#include "Expression/LiveDebugExpressionLexer.h"
#include "LiveDebugValue.h"
#include "LiveDebugViewJson.h"
#include "LiveDebugViewResult.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Class.h"

namespace UE::LiveDebugView
{

namespace Private
{

struct FViewTypeInfo
{
	EViewType Type;
	const TCHAR* Name;
};

constexpr FViewTypeInfo ViewTypes[] = {
	{ EViewType::Table, TEXT("table") },
	{ EViewType::Label, TEXT("label") },
	{ EViewType::Line, TEXT("line") },
	{ EViewType::Arrow, TEXT("arrow") },
	{ EViewType::Sphere, TEXT("sphere") },
	{ EViewType::Cone, TEXT("cone") },
	{ EViewType::Rings, TEXT("rings") },
	{ EViewType::Measure, TEXT("measure") },
	{ EViewType::Point, TEXT("point") },
	{ EViewType::Capsule, TEXT("capsule") },
	{ EViewType::Box, TEXT("box") }
};

const TCHAR* const ShapeParamNames[] = {
	TEXT("from"), TEXT("to"), TEXT("center"), TEXT("radius"), TEXT("origin"), TEXT("direction"),
	TEXT("length"), TEXT("half_angle"), TEXT("color"), TEXT("size"), TEXT("offset_z"), TEXT("half_height"), TEXT("rotation"), TEXT("extent")
};

struct FAnchorInfo
{
	EScreenAnchor Anchor;
	const TCHAR* Name;
};

constexpr FAnchorInfo Anchors[] = {
	{ EScreenAnchor::TopLeft, TEXT("TopLeft") },
	{ EScreenAnchor::TopRight, TEXT("TopRight") },
	{ EScreenAnchor::BottomLeft, TEXT("BottomLeft") },
	{ EScreenAnchor::BottomRight, TEXT("BottomRight") }
};

struct FRuleOperatorInfo
{
	ERuleOperator Operator;
	const TCHAR* Name;
};

constexpr FRuleOperatorInfo RuleOperators[] = {
	{ ERuleOperator::Less, TEXT("lt") },
	{ ERuleOperator::LessEqual, TEXT("le") },
	{ ERuleOperator::Greater, TEXT("gt") },
	{ ERuleOperator::GreaterEqual, TEXT("ge") },
	{ ERuleOperator::Equal, TEXT("eq") },
	{ ERuleOperator::NotEqual, TEXT("ne") }
};

// ---------------------------------------------------------------------------------------------------------------------
// Schema: the fields each kind of object accepts. Unknown fields and wrong value types are errors, so typos don't silently
// fall back to defaults.

enum class EFieldType : uint8
{
	String,
	Number,
	Bool,
	Object,
	Array,
	/** An expression: a string, or a number or bool literal. */
	Expression,
	/** "near": an expression string or a {location, radius_m} object. */
	ExpressionOrObject,
	/** Tracker "table": false, or an object. */
	BoolOrObject
};

struct FFieldSchema
{
	const TCHAR* Name;
	EFieldType Type;
};

constexpr FFieldSchema SelectFields[] = {
	{ TEXT("class"), EFieldType::String },
	{ TEXT("name"), EFieldType::String },
	{ TEXT("near"), EFieldType::ExpressionOrObject },
	{ TEXT("where"), EFieldType::Expression },
	{ TEXT("viewer"), EFieldType::Bool },
	{ TEXT("max"), EFieldType::Number }
};

constexpr FFieldSchema NearFields[] = {
	{ TEXT("location"), EFieldType::Expression },
	{ TEXT("radius_m"), EFieldType::Number }
};

constexpr FFieldSchema DatasetFields[] = {
	{ TEXT("select"), EFieldType::Object },
	{ TEXT("let"), EFieldType::Object },
	{ TEXT("columns"), EFieldType::Array },
	{ TEXT("sort"), EFieldType::String },
	{ TEXT("descending"), EFieldType::Bool },
	{ TEXT("limit"), EFieldType::Number },
	{ TEXT("rate_hz"), EFieldType::Number }
};

constexpr FFieldSchema ViewSpecRootFields[] = {
	{ TEXT("id"), EFieldType::String },
	{ TEXT("dataset"), EFieldType::Object },
	{ TEXT("views"), EFieldType::Array }
};

constexpr FFieldSchema ColumnFields[] = {
	{ TEXT("name"), EFieldType::String },
	{ TEXT("expr"), EFieldType::Expression },
	{ TEXT("format"), EFieldType::String }
};

constexpr FFieldSchema ViewFields[] = {
	{ TEXT("type"), EFieldType::String },
	{ TEXT("title"), EFieldType::String },
	{ TEXT("anchor"), EFieldType::String },
	{ TEXT("thickness"), EFieldType::Number },
	{ TEXT("text"), EFieldType::String },
	{ TEXT("radii_m"), EFieldType::Array },
	{ TEXT("rules"), EFieldType::Array }
};

constexpr FFieldSchema RuleFields[] = {
	{ TEXT("column"), EFieldType::String },
	{ TEXT("color"), EFieldType::String },
	{ TEXT("lt"), EFieldType::Expression },
	{ TEXT("le"), EFieldType::Expression },
	{ TEXT("gt"), EFieldType::Expression },
	{ TEXT("ge"), EFieldType::Expression },
	{ TEXT("eq"), EFieldType::Expression },
	{ TEXT("ne"), EFieldType::Expression }
};

constexpr FFieldSchema TrackerFields[] = {
	{ TEXT("id"), EFieldType::String },
	{ TEXT("select"), EFieldType::Object },
	{ TEXT("let"), EFieldType::Object },
	{ TEXT("metrics"), EFieldType::Array },
	{ TEXT("computed"), EFieldType::Array },
	{ TEXT("window_s"), EFieldType::Number },
	{ TEXT("rate_hz"), EFieldType::Number },
	{ TEXT("max_rows"), EFieldType::Number },
	{ TEXT("table"), EFieldType::BoolOrObject }
};

/** Most values a history metric may keep per row. */
constexpr int32 MaxHistoryLength = 50;

/** Each sample is 16 bytes; these keep one tracker to tens of MB on a server. */
constexpr int32 MaxSamplesPerRow = 6000;
constexpr int32 MaxTrackedSamples = 4000000;

/** Samples one history entry is charged as: its time plus a display string of up to MaxDisplayStringLength characters. */
constexpr double SamplesPerHistoryEntry = (sizeof(double) + sizeof(FString) + (MaxDisplayStringLength + 4) * sizeof(TCHAR)) / 16.0;

/** Per-spec limits that keep one request's per-frame work and memory bounded. */
constexpr int32 MaxColumnsPerDataset = 64;
constexpr int32 MaxViewsPerSpec = 64;
constexpr int32 MaxRulesPerTable = 64;
constexpr int32 MaxRingsPerView = 64;
constexpr int32 MaxComputedPerTracker = 64;
constexpr int32 MaxMetricsPerTracker = 64;
constexpr int32 MaxShownStats = 64;

/** Ring radii past this are off any map, and their centimetres no longer fit a float. */
constexpr double MaxRingRadiusMeters = 100000.0;
constexpr int32 MaxIdLength = 128;

/** Past this many errors, "did you mean" suggestions are skipped; each one scans every candidate name. */
constexpr int32 MaxErrorsWithSuggestions = 10;

constexpr FFieldSchema MetricFields[] = {
	{ TEXT("name"), EFieldType::String },
	{ TEXT("count"), EFieldType::String },
	{ TEXT("expr"), EFieldType::Expression },
	{ TEXT("sample"), EFieldType::Expression },
	{ TEXT("history"), EFieldType::Expression },
	{ TEXT("keep"), EFieldType::Number },
	{ TEXT("format"), EFieldType::String }
};

constexpr FFieldSchema ComputedFields[] = {
	{ TEXT("name"), EFieldType::String },
	{ TEXT("expr"), EFieldType::Expression },
	{ TEXT("format"), EFieldType::String }
};

constexpr FFieldSchema TrackerTableFields[] = {
	{ TEXT("title"), EFieldType::String },
	{ TEXT("anchor"), EFieldType::String },
	{ TEXT("show"), EFieldType::Array },
	{ TEXT("rules"), EFieldType::Array }
};

/** Case-insensitive edit distance where swapping two adjacent letters counts as one edit, the commonest typo. */
int32 EditDistance(const FString& Left, const FString& Right)
{
	const FString A = Left.ToLower();
	const FString B = Right.ToLower();
	const int32 Width = B.Len() + 1;
	TArray<int32> Distances;
	Distances.SetNumZeroed((A.Len() + 1) * Width);
	auto At = [&Distances, Width](int32 Row, int32 Column) -> int32& { return Distances[Row * Width + Column]; };

	for (int32 Row = 0; Row <= A.Len(); ++Row)
	{
		At(Row, 0) = Row;
	}
	for (int32 Column = 0; Column <= B.Len(); ++Column)
	{
		At(0, Column) = Column;
	}
	for (int32 Row = 1; Row <= A.Len(); ++Row)
	{
		for (int32 Column = 1; Column <= B.Len(); ++Column)
		{
			const int32 Cost = A[Row - 1] == B[Column - 1] ? 0 : 1;
			int32 Best = FMath::Min3(At(Row - 1, Column) + 1, At(Row, Column - 1) + 1, At(Row - 1, Column - 1) + Cost);
			if (Row > 1 && Column > 1 && A[Row - 1] == B[Column - 2] && A[Row - 2] == B[Column - 1])
			{
				Best = FMath::Min(Best, At(Row - 2, Column - 2) + 1);
			}
			At(Row, Column) = Best;
		}
	}
	return At(A.Len(), B.Len());
}

/** Out-of-range numbers clamp; reading straight into an int32 would ignore them and keep the default. */
void GetClampedIntField(const FJsonObject& Object, const TCHAR* Field, int32 Min, int32 Max, int32& InOutValue)
{
	double Value = InOutValue;
	Object.TryGetNumberField(Field, Value);
	InOutValue = int32(FMath::RoundHalfFromZero(FMath::Clamp(Value, double(Min), double(Max))));
}

/** Numeric text with at least one digit; FCString::IsNumeric alone accepts "-" and ".". */
bool IsNumberText(const FString& Text)
{
	return FCString::IsNumeric(*Text) && Algo::FindByPredicate(Text, [](TCHAR Character) { return FChar::IsDigit(Character); }) != nullptr;
}

/** The closest candidate within a few edits. */
FString FindClosest(const FString& Name, TConstArrayView<FString> Candidates)
{
	// Edit distance allocates Name.Len() x Candidate.Len(); names past this aren't typos worth suggesting for.
	constexpr int32 MaxSuggestLength = 64;
	FString Best;
	if (Name.Len() > MaxSuggestLength)
	{
		return Best;
	}
	int32 BestDistance = FMath::Max(2, Name.Len() / 3) + 1;
	for (const FString& Candidate : Candidates)
	{
		if (Candidate.Len() > MaxSuggestLength)
		{
			continue;
		}
		const int32 Distance = EditDistance(Name, Candidate);
		if (Distance < BestDistance)
		{
			Best = Candidate;
			BestDistance = Distance;
		}
	}
	return Best;
}

/** @param ErrorCount errors reported so far; suggestions stop once a request is clearly malformed. */
FString DidYouMean(const FString& Name, TConstArrayView<FString> Candidates, int32 ErrorCount)
{
	if (ErrorCount >= MaxErrorsWithSuggestions)
	{
		return FString::Printf(TEXT("no suggestions after %d errors"), MaxErrorsWithSuggestions);
	}
	const FString Closest = FindClosest(Name, Candidates);
	return Closest.IsEmpty()
		? FString::Printf(TEXT("expected one of: %s"), *FString::Join(Candidates, TEXT(", ")))
		: FString::Printf(TEXT("did you mean \"%s\"?"), *Closest);
}

const TCHAR* JsonTypeName(EJson Type)
{
	switch (Type)
	{
	case EJson::String: return TEXT("a string");
	case EJson::Number: return TEXT("a number");
	case EJson::Boolean: return TEXT("a bool");
	case EJson::Array: return TEXT("an array");
	case EJson::Object: return TEXT("an object");
	case EJson::Null: return TEXT("null");
	default: return TEXT("nothing");
	}
}

bool MatchesFieldType(EFieldType Expected, EJson Actual, const TCHAR*& OutExpectedName)
{
	switch (Expected)
	{
	case EFieldType::String:
		OutExpectedName = TEXT("a string");
		return Actual == EJson::String;
	case EFieldType::Number:
		OutExpectedName = TEXT("a number");
		return Actual == EJson::Number;
	case EFieldType::Bool:
		OutExpectedName = TEXT("true or false");
		return Actual == EJson::Boolean;
	case EFieldType::Object:
		OutExpectedName = TEXT("an object");
		return Actual == EJson::Object;
	case EFieldType::Array:
		OutExpectedName = TEXT("an array");
		return Actual == EJson::Array;
	case EFieldType::Expression:
		OutExpectedName = TEXT("an expression string");
		return Actual == EJson::String || Actual == EJson::Number || Actual == EJson::Boolean;
	case EFieldType::ExpressionOrObject:
		OutExpectedName = TEXT("an expression string or an object");
		return Actual == EJson::String || Actual == EJson::Object;
	case EFieldType::BoolOrObject:
		OutExpectedName = TEXT("false or an object");
		return Actual == EJson::Boolean || Actual == EJson::Object;
	default:
		OutExpectedName = TEXT("?");
		return false;
	}
}

/** Reports unknown fields (with a "did you mean") and wrong JSON types. ExtraFields are left to their owner. */
void CheckFields(const FJsonObject& Object, const FString& Path, TConstArrayView<FFieldSchema> Schema, TArray<FString>& OutErrors, TConstArrayView<const TCHAR*> ExtraFields = {})
{
	TArray<FString> KnownNames;
	for (const FFieldSchema& Field : Schema)
	{
		KnownNames.Add(Field.Name);
	}
	for (const TCHAR* Extra : ExtraFields)
	{
		KnownNames.Add(Extra);
	}

	for (const auto& Pair : Object.Values)
	{
		const FString Key(Pair.Key);
		const FFieldSchema* Field = Schema.FindByPredicate([&Key](const FFieldSchema& Candidate) { return Key.Equals(Candidate.Name, ESearchCase::CaseSensitive); });
		if (Field == nullptr)
		{
			const bool bExtra = ExtraFields.ContainsByPredicate([&Key](const TCHAR* Extra) { return Key.Equals(Extra, ESearchCase::CaseSensitive); });
			if (!bExtra)
			{
				OutErrors.Add(FString::Printf(TEXT("%s.%s: unknown field; %s"), *Path, *Key, *DidYouMean(Key, KnownNames, OutErrors.Num())));
			}
			continue;
		}

		const EJson Actual = Pair.Value.IsValid() ? Pair.Value->Type : EJson::None;
		const TCHAR* ExpectedName = nullptr;
		if (!MatchesFieldType(Field->Type, Actual, ExpectedName))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.%s: expected %s, got %s"), *Path, *Key, ExpectedName, JsonTypeName(Actual)));
		}
	}
}

TSharedPtr<FJsonObject> ParseJsonObject(const FString& Json, TArray<FString>& OutErrors)
{
	if (HasUnsafeJsonNesting(Json))
	{
		OutErrors.Add(FString::Printf(TEXT("Invalid JSON: brackets don't match or nest deeper than %d"), MaxJsonDepth));
		return nullptr;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutErrors.Add(FString::Printf(TEXT("Invalid JSON: %s"), *Reader->GetErrorMessage()));
		return nullptr;
	}
	return Root;
}

/** Expressions may be given as JSON strings, numbers or booleans; numbers and booleans become literals. */
bool GetExpressionSource(const FJsonValue& Value, FString& OutSource)
{
	switch (Value.Type)
	{
	case EJson::String:
		OutSource = Value.AsString();
		return true;
	case EJson::Number:
		OutSource = FString::Printf(TEXT("%.17g"), Value.AsNumber());
		return true;
	case EJson::Boolean:
		OutSource = Value.AsBool() ? TEXT("true") : TEXT("false");
		return true;
	default:
		return false;
	}
}

/** Compiles an optional expression field. Wrong types are reported by CheckFields, so they're skipped here. */
void CompileField(const FJsonObject& Object, const TCHAR* Field, const FString& Path, const FExpressionScope* Scope, FExpression& OutExpression, TArray<FString>& OutErrors)
{
	const TSharedPtr<FJsonValue> Value = Object.TryGetField(Field);
	FString Source;
	if (!Value.IsValid() || !GetExpressionSource(*Value, Source))
	{
		return;
	}

	FString Error;
	if (!OutExpression.Compile(Source, Scope, Error))
	{
		OutErrors.Add(FString::Printf(TEXT("%s.%s: %s"), *Path, Field, *Error));
	}
}

/** Reads an optional "anchor" field into OutAnchor (left at the caller's default when absent). */
void ParseAnchor(const FJsonObject& Object, const FString& Path, EScreenAnchor& OutAnchor, TArray<FString>& OutErrors)
{
	FString Name;
	if (!Object.TryGetStringField(TEXT("anchor"), Name))
	{
		return;
	}
	const FAnchorInfo* Info = Algo::FindByPredicate(Anchors, [&Name](const FAnchorInfo& Candidate) { return Name.Equals(Candidate.Name, ESearchCase::IgnoreCase); });
	if (Info == nullptr)
	{
		TArray<FString> Names;
		for (const FAnchorInfo& Candidate : Anchors)
		{
			Names.Add(Candidate.Name);
		}
		OutErrors.Add(FString::Printf(TEXT("%s.anchor: unknown anchor '%s'; %s"), *Path, *Name, *DidYouMean(Name, Names, OutErrors.Num())));
		return;
	}
	OutAnchor = Info->Anchor;
}

void ParseNear(const FJsonValue& Value, const FString& Path, const FExpressionScope* Scope, FNearSpec& OutNear, TArray<FString>& OutErrors)
{
	FString Error;
	if (Value.Type == EJson::String)
	{
		if (!OutNear.Location.Compile(Value.AsString(), Scope, Error))
		{
			OutErrors.Add(FString::Printf(TEXT("%s: %s"), *Path, *Error));
		}
		return;
	}

	const TSharedPtr<FJsonObject>* NearObject = nullptr;
	if (!Value.TryGetObject(NearObject))
	{
		return;
	}
	CheckFields(**NearObject, Path, NearFields, OutErrors);
	if ((*NearObject)->HasField(TEXT("location")))
	{
		CompileField(**NearObject, TEXT("location"), Path, Scope, OutNear.Location, OutErrors);
	}
	else
	{
		OutNear.Location.Compile(TEXT("$Viewer"), nullptr, Error);
	}
	(*NearObject)->TryGetNumberField(TEXT("radius_m"), OutNear.RadiusMeters);
	if (OutNear.RadiusMeters < 0.0)
	{
		OutErrors.Add(FString::Printf(TEXT("%s.radius_m: must be 0 (no limit) or more"), *Path));
		OutNear.RadiusMeters = 0.0;
	}
}

void ParseSelect(const FJsonObject& Object, const FString& Path, const FExpressionScope* Scope, FSelectSpec& OutSelect, TArray<FString>& OutErrors)
{
	// The old flat form put radius_m next to near; it now lives inside the near object.
	static const TCHAR* const MovedFields[] = { TEXT("radius_m") };
	CheckFields(Object, Path, SelectFields, OutErrors, MovedFields);
	if (Object.HasField(TEXT("radius_m")))
	{
		FString NearSource = TEXT("$Viewer");
		Object.TryGetStringField(TEXT("near"), NearSource);
		double Radius = 50.0;
		Object.TryGetNumberField(TEXT("radius_m"), Radius);
		OutErrors.Add(FString::Printf(TEXT("%s.radius_m: moved into near; write \"near\": {\"location\": \"%s\", \"radius_m\": %g}"), *Path, *NearSource.ReplaceCharWithEscapedChar(), Radius));
	}

	Object.TryGetStringField(TEXT("class"), OutSelect.ClassName);
	Object.TryGetStringField(TEXT("name"), OutSelect.NameContains);
	Object.TryGetBoolField(TEXT("viewer"), OutSelect.bViewerOnly);
	GetClampedIntField(Object, TEXT("max"), 1, 2000, OutSelect.Max);

	if (const TSharedPtr<FJsonValue> Near = Object.TryGetField(TEXT("near")))
	{
		ParseNear(*Near, Path + TEXT(".near"), Scope, OutSelect.Near, OutErrors);
	}
	CompileField(Object, TEXT("where"), Path, Scope, OutSelect.Where, OutErrors);

	if (OutSelect.bViewerOnly)
	{
		return;
	}
	if (OutSelect.ClassName.IsEmpty())
	{
		OutErrors.Add(FString::Printf(TEXT("%s.class: required (or set \"viewer\": true)"), *Path));
		return;
	}

	FString ClassError;
	OutSelect.CachedClass = FindClassByName(OutSelect.ClassName, &ClassError);
	if (!OutSelect.CachedClass.IsValid())
	{
		OutErrors.Add(!ClassError.IsEmpty()
			? FString::Printf(TEXT("%s.class: %s"), *Path, *ClassError)
			: FString::Printf(TEXT("%s.class: no loaded class named '%s'"), *Path, *OutSelect.ClassName));
	}
}

/** Lets compile in order, each seeing the ones before it; naming a later let is an error, not a property read. */
void ParseLets(const FJsonObject& Object, const FString& Path, FExpressionScope& OutLets, TArray<FString>& OutErrors)
{
	const TSharedPtr<FJsonObject>* LetObject = nullptr;
	if (!Object.TryGetObjectField(TEXT("let"), LetObject))
	{
		return;
	}

	TArray<FString> Names;
	for (const auto& Let : (*LetObject)->Values)
	{
		Names.Add(FString(Let.Key));
	}

	int32 LetIndex = 0;
	for (const auto& Let : (*LetObject)->Values)
	{
		const FString Name(Let.Key);
		const TConstArrayView<FString> LaterNames = MakeArrayView(Names).RightChop(++LetIndex);
		FString Source;
		FString Error;
		FExpression Expression;
		if (!Let.Value.IsValid() || !GetExpressionSource(*Let.Value, Source))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.let.%s: expected an expression string"), *Path, *Name));
			continue;
		}
		if (!Expression.Compile(Source, FCompileScope{ &OutLets, LaterNames }, Error))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.let.%s: %s"), *Path, *Name, *Error));
			continue;
		}
		OutLets.Add(Name, MoveTemp(Expression));
	}
}

/** The selection and lets shared by datasets and trackers. */
void ParseSelectAndLets(const FJsonObject& Object, const FString& Path, FSelectSpec& OutSelect, FExpressionScope& OutLets, TArray<FString>& OutErrors)
{
	ParseLets(Object, Path, OutLets, OutErrors);

	const TSharedPtr<FJsonObject>* SelectObject = nullptr;
	if (Object.TryGetObjectField(TEXT("select"), SelectObject))
	{
		ParseSelect(**SelectObject, Path + TEXT(".select"), &OutLets, OutSelect, OutErrors);
	}
	else if (!Object.HasField(TEXT("select")))
	{
		OutErrors.Add(FString::Printf(TEXT("%s.select: required, e.g. {\"class\": \"Pawn\", \"near\": {\"location\": \"$Viewer\", \"radius_m\": 100}}"), *Path));
	}
}

/** ExtraFields: fields of the enclosing object when the dataset sits at the top level of a view spec. */
bool ParseDatasetObject(const FJsonObject& Object, const FString& Path, FDatasetSpec& OutDataset, TArray<FString>& OutErrors, TConstArrayView<FFieldSchema> ExtraFields = {})
{
	const int32 InitialErrorCount = OutErrors.Num();

	TArray<FFieldSchema> Schema(DatasetFields, UE_ARRAY_COUNT(DatasetFields));
	Schema.Append(ExtraFields.GetData(), ExtraFields.Num());
	CheckFields(Object, Path, Schema, OutErrors);

	ParseSelectAndLets(Object, Path, OutDataset.Select, OutDataset.Lets, OutErrors);

	const TArray<TSharedPtr<FJsonValue>>* Columns = nullptr;
	if (Object.TryGetArrayField(TEXT("columns"), Columns))
	{
		if (Columns->Num() > MaxColumnsPerDataset)
		{
			OutErrors.Add(FString::Printf(TEXT("%s.columns: %d columns; the limit is %d"), *Path, Columns->Num(), MaxColumnsPerDataset));
			Columns = nullptr;
		}
		for (int32 ColumnIndex = 0; Columns != nullptr && ColumnIndex < Columns->Num(); ++ColumnIndex)
		{
			const FString ColumnPath = FString::Printf(TEXT("%s.columns[%d]"), *Path, ColumnIndex);
			const TSharedPtr<FJsonValue>& ColumnValue = (*Columns)[ColumnIndex];
			FColumnSpec Column;
			FString Source;

			if (ColumnValue->Type == EJson::String)
			{
				Source = ColumnValue->AsString();
				Column.Name = Source;
			}
			else if (const TSharedPtr<FJsonObject>* ColumnObject = nullptr; ColumnValue->TryGetObject(ColumnObject))
			{
				CheckFields(**ColumnObject, ColumnPath, ColumnFields, OutErrors);
				if (const TSharedPtr<FJsonValue> Expr = (*ColumnObject)->TryGetField(TEXT("expr")))
				{
					GetExpressionSource(*Expr, Source);
				}
				(*ColumnObject)->TryGetStringField(TEXT("format"), Column.Format);
				if (!(*ColumnObject)->TryGetStringField(TEXT("name"), Column.Name))
				{
					Column.Name = Source;
				}
			}
			else
			{
				OutErrors.Add(FString::Printf(TEXT("%s: expected an expression string or {\"name\", \"expr\"}, got %s"), *ColumnPath, JsonTypeName(ColumnValue->Type)));
				continue;
			}

			FString Error;
			if (Source.IsEmpty())
			{
				OutErrors.Add(FString::Printf(TEXT("%s: expected \"expr\""), *ColumnPath));
				continue;
			}
			// Row metadata such as _object uses "_" keys in the same JSON object as the columns.
			if (Column.Name.IsEmpty() || Column.Name.StartsWith(TEXT("_")))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.name: '%s' must be non-empty and not start with _ (reserved for row metadata)"), *ColumnPath, *Column.Name));
				continue;
			}
			if (OutDataset.Columns.ContainsByPredicate([&Column](const FColumnSpec& Existing) { return Existing.Name == Column.Name; }))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.name: '%s' is already a column; give each column its own name"), *ColumnPath, *Column.Name));
				continue;
			}
			if (!Column.Expression.Compile(Source, &OutDataset.Lets, Error))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.expr: %s"), *ColumnPath, *Error));
				continue;
			}
			OutDataset.Columns.Add(MoveTemp(Column));
		}
	}

	Object.TryGetStringField(TEXT("sort"), OutDataset.SortColumn);
	Object.TryGetBoolField(TEXT("descending"), OutDataset.bSortDescending);
	GetClampedIntField(Object, TEXT("limit"), 1, 500, OutDataset.Limit);
	Object.TryGetNumberField(TEXT("rate_hz"), OutDataset.RateHz);
	OutDataset.RateHz = FMath::Clamp(OutDataset.RateHz, 0.5, 60.0);

	if (!OutDataset.SortColumn.IsEmpty() && !OutDataset.Columns.ContainsByPredicate([&OutDataset](const FColumnSpec& Column) { return Column.Name == OutDataset.SortColumn; }))
	{
		TArray<FString> ColumnNames;
		for (const FColumnSpec& Column : OutDataset.Columns)
		{
			ColumnNames.Add(Column.Name);
		}
		OutErrors.Add(FString::Printf(TEXT("%s.sort: no column named '%s'; %s"), *Path, *OutDataset.SortColumn, *DidYouMean(OutDataset.SortColumn, ColumnNames, OutErrors.Num())));
	}

	return OutErrors.Num() == InitialErrorCount;
}

/** @param ValidColumns what "column" may name: dataset columns for views, stats for trackers. */
void ParseRules(const FJsonObject& Object, const FString& Path, TConstArrayView<FString> ValidColumns, const TCHAR* ColumnKind, TArray<FTableRuleSpec>& OutRules, TArray<FString>& OutErrors)
{
	const TArray<TSharedPtr<FJsonValue>>* Rules = nullptr;
	if (!Object.TryGetArrayField(TEXT("rules"), Rules))
	{
		return;
	}
	if (Rules->Num() > MaxRulesPerTable)
	{
		OutErrors.Add(FString::Printf(TEXT("%s.rules: %d rules; the limit is %d"), *Path, Rules->Num(), MaxRulesPerTable));
		return;
	}

	for (int32 RuleIndex = 0; RuleIndex < Rules->Num(); ++RuleIndex)
	{
		const FString RulePath = FString::Printf(TEXT("%s.rules[%d]"), *Path, RuleIndex);
		const TSharedPtr<FJsonObject>* RuleObject = nullptr;
		if (!(*Rules)[RuleIndex]->TryGetObject(RuleObject))
		{
			OutErrors.Add(FString::Printf(TEXT("%s: expected an object like {\"column\": \"Health\", \"lt\": 30, \"color\": \"Red\"}"), *RulePath));
			continue;
		}
		CheckFields(**RuleObject, RulePath, RuleFields, OutErrors);

		FTableRuleSpec Rule;
		(*RuleObject)->TryGetStringField(TEXT("column"), Rule.Column);
		FString ColorName;
		if ((*RuleObject)->TryGetStringField(TEXT("color"), ColorName) && !ParseColor(ColorName, Rule.Color))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.color: unknown color '%s'"), *RulePath, *ColorName));
		}

		int32 OperatorCount = 0;
		for (const FRuleOperatorInfo& Info : RuleOperators)
		{
			const TSharedPtr<FJsonValue> Operand = (*RuleObject)->TryGetField(Info.Name);
			if (!Operand.IsValid())
			{
				continue;
			}
			++OperatorCount;
			Rule.Operator = Info.Operator;
			Rule.Operand = Operand->Type == EJson::Number ? FValue::MakeNumber(Operand->AsNumber())
				: Operand->Type == EJson::Boolean ? FValue::MakeBool(Operand->AsBool())
				: FValue::MakeString(Operand->AsString());

			// Ordering only compares numbers, so a string operand must be numeric text like "30".
			const bool bOrdering = Info.Operator != ERuleOperator::Equal && Info.Operator != ERuleOperator::NotEqual;
			if (bOrdering && Operand->Type != EJson::Number)
			{
				const FString OperandText = Operand->Type == EJson::String ? Operand->AsString().TrimStartAndEnd() : FString();
				if (!IsNumberText(OperandText))
				{
					OutErrors.Add(FString::Printf(TEXT("%s.%s: expected a number, got %s"), *RulePath, Info.Name, JsonTypeName(Operand->Type)));
					continue;
				}
				Rule.Operand = FValue::MakeNumber(FCString::Atod(*OperandText));
			}
		}

		if (Rule.Column.IsEmpty() || OperatorCount != 1)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: needs \"column\" and exactly one of lt/le/gt/ge/eq/ne"), *RulePath));
			continue;
		}
		if (!ValidColumns.Contains(Rule.Column))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.column: no %s named '%s'; %s"), *RulePath, ColumnKind, *Rule.Column, *DidYouMean(Rule.Column, ValidColumns, OutErrors.Num())));
			continue;
		}
		OutRules.Add(MoveTemp(Rule));
	}
}

void ParseView(const FJsonObject& Object, const FString& Path, const FCompileScope& Scope, FViewSpec& OutView, TArray<FString>& OutErrors)
{
	TArray<const TCHAR*> ParamFields(ShapeParamNames, UE_ARRAY_COUNT(ShapeParamNames));
	CheckFields(Object, Path, ViewFields, OutErrors, ParamFields);

	FString TypeName;
	Object.TryGetStringField(TEXT("type"), TypeName);
	const FViewTypeInfo* TypeInfo = Algo::FindByPredicate(ViewTypes, [&TypeName](const FViewTypeInfo& Info) { return TypeName.Equals(Info.Name, ESearchCase::IgnoreCase); });
	if (TypeInfo == nullptr)
	{
		OutErrors.Add(FString::Printf(TEXT("%s.type: '%s' is not a view type. Available: table label line arrow sphere cone rings measure point capsule box"), *Path, *TypeName));
		return;
	}
	OutView.Type = TypeInfo->Type;

	Object.TryGetStringField(TEXT("title"), OutView.Title);
	Object.TryGetNumberField(TEXT("thickness"), OutView.Thickness);
	OutView.Thickness = FMath::Clamp(OutView.Thickness, 0.0f, 20.0f);
	ParseAnchor(Object, Path, OutView.Anchor, OutErrors);

	// Shape params are expressions; their types are checked here rather than by CheckFields.
	for (const TCHAR* ParamName : ShapeParamNames)
	{
		const TSharedPtr<FJsonValue> ParamValue = Object.TryGetField(ParamName);
		if (!ParamValue.IsValid())
		{
			continue;
		}
		FString Source;
		if (!GetExpressionSource(*ParamValue, Source))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.%s: expected an expression string, got %s"), *Path, ParamName, JsonTypeName(ParamValue->Type)));
			continue;
		}

		// A bare color name like "Cyan" would otherwise parse as a property path on the row.
		FColor UnusedColor;
		if (FCString::Strcmp(ParamName, TEXT("color")) == 0 && ParseColor(Source, UnusedColor))
		{
			Source = FString::Printf(TEXT("\"%s\""), *Source.TrimStartAndEnd());
		}

		FExpression Expression;
		FString Error;
		if (!Expression.Compile(Source, Scope, Error))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.%s: %s"), *Path, ParamName, *Error));
			continue;
		}
		OutView.Params.Add(ParamName, MoveTemp(Expression));
	}

	FString Text;
	if (Object.TryGetStringField(TEXT("text"), Text))
	{
		FString Error;
		if (!OutView.Text.Compile(Text, Scope, Error))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.text: %s"), *Path, *Error));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Radii = nullptr;
	if (Object.TryGetArrayField(TEXT("radii_m"), Radii) && Radii->Num() > MaxRingsPerView)
	{
		OutErrors.Add(FString::Printf(TEXT("%s.radii_m: %d radii; the limit is %d"), *Path, Radii->Num(), MaxRingsPerView));
	}
	else if (Radii != nullptr)
	{
		for (int32 RadiusIndex = 0; RadiusIndex < Radii->Num(); ++RadiusIndex)
		{
			const TSharedPtr<FJsonValue>& Radius = (*Radii)[RadiusIndex];
			if (Radius->Type != EJson::Number || Radius->AsNumber() <= 0.0 || Radius->AsNumber() > MaxRingRadiusMeters)
			{
				OutErrors.Add(FString::Printf(TEXT("%s.radii_m[%d]: expected a number of metres above 0 and at most %.0f"), *Path, RadiusIndex, MaxRingRadiusMeters));
				continue;
			}
			OutView.RadiiMeters.Add(Radius->AsNumber());
		}
	}

	ParseRules(Object, Path, Scope.Columns, TEXT("column"), OutView.Rules, OutErrors);

	auto Default = [&OutView, &Scope](const TCHAR* ParamName, const TCHAR* Source)
	{
		if (!OutView.Params.Contains(ParamName))
		{
			FExpression Expression;
			FString Error;
			if (Expression.Compile(Source, Scope, Error))
			{
				OutView.Params.Add(ParamName, MoveTemp(Expression));
			}
		}
	};

	auto Require = [&OutView, &OutErrors, &Path](const TCHAR* ParamName)
	{
		if (!OutView.Params.Contains(ParamName))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.%s: required for %s views"), *Path, ParamName, GetViewTypeName(OutView.Type)));
		}
	};

	switch (OutView.Type)
	{
	case EViewType::Label:
		Default(TEXT("center"), TEXT("$Location"));
		Default(TEXT("offset_z"), TEXT("120"));
		if (OutView.Text.IsEmpty())
		{
			OutErrors.Add(FString::Printf(TEXT("%s.text: required for label views, e.g. \"{Health} hp\""), *Path));
		}
		break;
	case EViewType::Line:
	case EViewType::Arrow:
	case EViewType::Measure:
		Default(TEXT("from"), TEXT("$Location"));
		Require(TEXT("to"));
		break;
	case EViewType::Sphere:
		Default(TEXT("center"), TEXT("$Location"));
		Default(TEXT("radius"), TEXT("50"));
		break;
	case EViewType::Cone:
		Default(TEXT("origin"), TEXT("$Location"));
		Default(TEXT("direction"), TEXT("$Forward"));
		Default(TEXT("length"), TEXT("1000"));
		Default(TEXT("half_angle"), TEXT("45"));
		break;
	case EViewType::Rings:
		Default(TEXT("center"), TEXT("$Location"));
		if (OutView.RadiiMeters.IsEmpty() && !Object.HasField(TEXT("radii_m")))
		{
			OutErrors.Add(FString::Printf(TEXT("%s.radii_m: required for rings views, e.g. [10, 50, 100]"), *Path));
		}
		break;
	case EViewType::Point:
		Default(TEXT("center"), TEXT("$Location"));
		Default(TEXT("size"), TEXT("12"));
		break;
	case EViewType::Capsule:
		// Defaults to the row's own collision capsule.
		Default(TEXT("center"), TEXT("Components[CapsuleComponent].$Location"));
		Default(TEXT("radius"), TEXT("Components[CapsuleComponent].GetScaledCapsuleRadius()"));
		Default(TEXT("half_height"), TEXT("Components[CapsuleComponent].GetScaledCapsuleHalfHeight()"));
		Default(TEXT("rotation"), TEXT("Components[CapsuleComponent].$Rotation"));
		break;
	case EViewType::Box:
		// Defaults to the row's own oriented bounds.
		Default(TEXT("center"), TEXT("$BoundsCenter"));
		Default(TEXT("extent"), TEXT("$BoundsExtent"));
		Default(TEXT("rotation"), TEXT("$Rotation"));
		break;
	default:
		break;
	}
}

/** Whether the spec's result depends on who is looking: anything the view evaluates reaching $Viewer. */
bool DoesViewUseViewer(const FDebugViewSpec& Spec)
{
	const FSelectSpec& Select = Spec.Dataset.Select;
	if (Select.bViewerOnly || Select.Near.Location.IsValid() || Select.Where.UsesViewer())
	{
		return true;
	}
	for (const FColumnSpec& Column : Spec.Dataset.Columns)
	{
		if (Column.Expression.UsesViewer())
		{
			return true;
		}
	}
	for (const FViewSpec& View : Spec.Views)
	{
		if (View.Text.UsesViewer())
		{
			return true;
		}
		for (const TPair<FString, FExpression>& Param : View.Params)
		{
			if (Param.Value.UsesViewer())
			{
				return true;
			}
		}
	}
	return false;
}

bool DoesTrackerUseViewer(const FTrackerSpec& Spec)
{
	const FSelectSpec& Select = Spec.Select;
	if (Select.bViewerOnly || Select.Near.Location.IsValid() || Select.Where.UsesViewer())
	{
		return true;
	}
	for (const FMetricSpec& Metric : Spec.Metrics)
	{
		if (Metric.Expression.UsesViewer())
		{
			return true;
		}
	}
	for (const FComputedSpec& Column : Spec.Computed)
	{
		if (Column.Expression.UsesViewer())
		{
			return true;
		}
	}
	return false;
}

bool IsIdentifier(const FString& Name)
{
	if (Name.IsEmpty() || FChar::IsDigit(Name[0]))
	{
		return false;
	}
	for (const TCHAR Char : Name)
	{
		if (!FChar::IsAlnum(Char) && Char != TEXT('_'))
		{
			return false;
		}
	}
	return true;
}

/** Metric and computed column names: identifiers that expressions can refer to, not literals, and not the "_" row metadata keys of get_stats. */
bool IsStatName(const FString& Name)
{
	return IsIdentifier(Name)
		&& !Name.StartsWith(TEXT("_"))
		&& !Name.Equals(TEXT("true"), ESearchCase::IgnoreCase)
		&& !Name.Equals(TEXT("false"), ESearchCase::IgnoreCase)
		&& !Name.Equals(TEXT("null"), ESearchCase::IgnoreCase);
}

/** Ids are echoed in every result and chunk, so they are kept short and printable. */
void CheckId(const FString& Id, const TCHAR* Path, TArray<FString>& OutErrors)
{
	bool bValidChars = true;
	for (const TCHAR Char : Id)
	{
		const bool bAsciiAlnum = Char < 128 && FChar::IsAlnum(Char);
		bValidChars &= bAsciiAlnum || Char == TEXT('_') || Char == TEXT('.') || Char == TEXT('-');
	}
	if (Id.Len() > MaxIdLength || !bValidChars)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: must be at most %d characters of letters, digits, _ . or -"), Path, MaxIdLength));
	}
}

} // namespace Private

bool ParseDatasetSpec(const FString& Json, FDatasetSpec& OutDataset, TArray<FString>& OutErrors)
{
	const TSharedPtr<FJsonObject> Root = Private::ParseJsonObject(Json, OutErrors);
	if (!Root.IsValid())
	{
		return false;
	}

	// A whole view spec can be queried too: its id and views are accepted and ignored.
	const TSharedPtr<FJsonObject>* DatasetObject = nullptr;
	if (Root->TryGetObjectField(TEXT("dataset"), DatasetObject))
	{
		const int32 InitialErrorCount = OutErrors.Num();
		Private::CheckFields(*Root, TEXT("spec"), Private::ViewSpecRootFields, OutErrors);
		Private::ParseDatasetObject(**DatasetObject, TEXT("dataset"), OutDataset, OutErrors);
		return OutErrors.Num() == InitialErrorCount;
	}
	static const Private::FFieldSchema IgnoredFields[] = { { TEXT("id"), Private::EFieldType::String }, { TEXT("views"), Private::EFieldType::Array } };
	return Private::ParseDatasetObject(*Root, TEXT("spec"), OutDataset, OutErrors, IgnoredFields);
}

bool ParseViewSpec(const FString& Json, FDebugViewSpec& OutSpec, TArray<FString>& OutErrors)
{
	const int32 InitialErrorCount = OutErrors.Num();

	const TSharedPtr<FJsonObject> Root = Private::ParseJsonObject(Json, OutErrors);
	if (!Root.IsValid())
	{
		return false;
	}

	if (!Root->TryGetStringField(TEXT("id"), OutSpec.Id) || OutSpec.Id.IsEmpty())
	{
		OutErrors.Add(TEXT("spec.id: required, e.g. \"bot_targets\""));
	}
	else
	{
		Private::CheckId(OutSpec.Id, TEXT("spec.id"), OutErrors);
	}

	const TSharedPtr<FJsonObject>* DatasetObject = nullptr;
	if (Root->TryGetObjectField(TEXT("dataset"), DatasetObject))
	{
		Private::CheckFields(*Root, TEXT("spec"), Private::ViewSpecRootFields, OutErrors);
		Private::ParseDatasetObject(**DatasetObject, TEXT("spec.dataset"), OutSpec.Dataset, OutErrors);
	}
	else
	{
		static const Private::FFieldSchema RootFields[] = { { TEXT("id"), Private::EFieldType::String }, { TEXT("views"), Private::EFieldType::Array } };
		Private::ParseDatasetObject(*Root, TEXT("spec"), OutSpec.Dataset, OutErrors, RootFields);
	}

	// Labels and shape params can refer to columns by name, including names that aren't valid identifiers. They read the
	// row's column values rather than evaluating the column expressions again.
	TArray<FString> ColumnNames;
	for (const FColumnSpec& Column : OutSpec.Dataset.Columns)
	{
		ColumnNames.Add(Column.Name);
		if (OutSpec.Dataset.Lets.Contains(Column.Name))
		{
			OutErrors.Add(FString::Printf(TEXT("spec.columns: column '%s' has the same name as a let; rename one so views know which you mean"), *Column.Name));
		}
	}
	const FCompileScope ViewScope{ &OutSpec.Dataset.Lets, {}, ColumnNames };

	const TArray<TSharedPtr<FJsonValue>>* Views = nullptr;
	if (!Root->TryGetArrayField(TEXT("views"), Views) || Views->IsEmpty())
	{
		OutErrors.Add(TEXT("spec.views: required, e.g. [{\"type\": \"table\"}]"));
	}
	else if (Views->Num() > Private::MaxViewsPerSpec)
	{
		OutErrors.Add(FString::Printf(TEXT("spec.views: %d views; the limit is %d"), Views->Num(), Private::MaxViewsPerSpec));
	}
	else
	{
		for (int32 ViewIndex = 0; ViewIndex < Views->Num(); ++ViewIndex)
		{
			const FString ViewPath = FString::Printf(TEXT("spec.views[%d]"), ViewIndex);
			const TSharedPtr<FJsonObject>* ViewObject = nullptr;
			if (!(*Views)[ViewIndex]->TryGetObject(ViewObject))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: expected an object"), *ViewPath));
				continue;
			}
			// Views that fail to parse are dropped so a bad "type" doesn't also report errors for a default table view.
			const int32 ErrorCount = OutErrors.Num();
			FViewSpec View;
			Private::ParseView(**ViewObject, ViewPath, ViewScope, View, OutErrors);
			if (OutErrors.Num() == ErrorCount)
			{
				OutSpec.Views.Add(MoveTemp(View));
			}
		}
	}

	OutSpec.bUsesViewer = Private::DoesViewUseViewer(OutSpec);

	const int32 TableCount = Algo::CountIf(OutSpec.Views, [](const FViewSpec& View) { return View.Type == EViewType::Table; });
	if (TableCount > MaxTablesPerResult)
	{
		OutErrors.Add(FString::Printf(TEXT("spec.views: %d table views; the limit is %d"), TableCount, MaxTablesPerResult));
	}
	const bool bHasTable = TableCount > 0;
	if (bHasTable && OutSpec.Dataset.Columns.IsEmpty())
	{
		OutErrors.Add(TEXT("spec.columns: table views need at least one column"));
	}

	return OutErrors.Num() == InitialErrorCount;
}

bool ParseTrackerSpec(const FString& Json, FTrackerSpec& OutSpec, TArray<FString>& OutErrors)
{
	const int32 InitialErrorCount = OutErrors.Num();

	const TSharedPtr<FJsonObject> Root = Private::ParseJsonObject(Json, OutErrors);
	if (!Root.IsValid())
	{
		return false;
	}
	Private::CheckFields(*Root, TEXT("tracker"), Private::TrackerFields, OutErrors);

	if (!Root->TryGetStringField(TEXT("id"), OutSpec.Id) || OutSpec.Id.IsEmpty())
	{
		OutErrors.Add(TEXT("tracker.id: required, e.g. \"robot_accuracy\""));
	}
	else
	{
		Private::CheckId(OutSpec.Id, TEXT("tracker.id"), OutErrors);
	}

	Private::ParseSelectAndLets(*Root, TEXT("tracker"), OutSpec.Select, OutSpec.Lets, OutErrors);

	Root->TryGetNumberField(TEXT("window_s"), OutSpec.WindowSeconds);
	Root->TryGetNumberField(TEXT("rate_hz"), OutSpec.RateHz);
	OutSpec.WindowSeconds = FMath::Clamp(OutSpec.WindowSeconds, 1.0, 600.0);
	OutSpec.RateHz = FMath::Clamp(OutSpec.RateHz, 1.0, 120.0);
	OutSpec.MaxRows = FMath::Clamp(2 * OutSpec.Select.Max, 200, 2000);
	if (double MaxRows = 0.0; Root->TryGetNumberField(TEXT("max_rows"), MaxRows))
	{
		if (MaxRows < OutSpec.Select.Max)
		{
			OutErrors.Add(FString::Printf(TEXT("tracker.max_rows: %g is below select.max (%d); selected rows are never evicted, so lower select.max too (its default is 200)"), MaxRows, OutSpec.Select.Max));
		}
		OutSpec.MaxRows = int32(FMath::RoundHalfFromZero(FMath::Clamp(MaxRows, 1.0, 2000.0)));
	}

	// Every row keeps every sample in the window, per metric.
	const double SamplesPerRow = OutSpec.WindowSeconds * OutSpec.RateHz;
	if (SamplesPerRow > Private::MaxSamplesPerRow)
	{
		OutErrors.Add(FString::Printf(TEXT("tracker: window_s x rate_hz is %.0f samples per row; the limit is %d (e.g. 30 Hz over 200 s). Lower rate_hz for long windows."),
			SamplesPerRow, Private::MaxSamplesPerRow));
	}

	TArray<FString> Names;
	const TArray<TSharedPtr<FJsonValue>>* Metrics = nullptr;
	if (!Root->TryGetArrayField(TEXT("metrics"), Metrics) || Metrics->IsEmpty())
	{
		OutErrors.Add(TEXT("tracker.metrics: required, e.g. [{\"name\": \"shots\", \"count\": \"change\", \"expr\": \"CurrentWeapon.GetLastFireTime()\"}]"));
	}
	else if (Metrics->Num() > Private::MaxMetricsPerTracker)
	{
		OutErrors.Add(FString::Printf(TEXT("tracker.metrics: %d metrics; the limit is %d"), Metrics->Num(), Private::MaxMetricsPerTracker));
	}
	else
	{
		for (int32 MetricIndex = 0; MetricIndex < Metrics->Num(); ++MetricIndex)
		{
			const FString MetricPath = FString::Printf(TEXT("tracker.metrics[%d]"), MetricIndex);
			const TSharedPtr<FJsonObject>* MetricObject = nullptr;
			if (!(*Metrics)[MetricIndex]->TryGetObject(MetricObject))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: expected an object"), *MetricPath));
				continue;
			}
			Private::CheckFields(**MetricObject, MetricPath, Private::MetricFields, OutErrors);

			FMetricSpec Metric;
			(*MetricObject)->TryGetStringField(TEXT("name"), Metric.Name);
			(*MetricObject)->TryGetStringField(TEXT("format"), Metric.Format);
			if (!Private::IsStatName(Metric.Name))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.name: '%s' must be an identifier (letters, digits, _) not starting with _ and not true/false/null, so computed columns can refer to it"), *MetricPath, *Metric.Name));
				continue;
			}
			if (Names.Contains(Metric.Name))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.name: '%s' is used twice"), *MetricPath, *Metric.Name));
				continue;
			}

			const int32 KindCount = int32((*MetricObject)->HasField(TEXT("count"))) + int32((*MetricObject)->HasField(TEXT("sample"))) + int32((*MetricObject)->HasField(TEXT("history")));
			if (KindCount > 1)
			{
				OutErrors.Add(FString::Printf(TEXT("%s: use one of \"count\", \"sample\" or \"history\", not several"), *MetricPath));
				continue;
			}

			FString Source;
			FString CountMode;
			if ((*MetricObject)->TryGetStringField(TEXT("count"), CountMode))
			{
				Metric.Kind = EMetricKind::Count;
				if (const TSharedPtr<FJsonValue> Expr = (*MetricObject)->TryGetField(TEXT("expr")))
				{
					Private::GetExpressionSource(*Expr, Source);
				}
				if (CountMode.Equals(TEXT("rising"), ESearchCase::IgnoreCase))
				{
					Metric.CountMode = ECountMode::Rising;
				}
				else if (CountMode.Equals(TEXT("falling"), ESearchCase::IgnoreCase))
				{
					Metric.CountMode = ECountMode::Falling;
				}
				else if (!CountMode.Equals(TEXT("change"), ESearchCase::IgnoreCase))
				{
					OutErrors.Add(FString::Printf(TEXT("%s.count: '%s' must be change, rising or falling"), *MetricPath, *CountMode));
					continue;
				}
			}
			else if (const TSharedPtr<FJsonValue> Sample = (*MetricObject)->TryGetField(TEXT("sample")))
			{
				Metric.Kind = EMetricKind::Sample;
				Private::GetExpressionSource(*Sample, Source);
			}
			else if (const TSharedPtr<FJsonValue> History = (*MetricObject)->TryGetField(TEXT("history")))
			{
				Metric.Kind = EMetricKind::History;
				Private::GetExpressionSource(*History, Source);
				double Keep = Metric.HistoryLength;
				(*MetricObject)->TryGetNumberField(TEXT("keep"), Keep);
				if (Keep < 1.0 || Keep > Private::MaxHistoryLength)
				{
					OutErrors.Add(FString::Printf(TEXT("%s.keep: %g must be between 1 and %d"), *MetricPath, Keep, Private::MaxHistoryLength));
					continue;
				}
				Metric.HistoryLength = FMath::RoundToInt32(Keep);
			}
			else
			{
				OutErrors.Add(FString::Printf(TEXT("%s: needs \"count\": \"change|rising|falling\" with \"expr\", \"sample\": \"<expr>\" or \"history\": \"<expr>\""), *MetricPath));
				continue;
			}
			if (Metric.Kind != EMetricKind::History && (*MetricObject)->HasField(TEXT("keep")))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.keep: only history metrics keep values"), *MetricPath));
				continue;
			}

			FString Error;
			if (Source.IsEmpty() || !Metric.Expression.Compile(Source, &OutSpec.Lets, Error))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: %s"), *MetricPath, Error.IsEmpty() ? TEXT("expected an expression") : *Error));
				continue;
			}

			// Every stat a metric exposes must be unique and must not be shadowed by a let, or one value silently replaces another.
			static const TCHAR* const CountSuffixes[] = { TEXT(""), TEXT("_total"), TEXT("_rate"), TEXT("_ago"), TEXT("_amount") };
			static const TCHAR* const SampleSuffixes[] = { TEXT(""), TEXT("_min"), TEXT("_mean"), TEXT("_max"), TEXT("_p95") };
			static const TCHAR* const HistorySuffixes[] = { TEXT(""), TEXT("_history"), TEXT("_changes"), TEXT("_ago") };
			TArrayView<const TCHAR* const> Suffixes = MakeArrayView(CountSuffixes);
			if (Metric.Kind == EMetricKind::Sample)
			{
				Suffixes = MakeArrayView(SampleSuffixes);
			}
			else if (Metric.Kind == EMetricKind::History)
			{
				Suffixes = MakeArrayView(HistorySuffixes);
			}
			TArray<FString> StatNames;
			for (const TCHAR* Suffix : Suffixes)
			{
				StatNames.Add(Metric.Name + Suffix);
			}
			const FString* LongName = StatNames.FindByPredicate([](const FString& StatName) { return StatName.Len() > Private::MaxIdentifierLength; });
			if (LongName != nullptr)
			{
				OutErrors.Add(FString::Printf(TEXT("%s.name: stat '%s' would be %d characters; the limit is %d"), *MetricPath, **LongName, LongName->Len(), Private::MaxIdentifierLength));
				continue;
			}
			const FString* Clash = StatNames.FindByPredicate([&Names, &OutSpec](const FString& StatName) { return Names.Contains(StatName) || OutSpec.Lets.Contains(StatName); });
			if (Clash != nullptr)
			{
				OutErrors.Add(FString::Printf(TEXT("%s.name: '%s' would create stat '%s', which is already a stat or a let"), *MetricPath, *Metric.Name, **Clash));
				continue;
			}

			Names.Append(StatNames);
			OutSpec.Metrics.Add(MoveTemp(Metric));
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* Computed = nullptr;
	if (Root->TryGetArrayField(TEXT("computed"), Computed) && Computed->Num() > Private::MaxComputedPerTracker)
	{
		OutErrors.Add(FString::Printf(TEXT("tracker.computed: %d columns; the limit is %d"), Computed->Num(), Private::MaxComputedPerTracker));
	}
	else if (Computed != nullptr)
	{
		for (int32 ComputedIndex = 0; ComputedIndex < Computed->Num(); ++ComputedIndex)
		{
			const FString ComputedPath = FString::Printf(TEXT("tracker.computed[%d]"), ComputedIndex);
			const TSharedPtr<FJsonObject>* ComputedObject = nullptr;
			if (!(*Computed)[ComputedIndex]->TryGetObject(ComputedObject))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: expected an object like {\"name\": \"misses\", \"expr\": \"shots - hits\"}"), *ComputedPath));
				continue;
			}
			Private::CheckFields(**ComputedObject, ComputedPath, Private::ComputedFields, OutErrors);

			FComputedSpec Column;
			FString Source;
			(*ComputedObject)->TryGetStringField(TEXT("name"), Column.Name);
			if (const TSharedPtr<FJsonValue> Expr = (*ComputedObject)->TryGetField(TEXT("expr")))
			{
				Private::GetExpressionSource(*Expr, Source);
			}
			(*ComputedObject)->TryGetStringField(TEXT("format"), Column.Format);
			if (!Private::IsStatName(Column.Name) || Column.Name.Len() > Private::MaxIdentifierLength || Names.Contains(Column.Name) || OutSpec.Lets.Contains(Column.Name))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.name: '%s' must be an identifier of at most %d characters (not starting with _, not true/false/null) that isn't already a stat or a let"), *ComputedPath, *Column.Name, Private::MaxIdentifierLength));
				continue;
			}

			FString Error;
			if (Source.IsEmpty() || !Column.Expression.Compile(Source, &OutSpec.Lets, Error))
			{
				OutErrors.Add(FString::Printf(TEXT("%s.expr: %s"), *ComputedPath, Error.IsEmpty() ? TEXT("expected an expression") : *Error));
				continue;
			}

			Names.Add(Column.Name);
			OutSpec.Computed.Add(MoveTemp(Column));
		}
	}

	const TSharedPtr<FJsonValue> TableValue = Root->TryGetField(TEXT("table"));
	if (TableValue.IsValid() && TableValue->Type == EJson::Boolean)
	{
		OutSpec.bShowTable = TableValue->AsBool();
	}
	else if (const TSharedPtr<FJsonObject>* TableObject = nullptr; TableValue.IsValid() && TableValue->TryGetObject(TableObject))
	{
		Private::CheckFields(**TableObject, TEXT("tracker.table"), Private::TrackerTableFields, OutErrors);
		(*TableObject)->TryGetStringField(TEXT("title"), OutSpec.Title);
		Private::ParseAnchor(**TableObject, TEXT("tracker.table"), OutSpec.Anchor, OutErrors);

		if ((*TableObject)->HasField(TEXT("show")) && !(*TableObject)->TryGetStringArrayField(TEXT("show"), OutSpec.ShowColumns))
		{
			OutErrors.Add(TEXT("tracker.table.show: expected an array of stat names (strings)"));
		}
		if (OutSpec.ShowColumns.Num() > Private::MaxShownStats)
		{
			OutErrors.Add(FString::Printf(TEXT("tracker.table.show: %d stats; the limit is %d"), OutSpec.ShowColumns.Num(), Private::MaxShownStats));
			OutSpec.ShowColumns.Reset();
		}
		for (int32 ShowIndex = 0; ShowIndex < OutSpec.ShowColumns.Num(); ++ShowIndex)
		{
			const FString& Show = OutSpec.ShowColumns[ShowIndex];
			if (!Names.Contains(Show))
			{
				OutErrors.Add(FString::Printf(TEXT("tracker.table.show[%d]: '%s' is not a stat of this tracker; %s"), ShowIndex, *Show, *Private::DidYouMean(Show, Names, OutErrors.Num())));
			}
			else if (MakeArrayView(OutSpec.ShowColumns).Left(ShowIndex).Contains(Show))
			{
				OutErrors.Add(FString::Printf(TEXT("tracker.table.show[%d]: '%s' is shown twice"), ShowIndex, *Show));
			}
		}
		Private::ParseRules(**TableObject, TEXT("tracker.table"), Names, TEXT("stat"), OutSpec.Rules, OutErrors);
	}

	const double TotalSamples = GetTrackerSampleCost(OutSpec);
	if (TotalSamples > Private::MaxTrackedSamples)
	{
		OutErrors.Add(FString::Printf(TEXT("tracker: max_rows x metrics x window_s x rate_hz, plus history values kept, is %.0f samples; the limit is %d. Lower max_rows, rate_hz, window_s or keep."),
			TotalSamples, Private::MaxTrackedSamples));
	}

	OutSpec.bUsesViewer = Private::DoesTrackerUseViewer(OutSpec);
	return OutErrors.Num() == InitialErrorCount;
}

double GetTrackerSampleCost(const FTrackerSpec& Spec)
{
	double SamplesPerRow = 0.0;
	for (const FMetricSpec& Metric : Spec.Metrics)
	{
		SamplesPerRow += Spec.WindowSeconds * Spec.RateHz;
		if (Metric.Kind == EMetricKind::History)
		{
			SamplesPerRow += Metric.HistoryLength * Private::SamplesPerHistoryEntry;
		}
	}
	return Spec.MaxRows * SamplesPerRow;
}

bool DoesRuleMatch(const FTableRuleSpec& Rule, const FValue& Value)
{
	if (Value.IsNull())
	{
		return false;
	}

	double ValueNumber = 0.0;
	double OperandNumber = 0.0;
	const bool bNumbers = Value.TryGetNumber(ValueNumber) && Rule.Operand.TryGetNumber(OperandNumber);

	if (Rule.Operator == ERuleOperator::Equal || Rule.Operator == ERuleOperator::NotEqual)
	{
		const bool bEqual = bNumbers
			? FMath::IsNearlyEqual(ValueNumber, OperandNumber)
			: Value.ToDisplayString().Equals(Rule.Operand.ToDisplayString(), ESearchCase::IgnoreCase);
		return (Rule.Operator == ERuleOperator::Equal) == bEqual;
	}
	if (!bNumbers)
	{
		return false;
	}
	switch (Rule.Operator)
	{
	case ERuleOperator::Less: return ValueNumber < OperandNumber;
	case ERuleOperator::LessEqual: return ValueNumber <= OperandNumber;
	case ERuleOperator::Greater: return ValueNumber > OperandNumber;
	default: return ValueNumber >= OperandNumber;
	}
}

const TCHAR* GetViewTypeName(EViewType ViewType)
{
	for (const Private::FViewTypeInfo& Info : Private::ViewTypes)
	{
		if (Info.Type == ViewType)
		{
			return Info.Name;
		}
	}
	return TEXT("unknown");
}

} // namespace UE::LiveDebugView
