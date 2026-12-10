// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMPythonUtils.h"
#include "RigVMPythonUtilsInternal.h"
#include "Internationalization/BreakIterator.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

#if WITH_PYTHON
#include "PyGenUtilAccessor.h"
#endif

#if WITH_EDITOR
#include "Modules/ModuleManager.h"
#include "MessageLogModule.h"
#include "IMessageLogListing.h"
#endif

#define LOCTEXT_NAMESPACE "RigVMDeveloperModule"


PRAGMA_DISABLE_DEPRECATION_WARNINGS
FString RigVMPythonUtils::PythonizeName(FStringView InName, const RigVMPythonUtils::EPythonizeNameCase InNameCase)
{
	// Wish we could use PyGenUtil::PythonizeName, but unfortunately it's private
	
	static const TSet<FString> ReservedKeywords = {
		TEXT("and"),
		TEXT("as"),
		TEXT("assert"),
		TEXT("async"),
		TEXT("break"),
		TEXT("class"),
		TEXT("continue"),
		TEXT("def"),
		TEXT("del"),
		TEXT("elif"),
		TEXT("else"),
		TEXT("except"),
		TEXT("finally"),
		TEXT("for"),
		TEXT("from"),
		TEXT("global"),
		TEXT("if"),
		TEXT("import"),
		TEXT("in"),
		TEXT("is"),
		TEXT("lambda"),
		TEXT("nonlocal"),
		TEXT("not"),
		TEXT("or"),
		TEXT("pass"),
		TEXT("raise"),
		TEXT("return"),
		TEXT("try"),
		TEXT("while"),
		TEXT("with"),
		TEXT("yield"),
		TEXT("property"),
	};

	// Replace each character a Python identifier can't hold, such as a space or a slash, with an underscore
	FString Name = InName.GetData();
	for (TCHAR& Character : Name)
	{
		const bool bIsIdentifierCharacter = FChar::IsAlnum(Character) || Character == TEXT('_');
		if (!bIsIdentifierCharacter)
		{
			Character = TEXT('_');
		}
	}

	FString PythonizedName;
	PythonizedName.Reserve(Name.Len() + 10);

	static TSharedPtr<IBreakIterator> NameBreakIterator;
	if (!NameBreakIterator.IsValid())
	{
		NameBreakIterator = FBreakIterator::CreateCamelCaseBreakIterator();
	}

	NameBreakIterator->SetStringRef(Name);
	for (int32 PrevBreak = 0, NameBreak = NameBreakIterator->MoveToNext(); NameBreak != INDEX_NONE; NameBreak = NameBreakIterator->MoveToNext())
	{
		const int32 OrigPythonizedNameLen = PythonizedName.Len();

		// Append an underscore if this was a break between two parts of the identifier, *and* the previous character isn't already an underscore
		if (OrigPythonizedNameLen > 0 && PythonizedName[OrigPythonizedNameLen - 1] != TEXT('_'))
		{
			PythonizedName += TEXT('_');
		}

		// Append this part of the identifier
		PythonizedName.AppendChars(&Name[PrevBreak], NameBreak - PrevBreak);

		// Remove any trailing underscores in the last part of the identifier
		while (PythonizedName.Len() > OrigPythonizedNameLen)
		{
			const int32 CharIndex = PythonizedName.Len() - 1;
			if (PythonizedName[CharIndex] != TEXT('_'))
			{
				break;
			}
			PythonizedName.RemoveAt(CharIndex, EAllowShrinking::No);
		}

		PrevBreak = NameBreak;
	}
	NameBreakIterator->ClearString();

	if (InNameCase == EPythonizeNameCase::Lower)
	{
		PythonizedName.ToLowerInline();
	}
	else if (InNameCase == EPythonizeNameCase::Upper)
	{
		PythonizedName.ToUpperInline();
	}

	// Don't allow the name to conflict with a keyword
	if (ReservedKeywords.Contains(PythonizedName))
	{
		PythonizedName += TEXT('_');
	}

	return PythonizedName;
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

FString RigVMPythonUtils::StringToPythonString(const FString& InString)
{
	return TEXT("\"") + InString.ReplaceCharWithEscapedChar() + TEXT("\"");
}

FString RigVMPythonUtils::TransformToPythonString(const FTransform& Transform)
{
#if WITH_PYTHON
	const UScriptStruct* TransformStruct = TBaseStructure<FTransform>::Get();
	const FVector Translation = Transform.GetTranslation();
	const FQuat Rotation = Transform.GetRotation();
	const FVector Scale = Transform.GetScale3D();

	// Cast from the struct's properties, so Python reads the stored quaternion back exactly.
	// When the struct's make function is used here, the rotation passes through a rotator and loses precision near 90 degrees pitch.
	static constexpr TCHAR TransformFormat[] = TEXT("%s.cast({'%s': [%s,%s,%s], '%s': [%s,%s,%s,%s], '%s': [%s,%s,%s]})");
	return FString::Printf(TransformFormat,
		*StructToPythonName(TransformStruct),
		*PropertyToPythonName(TransformStruct, FName("Translation")),
		*FloatToPythonString(Translation.X),
		*FloatToPythonString(Translation.Y),
		*FloatToPythonString(Translation.Z),
		*PropertyToPythonName(TransformStruct, FName("Rotation")),
		*FloatToPythonString(Rotation.X),
		*FloatToPythonString(Rotation.Y),
		*FloatToPythonString(Rotation.Z),
		*FloatToPythonString(Rotation.W),
		*PropertyToPythonName(TransformStruct, FName("Scale3D")),
		*FloatToPythonString(Scale.X),
		*FloatToPythonString(Scale.Y),
		*FloatToPythonString(Scale.Z));
#else
	return FString();
#endif
}

FString RigVMPythonUtils::Vector2DToPythonString(const FVector2D& Vector)
{
#if WITH_PYTHON
	static constexpr TCHAR Vector2DFormat[] = TEXT("%s(%s, %s)");
	return FString::Printf(Vector2DFormat,
	                       *StructToPythonName(TBaseStructure<FVector2D>::Get()),
	                       *FloatToPythonString(Vector.X),
	                       *FloatToPythonString(Vector.Y));
#else
	return FString();
#endif
}

FString RigVMPythonUtils::LinearColorToPythonString(const FLinearColor& Color)
{
#if WITH_PYTHON
	static constexpr TCHAR LinearColorFormat[] = TEXT("%s(%s, %s, %s, %s)");
	return FString::Printf(LinearColorFormat,
	                       *StructToPythonName(TBaseStructure<FLinearColor>::Get()),
	                       *FloatToPythonString(Color.R),
	                       *FloatToPythonString(Color.G),
	                       *FloatToPythonString(Color.B),
	                       *FloatToPythonString(Color.A));
#else
	return FString();
#endif
}

namespace RigVMPythonUtils::Private
{
	/** Returns the Python expression for InValue, which is infinity or NaN. */
	FString NonFiniteToPythonString(const double InValue)
	{
		if (FMath::IsNaN(InValue))
		{
			return TEXT("float('nan')");
		}

		if (InValue > 0.0)
		{
			return TEXT("float('inf')");
		}

		return TEXT("float('-inf')");
	}
}

FString RigVMPythonUtils::FloatToPythonString(const float InValue)
{
	if (!FMath::IsFinite(InValue))
	{
		return Private::NonFiniteToPythonString(InValue);
	}

	return FString::Printf(TEXT("%.9g"), InValue);
}

FString RigVMPythonUtils::FloatToPythonString(const double InValue)
{
	if (!FMath::IsFinite(InValue))
	{
		return Private::NonFiniteToPythonString(InValue);
	}

	return FString::Printf(TEXT("%.17g"), InValue);
}

FString RigVMPythonUtils::EnumValueToPythonString(UEnum* Enum, int64 Value)
{
#if WITH_PYTHON
	const int32 EntryIndex = Enum->GetIndexByValue(Value);

	// When Value isn't an entry of Enum, return an empty name, so the enum's own ScriptName never stands in for an entry name
	if (EntryIndex == INDEX_NONE)
	{
		return FString();
	}

	static constexpr TCHAR EnumValueFormat[] = TEXT("unreal.%s.%s");

	return FString::Printf(
		EnumValueFormat,
		*PyGenUtilAccessor::GetEnumPythonName(Enum),
		*PyGenUtilAccessor::GetEnumEntryPythonName(Enum, EntryIndex)
	);
#else
	return FString();
#endif
}

#if WITH_EDITOR
void RigVMPythonUtils::Print(const FString& BlueprintTitle, const FString& InMessage)
{
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");

	if (!MessageLogModule.IsRegisteredLogListing("ControlRigPythonLog"))
	{
		FMessageLogInitializationOptions InitOptions;
		InitOptions.bShowFilters = true;
		InitOptions.bShowPages = true;
		InitOptions.bAllowClear = true;
		InitOptions.bScrollToBottom = true;
		MessageLogModule.RegisterLogListing("ControlRigPythonLog", LOCTEXT("ControlRigPythonLog", "Control Rig Python Log"), InitOptions);
	}
	TSharedRef<IMessageLogListing> PythonLog = MessageLogModule.GetLogListing( TEXT("ControlRigPythonLog") );
	PythonLog->SetCurrentPage(FText::FromString(BlueprintTitle));

	TSharedRef<FTokenizedMessage> Token = FTokenizedMessage::Create(EMessageSeverity::Info, FText::FromString(InMessage));
	PythonLog->AddMessage(Token, false);
}

void RigVMPythonUtils::PrintPythonContext(const FString& InBlueprintPath)
{
	FString BlueprintName = InBlueprintPath;
	int32 DotIndex = BlueprintName.Find(TEXT("."), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
	if (DotIndex != INDEX_NONE)
	{
		BlueprintName = BlueprintName.Right(BlueprintName.Len() - DotIndex - 1);
	}

	static constexpr TCHAR LoadObjectFormat[] = TEXT("blueprint = unreal.load_object(name = '%s', outer = None)");
	static constexpr TCHAR DefineFunctionLibraryFormat[] = TEXT("library = blueprint.get_local_function_library()");
	static constexpr TCHAR DefineLibraryControllerFormat[] = TEXT("library_controller = blueprint.get_controller(library)");
	static constexpr TCHAR DefineHierarchyFormat[] = TEXT("hierarchy = blueprint.hierarchy");
	static constexpr TCHAR DefineHierarchyControllerFormat[] = TEXT("hierarchy_controller = hierarchy.get_controller()");
		
	TArray<FString> PyCommands = {
		TEXT("import unreal"),
		FString::Printf(LoadObjectFormat, *InBlueprintPath),
		DefineFunctionLibraryFormat,
		DefineLibraryControllerFormat,
		DefineHierarchyFormat,
		DefineHierarchyControllerFormat
	};

	for (FString& Command : PyCommands)
	{
		RigVMPythonUtils::Print(BlueprintName, Command);
	}
}

#undef LOCTEXT_NAMESPACE

#endif
