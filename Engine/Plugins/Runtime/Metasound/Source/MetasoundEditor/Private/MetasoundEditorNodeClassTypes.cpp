// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundEditorNodeClassTypes.h"

#include "MetasoundEditorLiteralValue.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendLiteral.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MetasoundEditorNodeClassTypes)

namespace Metasound::Editor::NodeClassTypesPrivate
{
	// Accessors, not Metadata.Description: native classes keep vertex text in transient twins, so a
	// direct read is empty for engine C++ nodes.
	static FMetaSoundNodeClassPin ProjectClassVertex(const FMetasoundFrontendClassVertex& Vertex)
	{
		FMetaSoundNodeClassPin Pin;
		Pin.Name = Vertex.Name;
		Pin.TypeName = Vertex.TypeName;
		Pin.Description = Vertex.Metadata.GetDescription().ToString();
		Pin.AccessType = Vertex.AccessType;
		return Pin;
	}

	/** Empty when none. Not page-scoped: only a graph's own inputs carry paged defaults. */
	static FString FindClassVertexDefault(const FMetasoundFrontendClassInput& Input)
	{
		const FMetasoundFrontendLiteral* Literal = Input.FindConstDefault(Metasound::Frontend::DefaultPageID);
		return Literal ? Metasound::Editor::FormatLiteralValue(*Literal) : FString();
	}
}

FMetaSoundNodeClassPins::FMetaSoundNodeClassPins(const FMetasoundFrontendClassInterface& InInterface)
{
	using namespace Metasound::Editor::NodeClassTypesPrivate;

	Inputs.Reserve(InInterface.Inputs.Num());
	for (const FMetasoundFrontendClassInput& Input : InInterface.Inputs)
	{
		FMetaSoundNodeClassPin Pin = ProjectClassVertex(Input);
		Pin.Default = FindClassVertexDefault(Input);
		Inputs.Add(MoveTemp(Pin));
	}

	Outputs.Reserve(InInterface.Outputs.Num());
	for (const FMetasoundFrontendClassOutput& Output : InInterface.Outputs)
	{
		Outputs.Add(ProjectClassVertex(Output));
	}
}
