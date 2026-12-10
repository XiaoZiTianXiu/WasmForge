// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BuildStorageToolParametersBuilder.h"

#include "CoreGlobals.h"
#include "BuildStorageTool.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigContext.h"
#include "Misc/StringOutputDevice.h"

FBuildStorageToolParametersBuilder::FBuildStorageToolParametersBuilder()
{
	
}

FBuildStorageToolParameters FBuildStorageToolParametersBuilder::Build()
{	
	FString IniFilename = TEXT("Engine");
	BuildStorageToolConfig = GConfig->FindConfigFile(IniFilename);

	FBuildStorageToolParameters Parameters;
	Parameters.GeneralParameters = BuildGeneralParameters();
	return Parameters;
}

FGeneralParameters FBuildStorageToolParametersBuilder::BuildGeneralParameters()
{
	const FConfigSection* Section = BuildStorageToolConfig->FindSection(TEXT("BuildStorageTool.General"));
	FGeneralParameters Output;

	if(Section != nullptr)
	{
		FStringOutputDevice Errors;
		FGeneralParameters::StaticStruct()->ImportText(*SectionToText(*Section), &Output, nullptr, 0, &Errors, FGeneralParameters::StaticStruct()->GetName());

		if(!Errors.IsEmpty())
		{
			// TODO: Do we want to do more then just log a error here?
			UE_LOGF(LogBuildStorageTool, Error, "Error loading parameter file %ls", *Errors);
		}
	}

	// FailureSupportMessage is read directly rather than through the SectionToText/ImportText
	// round-trip above: that path re-quotes scalar values without re-escaping embedded quotes,
	// which truncates any value containing a '"' (e.g. rich-text <a href="..."> markup) and can
	// corrupt sibling keys in the same section. GetString returns the value already unescaped by
	// the ini parser, so it is read from its own section to keep it off the ImportText path.
	BuildStorageToolConfig->GetString(TEXT("BuildStorageTool.UI"), TEXT("FailureSupportMessage"), Output.FailureSupportMessage);

	return Output;
}

FString FBuildStorageToolParametersBuilder::SectionToText(const FConfigSection& InSection) const
{
	TArray<FString> lines;
	for(const TPair<FName, FConfigValue>& Item : InSection.Array())
	{
		FString Value = Item.Value.GetValue();

		// If it's an array/map/struct, we only need to quote the key, otherwise quote key and value
		if((Value.IsNumeric() && !Value.Equals(TEXT("-"))) || (Value.StartsWith(TEXT("(")) && Value.EndsWith(TEXT(")")) && !Item.Key.ToString().Contains(TEXT("Regex"), ESearchCase::IgnoreCase)))
		{
			lines.Add(FString::Printf(TEXT("\"%s\"=%s"), *Item.Key.ToString(), *Item.Value.GetValue()));
		}
		else
		{
			lines.Add(FString::Printf(TEXT("\"%s\"=\"%s\""), *Item.Key.ToString(), *Item.Value.GetValue()));
		}
	}

	FString FinalText = TEXT("(") + FString::Join(lines, TEXT(",")) + TEXT(")");
	return FinalText;
}

