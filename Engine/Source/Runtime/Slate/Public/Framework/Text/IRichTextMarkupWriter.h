// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "SlateGlobals.h"
#include "Framework/Text/IRun.h"

#if WITH_FANCY_TEXT

/**
 */
class IRichTextMarkupWriter
{
public:

	/** A single run in a rich-text line, contains the meta-information that was parsed out of it, as well as the lexical contents of the run */
	struct FRichTextRun
	{
		FRichTextRun(const FRunInfo& InInfo, FString InText)
			: Info(InInfo)
			, Text(MoveTemp(InText))
		{
		}

		FRunInfo Info;
		FString Text;
	};

	/** A single line in a rich-text document, comprising of a number of styled runs */
	struct FRichTextLine
	{
		TArray<FRichTextRun> Runs;
	};

	/**
	 * Virtual destructor
	 */
	virtual ~IRichTextMarkupWriter() = default;

	/**
	 * Write the provided array of line and run info, producing an output string containing the markup needed to persist the run layouts
	 */
	virtual void Write(const TArray<FRichTextLine>& InLines, FString& Output) = 0;

};

#endif //WITH_FANCY_TEXT
