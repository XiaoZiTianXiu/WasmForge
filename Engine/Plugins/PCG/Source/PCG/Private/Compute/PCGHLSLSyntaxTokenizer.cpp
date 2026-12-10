// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compute/PCGHLSLSyntaxTokenizer.h"

#if WITH_EDITOR

FPCGHLSLSyntaxTokenizer::FPCGHLSLSyntaxTokenizer(const FPCGSyntaxTokenizerParams& InParams)
	: FHlslSyntaxTokenizer()
{
	Keywords.Append(InParams.AdditionalKeywords);
}

#endif // WITH_EDITOR
