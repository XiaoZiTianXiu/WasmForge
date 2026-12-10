// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "CodeBlock.generated.h"

/// Language a CodeBlock's content is written in.
UENUM(BlueprintType)
enum class ECodeBlockLanguage : uint8
{
	Unspecified,
	Cpp UMETA(DisplayName = "C++"),
	Verse,
	Python,
	Markdown,
	HTML,
	CSS,
	JavaScript,
	TypeScript,
};

/// A block of code.
///
/// Shared parameter struct for tool call signatures. Tools that accept source
/// code take it as a CodeBlock, so tools with the same kind of parameter
/// present it the same way (and the frontend can render it consistently).
USTRUCT(BlueprintType)
struct FCodeBlock
{
	GENERATED_BODY()
public:
	/// The source text of the code block.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Code")
	FString Content;

	/// The language the content is written in.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Code")
	ECodeBlockLanguage Language = ECodeBlockLanguage::Unspecified;
};
