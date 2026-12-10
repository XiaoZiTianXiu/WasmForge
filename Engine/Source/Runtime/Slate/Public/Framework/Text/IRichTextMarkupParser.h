// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "SlateGlobals.h"
#include "Framework/Text/ITextDecorator.h"

#if WITH_FANCY_TEXT

/**
 */
class IRichTextMarkupParser
{
public:

	/**
	 * Virtual destructor
	 */
	virtual ~IRichTextMarkupParser() = default;

	/**
	 * Processes the provided Input string producing a set of FTextLineParseResults and a output string stripped of any markup.
	 */
	virtual void Process(TArray<FTextLineParseResults>& Results, const FString& Input, FString& Output) = 0;

};


#endif //WITH_FANCY_TEXT
