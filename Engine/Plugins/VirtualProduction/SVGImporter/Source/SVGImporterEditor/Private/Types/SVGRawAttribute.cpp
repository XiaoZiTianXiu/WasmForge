// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGRawAttribute.h"
#include "SVGImporterEditorModule.h"
#include "SVGParsingUtils.h"
#include "SVGPath.h"
#include "SVGRawElement.h"

TSharedRef<FSVGRawAttribute> FSVGRawAttribute::NewSVGAttribute(const TSharedPtr<FSVGRawElement>& InParentElement, const FName& InName, const FString& InValue)
{	
	return MakeShared<FSVGRawAttribute>(FSVGRawAttribute::FPrivateToken{}
		, InParentElement.ToSharedRef(), InName, InValue.TrimStartAndEnd());
}

void FSVGRawAttribute::PrintDebugInfo() const
{
	UE_LOGF(SVGImporterEditorLog, Log, "\t Attribute name: %ls, value: %ls", *Name.ToString(), *Value);
}

float FSVGRawAttribute::AsFloat() const
{
	return FSVGParsingUtils::FloatFromString(Value);
}

FString FSVGRawAttribute::AsString() const
{
	return Value;
}

void FSVGRawAttribute::AsPoints(TArray<FVector2D>& OutPoints) const
{
	FSVGParsingUtils::PointsFromString(Value,OutPoints);
}

bool FSVGRawAttribute::AsFloatWithSuffix(const FString& InSuffix, float& OutValue) const
{
	return FSVGParsingUtils::FloatFromStringWithSuffix(Value, InSuffix, OutValue);
}

TArray<TArray<FSVGPathCommand>> FSVGRawAttribute::AsPathCommands() const
{
	return FSVGParsingUtils::ParseStringAsPathCommands(Value);
}
