// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"

#define UE_API METASOUNDEDITOR_API

struct FMetaSoundFrontendDocumentBuilder;
struct FMetasoundFrontendClass;
struct FMetasoundFrontendNode;
struct FMetasoundFrontendVertex;

namespace Metasound::Editor
{
	enum class EGraphLayoutMode : uint8
	{
		// Places drawn nodes that have no location and moves nothing else. With no drawn node placed, arranges the page.
		Unpositioned,

		// Rearranges every drawn node, discarding any manual arrangement, and refits comment boxes around their members.
		ArrangeAll,
	};

	/**
	 * Lays out the nodes the editor draws on PageID, writing node locations and comment geometry to the
	 * document. Sizes are estimated from the document, so the result is the same whether or not the asset
	 * editor is open. Does not transact or mark the asset's modify context; the caller owns both.
	 *
	 * @return IDs of the nodes given a location, or unset when the document has no graph for PageID.
	 */
	UE_API TOptional<TArray<FGuid>> LayoutPage(FMetaSoundFrontendDocumentBuilder& DocBuilder, const FGuid& PageID, EGraphLayoutMode Mode);

	/**
	 * A node's pins in the order the editor draws them: the pins a user can connect, by the class interface's
	 * sort order and then display name, followed by the rest in document order. A null Class leaves document
	 * order. The pointers are into Node.
	 */
	UE_API void GetNodeVerticesInDisplayOrder(const FMetaSoundFrontendDocumentBuilder& DocBuilder,
		const FMetasoundFrontendNode& Node, const FMetasoundFrontendClass* Class, const FGuid& PageID,
		TArray<const FMetasoundFrontendVertex*>& OutInputs, TArray<const FMetasoundFrontendVertex*>& OutOutputs);
}

#undef UE_API
