// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::GraphDsl
{
	class IGraphDslDomain;

	/** Domain-independent reference for forms, literals, names, comments, references, and the
	 *  revisioned editing workflow. The text is shared by every graph DSL toolset. */
	GRAPHDSL_API const FString& GetCommonGrammarDocs();

	/** Returns one domain's dialect reference, headed "# Dialect: <name>". Toolsets append it to
	 *  the common grammar returned by GetCommonGrammarDocs(). */
	GRAPHDSL_API FString DialectDocsFor(const IGraphDslDomain& Domain);
}
