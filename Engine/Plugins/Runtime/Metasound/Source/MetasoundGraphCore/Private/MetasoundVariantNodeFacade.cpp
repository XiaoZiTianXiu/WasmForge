// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundVariantNodeFacade.h"

#include "Logging/LogMacros.h"
#include "MetasoundLog.h"
#include "MetasoundNodeInterface.h"
#include "MetasoundVertex.h"
#include "Misc/AssertionMacros.h"

namespace Metasound
{
	namespace VariantNodeFacadePrivate
	{
		FVariantVertexLocation FindFirstVariantVertex(const FClassInterface& InClassInterface)
		{
			FVariantVertexLocation Result;

			TConstArrayView<FVariantDescription> Variants = InClassInterface.GetVariantDescriptions();
			if (Variants.IsEmpty())
			{
				return Result;
			}

			const FName FirstVariantName = Variants[0].VariantName;

			// Use the default-configured vertex interface as a stable iteration
			// source — its vertex names are the canonical class-interface names
			// that FindVariantDescriptionFor* expects.
			const FVertexInterface DefaultInterface = InClassInterface.CreateVertexInterface();

			for (const FInputDataVertex& Vertex : DefaultInterface.GetInputInterface())
			{
				if (const FVariantDescription* Desc = InClassInterface.FindVariantDescriptionForInput(Vertex.VertexName))
				{
					if (Desc->VariantName == FirstVariantName)
					{
						Result.VertexName = Vertex.VertexName;
						Result.bIsInput = true;
						Result.bIsValid = true;
						return Result;
					}
				}
			}

			for (const FOutputDataVertex& Vertex : DefaultInterface.GetOutputInterface())
			{
				if (const FVariantDescription* Desc = InClassInterface.FindVariantDescriptionForOutput(Vertex.VertexName))
				{
					if (Desc->VariantName == FirstVariantName)
					{
						Result.VertexName = Vertex.VertexName;
						Result.bIsInput = false;
						Result.bIsValid = true;
						return Result;
					}
				}
			}

			return Result;
		}

		FName ReadInstanceVariantType(
			const FVariantVertexLocation& Location,
			const FVertexInterface& InInstanceInterface)
		{
			if (!Location.bIsValid)
			{
				return NAME_None;
			}

			FName DataTypeName = NAME_None;
			if (Location.bIsInput)
			{
				if (const FInputDataVertex* Vertex = InInstanceInterface.GetInputInterface().Find(Location.VertexName))
				{
					DataTypeName = Vertex->DataTypeName;
				}
			}
			else
			{
				if (const FOutputDataVertex* Vertex = InInstanceInterface.GetOutputInterface().Find(Location.VertexName))
				{
					DataTypeName = Vertex->DataTypeName;
				}
			}

			return (DataTypeName == GVariantDataTypeName) ? FName(NAME_None) : DataTypeName;
		}

		void LogUnboundVariantFallback(const FNodeClassMetadata& InMetadata, FName InFallbackType)
		{
			UE_LOG(LogMetaSound, Verbose,
				TEXT("TVariantNodeFacade for '%s': no variant data type bound on the instance interface; falling back to first-declared type '%s'."),
				*InMetadata.ClassName.ToString(),
				*InFallbackType.ToString());
		}

		void LogVariantTypeNotInList(const FNodeClassMetadata& InMetadata, FName InChosenType)
		{
			UE_LOG(LogMetaSound, Warning,
				TEXT("TVariantNodeFacade for '%s': bound variant data type '%s' is not in the facade's declared variant list; returning null operator."),
				*InMetadata.ClassName.ToString(),
				*InChosenType.ToString());
		}

#if DO_CHECK
		void EnsureVariantTypesMatchClassInterfaceImpl(
			const FNodeClassMetadata& InMetadata,
			TArrayView<const FName> InTemplateTypes)
		{
			TConstArrayView<FVariantDescription> Variants = InMetadata.DefaultInterface.GetVariantDescriptions();
			if (!ensureMsgf(!Variants.IsEmpty(),
				TEXT("TVariantNodeFacade attached to class '%s' whose FClassInterface declares no variants. "
				     "Use FNodeFacade / TNodeFacade<T> for non-variant nodes."),
				*InMetadata.ClassName.ToString()))
			{
				return;
			}

			ensureMsgf(Variants.Num() == 1,
				TEXT("TVariantNodeFacade for '%s': class interface declares %d variants but the facade is single-variant. "
				     "Only the first variant is dispatched on; the others are silently ignored. "
				     "Multi-variant dispatch is not supported in this facade."),
				*InMetadata.ClassName.ToString(),
				Variants.Num());

			const TArray<FName>& InterfaceTypes = Variants[0].DataTypes;

			if (!ensureMsgf(InterfaceTypes.Num() == InTemplateTypes.Num(),
				TEXT("TVariantNodeFacade for '%s': class interface declares %d variant types but FVariantTypes carries %d."),
				*InMetadata.ClassName.ToString(),
				InterfaceTypes.Num(),
				InTemplateTypes.Num()))
			{
				return;
			}

			// Slot 0 must match: it's the default used when no variant is selected.
			ensureMsgf(InterfaceTypes[0] == InTemplateTypes[0],
				TEXT("TVariantNodeFacade for '%s': slot 0 mismatch — class interface declares '%s', FVariantTypes declares '%s'. "
				     "Slot 0 is the default type used when no variant has been selected."),
				*InMetadata.ClassName.ToString(),
				*InterfaceTypes[0].ToString(),
				*InTemplateTypes[0].ToString());

			// Remaining slots only require set equality (dispatch matches by name).
			for (int32 Index = 1; Index < InTemplateTypes.Num(); ++Index)
			{
				ensureMsgf(InterfaceTypes.Contains(InTemplateTypes[Index]),
					TEXT("TVariantNodeFacade for '%s': FVariantTypes declares '%s' but the class interface's variant does not list it. "
					     "Every type in FVariantTypes must appear in the class interface's variant declaration."),
					*InMetadata.ClassName.ToString(),
					*InTemplateTypes[Index].ToString());
			}
		}
#endif // DO_CHECK
	}
}
