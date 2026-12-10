// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Commandlets/ValidateSpatialPropertiesCommandlet.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "ProfilingDebugging/ScopedTimers.h"
#include "SourceCodeNavigation.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ValidateSpatialPropertiesCommandlet)

DEFINE_LOG_CATEGORY_STATIC(LogValidateSpatialProperties, Log, All);

enum class EConfidence : uint8
{
	High,
	Medium,
};

static const TCHAR* ConfidenceToString(EConfidence InConfidence)
{
	switch (InConfidence)
	{
	case EConfidence::High:   return TEXT("High");
	case EConfidence::Medium: return TEXT("Medium");
	}
	return TEXT("Unknown");
}

static FString ConfidenceColor(EConfidence InConfidence)
{
	switch (InConfidence)
	{
	case EConfidence::High:   return TEXT("#f8d7da");
	case EConfidence::Medium: return TEXT("#fff3cd");
	}
	return TEXT("#e2e3e5");
}

struct FSourceLocation
{
	FString FilePath;
	int32 LineNumber = 0;
};

struct FValidatedPropertyEntry
{
	FString ClassName;
	FString PropertyName;
	FString VectorTypeName;
	FString DisplayName;
	FString Category;
	FString ModuleName;
	FString OwningStructPath;
	FSourceLocation SourceLocation;
	bool bHasSpatial = false;
	bool bHasMakeEditWidget = false;
};

struct FPropertyDiagnostic
{
	FString ClassName;
	FString PropertyName;
	FString VectorTypeName;
	FString DisplayName;
	FString Category;
	FString ModuleName;
	FSourceLocation SourceLocation;
	EConfidence Confidence = EConfidence::Medium;
	FString Reason;
};

static const TArray<FString> DefaultSpatialKeywords = {
	TEXT("Position"), TEXT("Location"), TEXT("Offset"), TEXT("Direction"),
	TEXT("Normal"), TEXT("Velocity"), TEXT("Origin"), TEXT("Target"),
	TEXT("Extent"), TEXT("Translation"), TEXT("Impulse"), TEXT("Force"),
	TEXT("Torque"), TEXT("Vector")
};

static const TArray<FString> DefaultExcludeKeywords = {
	TEXT("Color"), TEXT("Colour"), TEXT("Stiffness"), TEXT("Damping"),
	TEXT("Ratio"), TEXT("Size"), TEXT("Resolution"), TEXT("Tiling"), TEXT("UV")
};

static bool NameContainsAny(const FString& Name, const TArray<FString>& Keywords)
{
	for (const FString& Keyword : Keywords)
	{
		if (Name.Contains(Keyword, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

static FString FindMatchingKeyword(const FString& Name, const TArray<FString>& Keywords)
{
	for (const FString& Keyword : Keywords)
	{
		if (Name.Contains(Keyword, ESearchCase::IgnoreCase))
		{
			return Keyword;
		}
	}
	return FString();
}

static FString GetModuleName(const UStruct* Struct)
{
	if (const UPackage* Package = Struct->GetPackage())
	{
		return FPackageName::GetShortName(Package->GetName());
	}
	return TEXT("Unknown");
}

static TArray<FString> ParseKeywordArg(const FString& Params, const TCHAR* ArgName, const TArray<FString>& Defaults)
{
	FString Value;
	if (FParse::Value(*Params, ArgName, Value))
	{
		TArray<FString> Result;
		Value.ParseIntoArray(Result, TEXT(","), true);
		return Result;
	}
	return Defaults;
}

class FSourceLocationResolver
{
public:
	FSourceLocation Resolve(const FString& StructPath, const FString& PropertyName)
	{
		FSourceLocation Location;
		const UStruct* Struct = FindObject<UStruct>(nullptr, *StructPath);
		if (!Struct)
		{
			return Location;
		}
		const FString AbsPath = GetAbsoluteHeaderPath(StructPath, Struct);
		if (AbsPath.IsEmpty())
		{
			return Location;
		}

		Location.FilePath = FPaths::GetCleanFilename(AbsPath);
		Location.LineNumber = FindLineNumber(AbsPath, PropertyName);
		return Location;
	}

	int32 GetFilesLoadedCount() const { return FileContentCache.Num(); }

private:
	FString GetAbsoluteHeaderPath(const FString& StructPath, const UStruct* Struct)
	{
		if (const FString* Cached = HeaderPathCache.Find(StructPath))
		{
			return *Cached;
		}

		FString HeaderPath;
		FSourceCodeNavigation::FindClassHeaderPath(Struct, HeaderPath);

		HeaderPathCache.Add(StructPath, HeaderPath);
		return HeaderPath;
	}

	int32 FindLineNumber(const FString& AbsFilePath, const FString& PropertyName)
	{
		const TArray<FString>& Lines = GetFileLines(AbsFilePath);

		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			if (Lines[i].Contains(PropertyName))
			{
				return i + 1;
			}
		}

		return 0;
	}

	const TArray<FString>& GetFileLines(const FString& AbsPath)
	{
		if (const TArray<FString>* Cached = FileContentCache.Find(AbsPath))
		{
			return *Cached;
		}

		TArray<FString> Lines;
		FFileHelper::LoadFileToStringArray(Lines, *AbsPath);
		FileContentCache.Add(AbsPath, MoveTemp(Lines));
		return FileContentCache[AbsPath];
	}

	TMap<FString, FString> HeaderPathCache;
	TMap<FString, TArray<FString>> FileContentCache;
};

static FString MakeTimestampSuffix()
{
	FString Timestamp = FPlatformTime::StrTimestamp();
	Timestamp = Timestamp.Replace(TEXT(" "), TEXT("_"));
	Timestamp = Timestamp.Replace(TEXT("/"), TEXT("-"));
	Timestamp = Timestamp.Replace(TEXT(":"), TEXT("."));
	return Timestamp;
}

static void WriteCsv(
	const FString& FilePath,
	const TArray<FValidatedPropertyEntry>& AllFVector,
	const TArray<FPropertyDiagnostic>& Flagged)
{
	FString Csv;

	Csv += TEXT("--- FLAGGED PROPERTIES ---\n");
	Csv += TEXT("Class,Property,VectorType,DisplayName,Category,Module,File,Line,Confidence,Reason\n");
	for (const FPropertyDiagnostic& PropertyDiagnostic : Flagged)
	{
		Csv += FString::Printf(TEXT("%s,%s,%s,\"%s\",\"%s\",%s,%s,%d,%s,\"%s\"\n"),
			*PropertyDiagnostic.ClassName, *PropertyDiagnostic.PropertyName, *PropertyDiagnostic.VectorTypeName,
			*PropertyDiagnostic.DisplayName, *PropertyDiagnostic.Category,
			*PropertyDiagnostic.ModuleName,
			*PropertyDiagnostic.SourceLocation.FilePath, PropertyDiagnostic.SourceLocation.LineNumber,
			ConfidenceToString(PropertyDiagnostic.Confidence), *PropertyDiagnostic.Reason);
	}

	Csv += TEXT("\n--- ALREADY HAVE meta=(Spatial) ---\n");
	Csv += TEXT("Class,Property,VectorType,DisplayName,Category,Module,File,Line\n");
	for (const FValidatedPropertyEntry& PropertyEntry : AllFVector)
	{
		if (PropertyEntry.bHasSpatial)
		{
			Csv += FString::Printf(TEXT("%s,%s,%s,\"%s\",\"%s\",%s,%s,%d\n"),
				*PropertyEntry.ClassName, *PropertyEntry.PropertyName, *PropertyEntry.VectorTypeName,
				*PropertyEntry.DisplayName, *PropertyEntry.Category,
				*PropertyEntry.ModuleName,
				*PropertyEntry.SourceLocation.FilePath, PropertyEntry.SourceLocation.LineNumber);
		}
	}

	Csv += TEXT("\n--- ALL VECTOR PROPERTIES ---\n");
	Csv += TEXT("Class,Property,VectorType,DisplayName,Category,Module,File,Line,HasSpatial,HasMakeEditWidget\n");
	for (const FValidatedPropertyEntry& PropertyEntry : AllFVector)
	{
		Csv += FString::Printf(TEXT("%s,%s,%s,\"%s\",\"%s\",%s,%s,%d,%s,%s\n"),
			*PropertyEntry.ClassName, *PropertyEntry.PropertyName, *PropertyEntry.VectorTypeName,
			*PropertyEntry.DisplayName, *PropertyEntry.Category,
			*PropertyEntry.ModuleName,
			*PropertyEntry.SourceLocation.FilePath, PropertyEntry.SourceLocation.LineNumber,
			PropertyEntry.bHasSpatial ? TEXT("Yes") : TEXT("No"),
			PropertyEntry.bHasMakeEditWidget ? TEXT("Yes") : TEXT("No"));
	}

	FFileHelper::SaveStringToFile(Csv, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

static void WriteHtml(
	const FString& FilePath,
	const TArray<FValidatedPropertyEntry>& AllFVector,
	const TArray<FPropertyDiagnostic>& Flagged,
	double Duration)
{
	FString Html;

	Html += TEXT("<!DOCTYPE html>\n<html><head><meta charset='utf-8'>\n");
	Html += TEXT("<title>ValidateSpatialProperties Report</title>\n");
	Html += TEXT("<style>\n");
	Html += TEXT("body { font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', sans-serif; margin: 2em; }\n");
	Html += TEXT("table { border-collapse: collapse; width: 100%; margin-bottom: 2em; }\n");
	Html += TEXT("th, td { border: 1px solid #dee2e6; padding: 6px 10px; text-align: left; }\n");
	Html += TEXT("th { background: #343a40; color: white; cursor: pointer; user-select: none; }\n");
	Html += TEXT("th:hover { background: #495057; }\n");
	Html += TEXT(".summary { display: flex; gap: 2em; margin-bottom: 1.5em; }\n");
	Html += TEXT(".summary-card { background: #f8f9fa; border: 1px solid #dee2e6; border-radius: 6px; padding: 1em 1.5em; }\n");
	Html += TEXT(".summary-card h3 { margin: 0 0 0.3em 0; font-size: 0.9em; color: #6c757d; }\n");
	Html += TEXT(".summary-card .value { font-size: 1.8em; font-weight: bold; }\n");
	Html += TEXT("details { margin-bottom: 2em; }\n");
	Html += TEXT("summary { font-size: 1.2em; font-weight: bold; cursor: pointer; margin-bottom: 0.5em; }\n");
	Html += TEXT("</style>\n");

	Html += TEXT("<script>\n");
	Html += TEXT("function sortTable(table, col) {\n");
	Html += TEXT("  const rows = Array.from(table.tBodies[0].rows);\n");
	Html += TEXT("  const dir = table.dataset.sortCol == col && table.dataset.sortDir == 'asc' ? 'desc' : 'asc';\n");
	Html += TEXT("  rows.sort((a, b) => {\n");
	Html += TEXT("    const av = a.cells[col].textContent, bv = b.cells[col].textContent;\n");
	Html += TEXT("    return dir === 'asc' ? av.localeCompare(bv) : bv.localeCompare(av);\n");
	Html += TEXT("  });\n");
	Html += TEXT("  rows.forEach(r => table.tBodies[0].appendChild(r));\n");
	Html += TEXT("  table.dataset.sortCol = col; table.dataset.sortDir = dir;\n");
	Html += TEXT("}\n");
	Html += TEXT("</script>\n");
	Html += TEXT("</head><body>\n");

	Html += TEXT("<h1>FVector Missing meta=(Spatial) Report</h1>\n");

	int32 AlreadySpatialCount = 0;
	for (const FValidatedPropertyEntry& PropertyEntry : AllFVector)
	{
		if (PropertyEntry.bHasSpatial)
		{
			++AlreadySpatialCount;
		} 
	}

	Html += TEXT("<div class='summary'>\n");
	Html += FString::Printf(TEXT("<div class='summary-card'><h3>FVector Scanned</h3><div class='value'>%d</div></div>\n"), AllFVector.Num());
	Html += FString::Printf(TEXT("<div class='summary-card'><h3>Already Spatial</h3><div class='value'>%d</div></div>\n"), AlreadySpatialCount);
	Html += FString::Printf(TEXT("<div class='summary-card'><h3>Flagged</h3><div class='value'>%d</div></div>\n"), Flagged.Num());
	Html += FString::Printf(TEXT("<div class='summary-card'><h3>Duration</h3><div class='value'>%.2fs</div></div>\n"), Duration);
	Html += TEXT("</div>\n");

	auto FormatFileCell = [](const FSourceLocation& Loc) -> FString
	{
		if (Loc.FilePath.IsEmpty())
		{
			return TEXT("<td>-</td>");
		}
		if (Loc.LineNumber > 0)
		{
			return FString::Printf(TEXT("<td>%s:%d</td>"), *Loc.FilePath, Loc.LineNumber);
		}
		return FString::Printf(TEXT("<td>%s</td>"), *Loc.FilePath);
	};


	Html += TEXT("<details open><summary>Flagged Properties (");
	Html += FString::Printf(TEXT("%d"), Flagged.Num());
	Html += TEXT(")</summary>\n");
	Html += TEXT("<table id='flagged'>\n");
	Html += TEXT("<thead><tr>");
	const TCHAR* FlaggedCols[] = { TEXT("Class"), TEXT("Property"), TEXT("VectorType"), TEXT("DisplayName"), TEXT("Category"), TEXT("Module"), TEXT("File"), TEXT("Confidence"), TEXT("Reason") };
	for (int32 i = 0; i < UE_ARRAY_COUNT(FlaggedCols); ++i)
	{
		Html += FString::Printf(TEXT("<th onclick=\"sortTable(this.closest('table'),%d)\">%s</th>"), i, FlaggedCols[i]);
	}
	Html += TEXT("</tr></thead>\n<tbody>\n");
	for (const FPropertyDiagnostic& PropertyDiagnostic : Flagged)
	{
		Html += FString::Printf(TEXT("<tr style='background:%s'><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td>%s<td>%s</td><td>%s</td></tr>\n"),
			*ConfidenceColor(PropertyDiagnostic.Confidence), *PropertyDiagnostic.ClassName, *PropertyDiagnostic.PropertyName,
			*PropertyDiagnostic.VectorTypeName,
			*PropertyDiagnostic.DisplayName, *PropertyDiagnostic.Category, *PropertyDiagnostic.ModuleName,
			*FormatFileCell(PropertyDiagnostic.SourceLocation),
			ConfidenceToString(PropertyDiagnostic.Confidence), *PropertyDiagnostic.Reason);
	}
	Html += TEXT("</tbody></table>\n</details>\n");

	Html += TEXT("<details><summary>Already Have meta=(Spatial) (");
	Html += FString::Printf(TEXT("%d"), AlreadySpatialCount);
	Html += TEXT(")</summary>\n");
	Html += TEXT("<table id='already-spatial'>\n");
	Html += TEXT("<thead><tr>");
	const TCHAR* SpatialCols[] = { TEXT("Class"), TEXT("Property"), TEXT("VectorType"), TEXT("DisplayName"), TEXT("Category"), TEXT("Module"), TEXT("File") };
	for (int32 i = 0; i < UE_ARRAY_COUNT(SpatialCols); ++i)
	{
		Html += FString::Printf(TEXT("<th onclick=\"sortTable(this.closest('table'),%d)\">%s</th>"), i, SpatialCols[i]);
	}
	Html += TEXT("</tr></thead>\n<tbody>\n");
	for (const FValidatedPropertyEntry& PropertyEntry : AllFVector)
	{
		if (PropertyEntry.bHasSpatial)
		{
			Html += FString::Printf(TEXT("<tr style='background:#d4edda'><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td>%s</tr>\n"),
				*PropertyEntry.ClassName, *PropertyEntry.PropertyName, *PropertyEntry.VectorTypeName,
				*PropertyEntry.DisplayName, *PropertyEntry.Category, *PropertyEntry.ModuleName,
				*FormatFileCell(PropertyEntry.SourceLocation));
		}
	}
	Html += TEXT("</tbody></table>\n</details>\n");

	Html += TEXT("<details><summary>All Vector Properties (");
	Html += FString::Printf(TEXT("%d"), AllFVector.Num());
	Html += TEXT(")</summary>\n");
	Html += TEXT("<table id='all-fvector'>\n");
	Html += TEXT("<thead><tr>");
	const TCHAR* AllCols[] = { TEXT("Class"), TEXT("Property"), TEXT("VectorType"), TEXT("DisplayName"), TEXT("Category"), TEXT("Module"), TEXT("File"), TEXT("HasSpatial"), TEXT("MakeEditWidget") };
	for (int32 i = 0; i < UE_ARRAY_COUNT(AllCols); ++i)
	{
		Html += FString::Printf(TEXT("<th onclick=\"sortTable(this.closest('table'),%d)\">%s</th>"), i, AllCols[i]);
	}
	Html += TEXT("</tr></thead>\n<tbody>\n");

	TMap<TPair<FString, FString>, EConfidence> FlaggedLookup;
	for (const FPropertyDiagnostic& PropertyDiagnostic : Flagged)
	{
		FlaggedLookup.Add(TPair<FString, FString>(PropertyDiagnostic.ClassName, PropertyDiagnostic.PropertyName), PropertyDiagnostic.Confidence);
	}

	for (const FValidatedPropertyEntry& PropertyEntry : AllFVector)
	{
		FString RowStyle;
		if (PropertyEntry.bHasSpatial)
		{
			RowStyle = TEXT(" style='background:#d4edda'");
		}
		else if (const EConfidence* FoundConfidence = FlaggedLookup.Find(TPair<FString, FString>(PropertyEntry.ClassName, PropertyEntry.PropertyName)))
		{
			RowStyle = FString::Printf(TEXT(" style='background:%s'"), *ConfidenceColor(*FoundConfidence));
		}

		Html += FString::Printf(TEXT("<tr%s><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td>%s<td>%s</td><td>%s</td></tr>\n"),
			*RowStyle,
			*PropertyEntry.ClassName, *PropertyEntry.PropertyName, *PropertyEntry.VectorTypeName,
			*PropertyEntry.DisplayName, *PropertyEntry.Category, *PropertyEntry.ModuleName,
			*FormatFileCell(PropertyEntry.SourceLocation),
			PropertyEntry.bHasSpatial ? TEXT("Yes") : TEXT("No"),
			PropertyEntry.bHasMakeEditWidget ? TEXT("Yes") : TEXT("No"));
	}
	Html += TEXT("</tbody></table>\n</details>\n");

	Html += TEXT("</body></html>\n");

	FFileHelper::SaveStringToFile(Html, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

UValidateSpatialPropertiesCommandlet::UValidateSpatialPropertiesCommandlet(FObjectInitializer const& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

bool UValidateSpatialPropertiesCommandlet::ShouldScanStruct(const UStruct* Struct) const
{
	return true;
}

bool UValidateSpatialPropertiesCommandlet::ShouldIncludeProperty(const UStruct* Struct, const FProperty* Property) const
{
	return true;
}

int32 UValidateSpatialPropertiesCommandlet::Main(const FString& Params)
{
	TArray<FString> Tokens, Switches;
	ParseCommandLine(*Params, Tokens, Switches);

	const bool bVerbose = Switches.Contains(TEXT("Verbose"));

	FString ModuleFilter;
	FParse::Value(*Params, TEXT("ModuleFilter="), ModuleFilter);

	TArray<FString> SpatialKeywords = ParseKeywordArg(Params, TEXT("SpatialKeywords="), DefaultSpatialKeywords);
	TArray<FString> ExcludeKeywords = ParseKeywordArg(Params, TEXT("ExcludeKeywords="), DefaultExcludeKeywords);

	TMap<const UScriptStruct*, FString> VectorStructTypes;
	VectorStructTypes.Add(TBaseStructure<FVector>::Get(), TEXT("FVector"));
	VectorStructTypes.Add(TBaseStructure<FVector2D>::Get(), TEXT("FVector2D"));
	VectorStructTypes.Add(TBaseStructure<FVector4>::Get(), TEXT("FVector4"));
	VectorStructTypes.Add(TVariantStructure<FVector3f>::Get(), TEXT("FVector3f"));
	VectorStructTypes.Add(TVariantStructure<FVector2f>::Get(), TEXT("FVector2f"));
	VectorStructTypes.Add(TVariantStructure<FVector4f>::Get(), TEXT("FVector4f"));

	TArray<FValidatedPropertyEntry> AllFVector;
	TSet<TPair<FString, FString>> SeenProperties;

	double Duration = 0.0;
	{
		FDurationTimer DurationTimer(Duration);

		for (TObjectIterator<UStruct> StructIt; StructIt; ++StructIt)
		{
			const UStruct* ThisStruct = *StructIt;
			const FString StructModuleName = GetModuleName(ThisStruct);

			if (!ModuleFilter.IsEmpty() && !StructModuleName.Contains(ModuleFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}

			if (!ShouldScanStruct(ThisStruct))
			{
				continue;
			}

			for (TFieldIterator<FProperty> PropIt(ThisStruct, EFieldIteratorFlags::IncludeSuper); PropIt; ++PropIt)
			{
				const FProperty* Property = *PropIt;
				const FStructProperty* StructProp = CastField<FStructProperty>(Property);
				if (!StructProp)
				{
					continue;
				}

				const FString* VectorTypeName = VectorStructTypes.Find(StructProp->Struct);
				if (!VectorTypeName)
				{
					continue;
				}

				if (!Property->HasAnyPropertyFlags(CPF_Edit))
				{
					continue;
				}

				if (!ShouldIncludeProperty(ThisStruct, Property))
				{
					continue;
				}

				const UStruct* DeclaringStruct = Property->GetOwnerStruct();
				const FString DeclaringStructName = DeclaringStruct->GetName();
				const FString PropName = Property->GetName();

				TPair<FString, FString> Key(DeclaringStructName, PropName);
				if (SeenProperties.Contains(Key))
				{
					continue;
				}
				SeenProperties.Add(Key);

				FValidatedPropertyEntry Entry;
				Entry.ClassName = DeclaringStructName;
				Entry.PropertyName = PropName;
				Entry.VectorTypeName = *VectorTypeName;
				Entry.ModuleName = GetModuleName(DeclaringStruct);
				Entry.DisplayName = Property->HasMetaData(TEXT("DisplayName")) ? Property->GetMetaData(TEXT("DisplayName")) : FString();
				Entry.Category = Property->HasMetaData(TEXT("Category")) ? Property->GetMetaData(TEXT("Category")) : FString();
				Entry.OwningStructPath = DeclaringStruct->GetPathName();
				Entry.bHasSpatial = Property->HasMetaData(TEXT("Spatial"));
				Entry.bHasMakeEditWidget = Property->HasMetaData(TEXT("MakeEditWidget"));

				AllFVector.Add(MoveTemp(Entry));

				if (bVerbose)
				{
					UE_LOG(LogValidateSpatialProperties, Verbose, TEXT("  [ENUM] %s::%s (%s)"),
						*DeclaringStructName, *PropName, *Entry.ModuleName);
				}
			}
		}

		DurationTimer.Stop();
	}

	UE_LOG(LogValidateSpatialProperties, Display, TEXT("Pass 1: %d FVector properties enumerated in %.2fs"),
		AllFVector.Num(), Duration);

	TArray<FPropertyDiagnostic> Flagged;

	for (const FValidatedPropertyEntry& Entry : AllFVector)
	{
		if (Entry.bHasSpatial)
		{
			if (bVerbose)
			{
				UE_LOG(LogValidateSpatialProperties, Verbose, TEXT("  [SKIP] %s::%s - already has Spatial"), *Entry.ClassName, *Entry.PropertyName);
			}
			continue;
		}

		if (NameContainsAny(Entry.PropertyName, ExcludeKeywords))
		{
			if (bVerbose)
			{
				UE_LOG(LogValidateSpatialProperties, Verbose, TEXT("  [SKIP] %s::%s - matches exclude keyword"), *Entry.ClassName, *Entry.PropertyName);
			}
			continue;
		}

		FPropertyDiagnostic Diag;
		Diag.ClassName = Entry.ClassName;
		Diag.PropertyName = Entry.PropertyName;
		Diag.VectorTypeName = Entry.VectorTypeName;
		Diag.DisplayName = Entry.DisplayName;
		Diag.Category = Entry.Category;
		Diag.ModuleName = Entry.ModuleName;

		if (Entry.bHasMakeEditWidget)
		{
			Diag.Confidence = EConfidence::High;
			Diag.Reason = TEXT("Has MakeEditWidget (definitionally spatial)");
		}
		else if (FString Keyword = FindMatchingKeyword(Entry.PropertyName, SpatialKeywords); !Keyword.IsEmpty())
		{
			Diag.Confidence = EConfidence::High;
			Diag.Reason = FString::Printf(TEXT("Name matches spatial keyword '%s'"), *Keyword);
		}
		else
		{
			continue;
		}

		Flagged.Add(MoveTemp(Diag));
	}

	{
		FSourceLocationResolver Resolver;

		for (FValidatedPropertyEntry& Entry : AllFVector)
		{
			if (!Entry.OwningStructPath.IsEmpty())
			{
				Entry.SourceLocation = Resolver.Resolve(Entry.OwningStructPath, Entry.PropertyName);
			}
		}

		for (FPropertyDiagnostic& Diag : Flagged)
		{
			for (const FValidatedPropertyEntry& Entry : AllFVector)
			{
				if (Entry.ClassName == Diag.ClassName && Entry.PropertyName == Diag.PropertyName)
				{
					Diag.SourceLocation = Entry.SourceLocation;
					break;
				}
			}
		}

		UE_LOG(LogValidateSpatialProperties, Display, TEXT("Source locations resolved for %d properties (%d files loaded)"),
			AllFVector.Num(), Resolver.GetFilesLoadedCount());
	}

	FString CommandletSaveDir = FPaths::ProjectSavedDir() + TEXT("Commandlets/");
	IFileManager::Get().MakeDirectory(*CommandletSaveDir);

	const FString Timestamp = MakeTimestampSuffix();
	const FString CsvPath = CommandletSaveDir / FString::Printf(TEXT("ValidateSpatialProperties_%s.csv"), *Timestamp);
	const FString HtmlPath = CommandletSaveDir / FString::Printf(TEXT("ValidateSpatialProperties_%s.html"), *Timestamp);

	WriteCsv(CsvPath, AllFVector, Flagged);
	WriteHtml(HtmlPath, AllFVector, Flagged, Duration);

	UE_LOG(LogValidateSpatialProperties, Display,
		TEXT("ValidateSpatialProperties: Scanned %d FVector (%d flagged). Duration: %.2fs"),
		AllFVector.Num(), Flagged.Num(), Duration);
	UE_LOG(LogValidateSpatialProperties, Display, TEXT("  CSV:  %s"), *CsvPath);
	UE_LOG(LogValidateSpatialProperties, Display, TEXT("  HTML: %s"), *HtmlPath);

	return 0;
}
