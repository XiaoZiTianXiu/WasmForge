// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasConsoleVariableTools.h"

#include "Algo/LevenshteinDistance.h"
#include "Containers/Map.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/IConsoleManager.h"
#include "JsonDomBuilder.h"
#include "Math/UnrealMathUtility.h"
#include "UnrealCanvasBridgeModule.h"
#include "ModelContextProtocolToolResults.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace UE::UnrealCanvasBridge::ConsoleVariables
{
	TArray<FString> RankNames(TArray<FString> Names, const FString& Query)
	{
		TArray<FString> Starting;
		TArray<FString> Containing;
		for (FString& Name : Names)
		{
			if (Query.IsEmpty() || Name.StartsWith(Query, ESearchCase::IgnoreCase))
			{
				Starting.Add(MoveTemp(Name));
			}
			else if (Name.Contains(Query, ESearchCase::IgnoreCase))
			{
				Containing.Add(MoveTemp(Name));
			}
		}
		const auto ByName = [](const FString& A, const FString& B)
		{
			return A.Compare(B, ESearchCase::IgnoreCase) < 0;
		};
		Starting.Sort(ByName);
		Containing.Sort(ByName);
		Starting.Append(MoveTemp(Containing));
		return Starting;
	}

	namespace Private
	{
		constexpr int32 DefaultSearchLimit = 50;
		constexpr int32 MaxSearchLimit = 500;
		constexpr int32 SearchHelpChars = 200;
		constexpr int32 MaxHelpChars = 4000;
		constexpr int32 SuggestionCount = 5;
		// Console names are short; spelling distance to every one of them grows with the name's length.
		constexpr int32 MaxSpellCheckChars = 128;

		/** Every console object the editor has enabled, by name. A cheat the build disables, or one unregistered, is left out. */
		TMap<FString, IConsoleObject*> GetConsoleObjects()
		{
			TMap<FString, IConsoleObject*> Objects;
			IConsoleManager::Get().ForEachConsoleObjectThatStartsWith(FConsoleObjectVisitor::CreateLambda(
				[&Objects](const TCHAR* Name, IConsoleObject* Object)
				{
					if (Object && Object->IsEnabled())
					{
						Objects.Add(Name, Object);
					}
				}));
			return Objects;
		}

		enum class EVariableType : uint8
		{
			Bool,
			Int,
			Float,
			String,
		};

		EVariableType TypeOf(const IConsoleVariable& Variable)
		{
			if (Variable.IsVariableBool())
			{
				return EVariableType::Bool;
			}
			if (Variable.IsVariableInt())
			{
				return EVariableType::Int;
			}
			if (Variable.IsVariableFloat())
			{
				return EVariableType::Float;
			}
			if (Variable.IsVariableString())
			{
				return EVariableType::String;
			}
			// A show flag (FConsoleVariableBitRef) reports no type of its own, but holds an int: 2 when not enforced.
			return FCString::IsNumeric(*Variable.GetString()) ? EVariableType::Int : EVariableType::String;
		}

		const TCHAR* LexToString(EVariableType Type)
		{
			switch (Type)
			{
			case EVariableType::Bool:
				return TEXT("bool");
			case EVariableType::Int:
				return TEXT("int");
			case EVariableType::Float:
				return TEXT("float");
			default:
				return TEXT("string");
			}
		}

		/** The object's help, its first line alone when bFirstLine, cut to MaxChars. */
		FString HelpOf(const IConsoleObject& Object, bool bFirstLine, int32 MaxChars)
		{
			FString Help(Object.GetHelp());
			Help.TrimStartAndEndInline();
			if (bFirstLine)
			{
				int32 LineEnd = INDEX_NONE;
				if (Help.FindChar(TEXT('\n'), LineEnd))
				{
					Help.LeftInline(LineEnd);
					Help.TrimEndInline();
				}
			}
			if (Help.Len() > MaxChars)
			{
				Help = Help.Left(MaxChars - 3) + TEXT("...");
			}
			return Help;
		}

		/** The fields every answer gives a variable: its name, value, type, and read-only and cheat when they apply. */
		FJsonDomBuilder::FObject DescribeVariable(const FString& Name, const IConsoleVariable& Variable)
		{
			FJsonDomBuilder::FObject Result;
			Result.Set(TEXT("name"), Name);
			Result.Set(TEXT("value"), Variable.GetString());
			Result.Set(TEXT("type"), LexToString(TypeOf(Variable)));
			if (Variable.TestFlags(ECVF_ReadOnly))
			{
				Result.Set(TEXT("readOnly"), true);
			}
			if (Variable.TestFlags(ECVF_Cheat))
			{
				Result.Set(TEXT("cheat"), true);
			}
			return Result;
		}

		/** Names like Name that do exist: those containing it, else the names closest to it in spelling. */
		TArray<FString> Suggest(const TMap<FString, IConsoleObject*>& Objects, const FString& Name)
		{
			TArray<FString> Names;
			Objects.GenerateKeyArray(Names);
			TArray<FString> Ranked = RankNames(Names, Name);
			if (Ranked.IsEmpty() && Name.Len() <= MaxSpellCheckChars)
			{
				const FString Lower = Name.ToLower();
				TArray<TPair<int32, FString>> ByDistance;
				ByDistance.Reserve(Names.Num());
				for (FString& Candidate : Names)
				{
					const int32 Distance = Algo::LevenshteinDistance(Lower, Candidate.ToLower());
					ByDistance.Emplace(Distance, MoveTemp(Candidate));
				}
				ByDistance.Sort([](const TPair<int32, FString>& A, const TPair<int32, FString>& B)
				{
					return A.Key != B.Key ? A.Key < B.Key : A.Value.Compare(B.Value, ESearchCase::IgnoreCase) < 0;
				});
				for (int32 Index = 0; Index < ByDistance.Num() && Index < SuggestionCount; ++Index)
				{
					Ranked.Add(MoveTemp(ByDistance[Index].Value));
				}
			}
			if (Ranked.Num() > SuggestionCount)
			{
				Ranked.SetNum(SuggestionCount);
			}
			return Ranked;
		}

		/** Why Name names no console variable, with what it may have meant. */
		FString UnknownName(const TMap<FString, IConsoleObject*>& Objects, const FString& Name)
		{
			const TArray<FString> Suggestions = Suggest(Objects, Name);
			FString Reason = FString::Printf(TEXT("No console variable is named \"%s\"."), *Name);
			if (!Suggestions.IsEmpty())
			{
				Reason += FString::Printf(TEXT(" Did you mean %s?"), *FString::Join(Suggestions, TEXT(", ")));
			}
			return Reason + TEXT(" SearchConsoleVariables lists them by part of their name.");
		}

		/** The variable Params names, or the reason there is none. */
		IConsoleVariable* FindVariable(const TSharedPtr<FJsonObject>& Params, FString& OutName, FString& OutError)
		{
			if (!Params.IsValid() || !Params->TryGetStringField(TEXT("name"), OutName) || OutName.TrimStartAndEnd().IsEmpty())
			{
				OutError = TEXT("name is required: the console variable's name, such as t.MaxFPS.");
				return nullptr;
			}
			OutName.TrimStartAndEndInline();
			IConsoleObject* Object = IConsoleManager::Get().FindConsoleObject(*OutName, /*bTrackFrequentCalls*/ false);
			if (!Object || !Object->IsEnabled())
			{
				OutError = UnknownName(GetConsoleObjects(), OutName);
				return nullptr;
			}
			IConsoleVariable* Variable = Object->AsVariable();
			if (!Variable)
			{
				OutError = FString::Printf(TEXT("\"%s\" is a console command, not a variable: it has no value to read or set."), *OutName);
				return nullptr;
			}
			// The name as the editor spells it, whatever case it was asked in.
			OutName = IConsoleManager::Get().FindConsoleObjectName(Object);
			return Variable;
		}

		/** Value as the console takes it: a JSON string as it is, a number in its shortest form, true and false as 1 and 0. */
		bool ReadValue(const TSharedPtr<FJsonObject>& Params, FString& OutValue, FString& OutError)
		{
			const TSharedPtr<FJsonValue> Value = Params.IsValid() ? Params->TryGetField(TEXT("value")) : nullptr;
			if (!Value.IsValid() || Value->IsNull())
			{
				OutError = TEXT("value is required: a string, number or boolean.");
				return false;
			}
			switch (Value->Type)
			{
			case EJson::String:
				OutValue = Value->AsString();
				return true;
			case EJson::Boolean:
				OutValue = Value->AsBool() ? TEXT("1") : TEXT("0");
				return true;
			case EJson::Number:
			{
				const double Number = Value->AsNumber();
				if (!FMath::IsFinite(Number))
				{
					OutError = TEXT("value must be a finite number.");
					return false;
				}
				if (Number == FMath::RoundToDouble(Number) && FMath::Abs(Number) < 9.0e15)
				{
					OutValue = FString::Printf(TEXT("%lld"), static_cast<int64>(Number));
					return true;
				}
				// Text that reads back as the same number, so a small value keeps its digits: 9 significant digits hold
				// every float, 17 every double.
				OutValue = FString::Printf(TEXT("%.9g"), Number);
				if (FCString::Atod(*OutValue) != Number)
				{
					OutValue = FString::Printf(TEXT("%.17g"), Number);
				}
				return true;
			}
			default:
				OutError = TEXT("value must be a string, number or boolean.");
				return false;
			}
		}

		/** Whether Text is a number as the console reads one: "60", "-0.5", or "1e-07" with an exponent. */
		bool IsNumber(const FString& Text)
		{
			const int32 Exponent = Text.Find(TEXT("e"), ESearchCase::IgnoreCase);
			if (Exponent == INDEX_NONE)
			{
				return !Text.IsEmpty() && FCString::IsNumeric(*Text);
			}
			const FString Mantissa = Text.Left(Exponent);
			const FString Power = Text.Mid(Exponent + 1);
			return !Mantissa.IsEmpty() && FCString::IsNumeric(*Mantissa) && !Power.IsEmpty() && !Power.Contains(TEXT("."))
				&& FCString::IsNumeric(*Power);
		}

		/** Whether Variable now holds Asked, compared as its type compares (a bool cvar reads back "true" for "1"). */
		bool HoldsValue(const IConsoleVariable& Variable, const FString& Asked)
		{
			switch (TypeOf(Variable))
			{
			case EVariableType::Bool:
				return Variable.GetBool() == FCString::ToBool(*Asked);
			case EVariableType::Int:
				return IsNumber(Asked) && static_cast<double>(Variable.GetInt()) == FCString::Atod(*Asked);
			case EVariableType::Float:
			{
				// Relative: a float holds about 7 significant digits, of a small number as of a large one.
				const double Number = FCString::Atod(*Asked);
				const double Held = Variable.GetFloat();
				return IsNumber(Asked) && FMath::Abs(Held - Number) <= 1.0e-6 * FMath::Max(FMath::Abs(Number), FMath::Abs(Held));
			}
			default:
				return Variable.GetString() == Asked;
			}
		}
	}
}

// ---------------------------------------------------------------------------
// SearchConsoleVariables
// ---------------------------------------------------------------------------

FString FUnrealCanvasSearchConsoleVariablesTool::GetDescription() const
{
	return TEXT(
		"Search the editor's console variables, and its console commands, by part of their name, ignoring case, as the "
		"editor's console autocompletes: names starting with the text come first, then those containing it, each in "
		"alphabetical order. Returns {matches, total, truncated}: each match is {name, kind} with kind \"variable\" or "
		"\"command\", a variable adds its value, type (bool, int, float or string), and readOnly or cheat when they apply, "
		"and help is the first line of its help text. total counts every match, and truncated says limit cut the list. "
		"An empty query lists names from the start of the alphabet.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSearchConsoleVariablesTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Query;
	Query.Set(TEXT("type"), TEXT("string"));
	Query.Set(TEXT("description"), TEXT("Part of the name, such as \"maxfps\" or \"r.ScreenPerc\"."));
	FJsonDomBuilder::FObject Limit;
	Limit.Set(TEXT("type"), TEXT("integer"));
	Limit.Set(TEXT("description"), TEXT("At most this many matches, 1 to 500 (default 50)."));
	FJsonDomBuilder::FObject IncludeCommands;
	IncludeCommands.Set(TEXT("type"), TEXT("boolean"));
	IncludeCommands.Set(TEXT("description"), TEXT("Also list console commands, which have no value (default true)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("query"), Query);
	Properties.Set(TEXT("limit"), Limit);
	Properties.Set(TEXT("include_commands"), IncludeCommands);
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSearchConsoleVariablesTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	namespace ConsolePrivate = UE::UnrealCanvasBridge::ConsoleVariables::Private;
	FString Query;
	int32 Limit = ConsolePrivate::DefaultSearchLimit;
	bool bIncludeCommands = true;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("query"), Query);
		Params->TryGetNumberField(TEXT("limit"), Limit);
		Params->TryGetBoolField(TEXT("include_commands"), bIncludeCommands);
	}
	Query.TrimStartAndEndInline();
	Limit = FMath::Clamp(Limit, 1, ConsolePrivate::MaxSearchLimit);

	const TMap<FString, IConsoleObject*> Objects = ConsolePrivate::GetConsoleObjects();
	TArray<FString> Names;
	Names.Reserve(Objects.Num());
	for (const TPair<FString, IConsoleObject*>& Pair : Objects)
	{
		if (bIncludeCommands || Pair.Value->AsVariable())
		{
			Names.Add(Pair.Key);
		}
	}
	const TArray<FString> Ranked = UE::UnrealCanvasBridge::ConsoleVariables::RankNames(MoveTemp(Names), Query);

	FJsonDomBuilder::FArray Matches;
	for (int32 Index = 0; Index < Ranked.Num() && Index < Limit; ++Index)
	{
		const FString& Name = Ranked[Index];
		IConsoleObject* Object = Objects.FindChecked(Name);
		IConsoleVariable* Variable = Object->AsVariable();
		FJsonDomBuilder::FObject Match;
		if (Variable)
		{
			Match = ConsolePrivate::DescribeVariable(Name, *Variable);
			Match.Set(TEXT("kind"), TEXT("variable"));
		}
		else
		{
			Match.Set(TEXT("name"), Name);
			Match.Set(TEXT("kind"), TEXT("command"));
		}
		Match.Set(TEXT("help"), ConsolePrivate::HelpOf(*Object, /*bFirstLine*/ true, ConsolePrivate::SearchHelpChars));
		Matches.Add(Match);
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("matches"), Matches);
	Result.Set(TEXT("total"), Ranked.Num());
	Result.Set(TEXT("truncated"), Ranked.Num() > Limit);
	return UE::ModelContextProtocol::MakeTextResult(Result.ToString<TCondensedJsonPrintPolicy>());
}

// ---------------------------------------------------------------------------
// GetConsoleVariable
// ---------------------------------------------------------------------------

FString FUnrealCanvasGetConsoleVariableTool::GetDescription() const
{
	return TEXT(
		"Read one of the editor's console variables by its full name, such as t.MaxFPS (any case). Returns {name, value, "
		"type, default, setBy, help}, plus readOnly or cheat when they apply: value is the current value as text, type "
		"bool, int, float or string, default the value it was created with, setBy what set it last (Constructor, "
		"Scalability, ProjectSetting, SystemSettingsIni, DeviceProfile, Commandline, Code, Console, ...) and help its "
		"help text. An unknown name is refused with names like it; SearchConsoleVariables finds names by part.");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetConsoleVariableTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Name;
	Name.Set(TEXT("type"), TEXT("string"));
	Name.Set(TEXT("description"), TEXT("The console variable's full name, such as t.MaxFPS."));
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("name"), Name);
	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("name"));
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasGetConsoleVariableTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	namespace ConsolePrivate = UE::UnrealCanvasBridge::ConsoleVariables::Private;
	FString Name;
	FString Error;
	IConsoleVariable* Variable = ConsolePrivate::FindVariable(Params, Name, Error);
	if (!Variable)
	{
		return UE::ModelContextProtocol::MakeErrorResult(Error);
	}
	FJsonDomBuilder::FObject Result = ConsolePrivate::DescribeVariable(Name, *Variable);
	Result.Set(TEXT("default"), Variable->GetDefaultValue());
	Result.Set(TEXT("setBy"), GetConsoleVariableSetByName(Variable->GetFlags()));
	Result.Set(TEXT("help"), ConsolePrivate::HelpOf(*Variable, /*bFirstLine*/ false, ConsolePrivate::MaxHelpChars));
	return UE::ModelContextProtocol::MakeTextResult(Result.ToString<TCondensedJsonPrintPolicy>());
}

// ---------------------------------------------------------------------------
// SetConsoleVariable
// ---------------------------------------------------------------------------

FString FUnrealCanvasSetConsoleVariableTool::GetDescription() const
{
	return TEXT(
		"Set one of the editor's console variables by its full name, as typing \"<name> <value>\" in the editor's console "
		"does: it takes effect at once and lasts until the editor quits or something sets it again. value is a string, "
		"number or boolean (true and false set 1 and 0). A read-only variable, which only the command line or an ini file "
		"sets at startup, is refused, and so is an unknown name, with names like it. Returns {name, previous, value, type, "
		"setBy} with value read back, and a note when it differs from the value asked for (the variable's type or its own "
		"limits changed it). Some variables reallocate rendering resources or change behavior widely; set only what was "
		"asked for.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetConsoleVariableTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Name;
	Name.Set(TEXT("type"), TEXT("string"));
	Name.Set(TEXT("description"), TEXT("The console variable's full name, such as t.MaxFPS."));
	FJsonDomBuilder::FArray ValueTypes;
	ValueTypes.Add(TEXT("string"));
	ValueTypes.Add(TEXT("number"));
	ValueTypes.Add(TEXT("boolean"));
	FJsonDomBuilder::FObject Value;
	Value.Set(TEXT("type"), ValueTypes);
	Value.Set(TEXT("description"), TEXT("The new value, as the console takes it: \"60\", 60, 0.5, true, or text for a string variable."));
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("name"), Name);
	Properties.Set(TEXT("value"), Value);
	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("name"));
	Required.Add(TEXT("value"));
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetConsoleVariableTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	namespace ConsolePrivate = UE::UnrealCanvasBridge::ConsoleVariables::Private;
	FString Name;
	FString Error;
	IConsoleVariable* Variable = ConsolePrivate::FindVariable(Params, Name, Error);
	if (!Variable)
	{
		return UE::ModelContextProtocol::MakeErrorResult(Error);
	}
	FString Asked;
	if (!ConsolePrivate::ReadValue(Params, Asked, Error))
	{
		return UE::ModelContextProtocol::MakeErrorResult(Error);
	}
	if (Variable->TestFlags(ECVF_ReadOnly))
	{
		return UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
			TEXT("%s is read-only: only the command line or an ini file sets it, when the editor starts. It is %s."),
			*Name, *Variable->GetString()));
	}

	const FString Previous = Variable->GetString();
	Variable->Set(*Asked, ECVF_SetByConsole);
	const FString ReadBack = Variable->GetString();
	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasConsoleVariables] %ls set to %ls (was %ls) through MCP.", *Name, *ReadBack, *Previous);

	FJsonDomBuilder::FObject Result = ConsolePrivate::DescribeVariable(Name, *Variable);
	Result.Set(TEXT("previous"), Previous);
	Result.Set(TEXT("setBy"), GetConsoleVariableSetByName(Variable->GetFlags()));
	if (!ConsolePrivate::HoldsValue(*Variable, Asked))
	{
		Result.Set(TEXT("note"), FString::Printf(TEXT("It reads back %s, not the %s asked for: the variable's type or its own limits changed the value."),
			*ReadBack, *Asked));
	}
	return UE::ModelContextProtocol::MakeTextResult(Result.ToString<TCondensedJsonPrintPolicy>());
}

namespace UE::UnrealCanvasBridge
{
	void AddConsoleVariableTools(FUnrealCanvasToolList& OutTools)
	{
		// The editor's own console needs no level, so an app without one (UnrealCanvasApp) offers them too.
		OutTools.PanelTools.Append({
			MakeShared<FUnrealCanvasSearchConsoleVariablesTool>(),
			MakeShared<FUnrealCanvasGetConsoleVariableTool>(),
			MakeShared<FUnrealCanvasSetConsoleVariableTool>(),
		});
	}
}
