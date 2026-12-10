// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVGRawElement.h"
#include "SVGImporterEditorModule.h"
#include "SVGRawAttribute.h"

TSharedRef<FSVGRawElement> FSVGRawElement::NewSVGElement(const TSharedPtr<FSVGRawElement>& InParentElement, const FName& InName, const FString& InValue)
{
	return MakeShared<FSVGRawElement>(FSVGRawElement::FPrivateToken{}, InParentElement.ToSharedRef(), InName, InValue.TrimStartAndEnd());
}

void FSVGRawElement::AddChild(const TSharedRef<FSVGRawElement>& InChild)
{
	ChildrenElements.Emplace(InChild);
}

void FSVGRawElement::AddAttribute(const TSharedRef<FSVGRawAttribute>& InAttribute)
{
	AttributesMap.Add(InAttribute->Name, InAttribute);
}

void FSVGRawElement::PrintDebugInfo()
{
	UE_LOGF(SVGImporterEditorLog, Log, "Element name: %ls, value: %ls", *Name.ToString(), *Value);

	for (const TPair<FName, TSharedPtr<FSVGRawAttribute>>& Elem : AttributesMap)
	{
		Elem.Value->PrintDebugInfo();
	}
	
	for (const TSharedPtr<FSVGRawElement>& Elem : ChildrenElements)
	{
		Elem->PrintDebugInfo();
	}
}

bool FSVGRawElement::HasAttribute(const FName& InAttributeName) const
{
	return AttributesMap.Contains(InAttributeName);
}

TSharedPtr<FSVGRawAttribute> FSVGRawElement::GetAttribute(const FName& InAttributeName)
{
	return *AttributesMap.Find(InAttributeName);
}
