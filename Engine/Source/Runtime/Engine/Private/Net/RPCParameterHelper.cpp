// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/RPCParameterHelper.h"

#include "EngineLogs.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

namespace UE::Net::Private
{
	FAutoDestructProperty::FAutoDestructProperty(FProperty* InProp, void* InLocalParams)
		: Property(InProp)
		, LocalParameters(InLocalParams)
	{
		check(Property->HasAnyPropertyFlags(CPF_OutParm));
	}

	FAutoDestructProperty::FAutoDestructProperty(FAutoDestructProperty&& rhs)
		: Property(rhs.Property)
		, LocalParameters(rhs.LocalParameters)
	{
		rhs.Property = nullptr;
		rhs.LocalParameters = nullptr;
	}

	FAutoDestructProperty::~FAutoDestructProperty()
	{
		if (Property)
		{
			Property->DestroyValue_InContainer(LocalParameters);
		}
	}

	TArray<FAutoDestructProperty> CopyOutParametersToLocalParameters(UFunction* Function, FOutParmRec* OutParms, void* LocalParms, UObject* TargetObj)
	{
		TArray<FAutoDestructProperty> CopiedProperties;

		if (!Function->HasAnyFunctionFlags(FUNC_HasOutParms))
		{
			return CopiedProperties;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(CopyOutParametersToLocalParameters);

		// Look for CPF_OutParm's, we'll need to copy these into the local parameter memory manually
		// The receiving side will pull these back out when needed
		for (TFieldIterator<FProperty> It(Function); It && (It->PropertyFlags & (CPF_Parm | CPF_ReturnParm)) == CPF_Parm; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_OutParm))
			{
				if (OutParms == nullptr)
				{
					UE_LOGF(LogNet, Warning, "Missing OutParms. Property: %ls, Function: %ls, Actor: %ls", *It->GetName(), *GetNameSafe(Function), *GetFullNameSafe(TargetObj));
					continue;
				}

				FOutParmRec* Out = OutParms;

				checkSlow(Out);

				while (Out->Property != *It)
				{
					Out = Out->NextOutParm;
					checkSlow(Out);
				}

				void* Dest = It->ContainerPtrToValuePtr<void>(LocalParms);

				const int32 CopySize = It->GetElementSize() * It->ArrayDim;

				check(((uint8*)Dest - (uint8*)LocalParms) + CopySize <= Function->ParmsSize);

				It->InitializeValue(Dest);
				It->CopyCompleteValue(Dest, Out->PropAddr);

				CopiedProperties.Emplace(*It, LocalParms);
			}
		}

		return CopiedProperties;
	}

} // namespace UE::Net::Private
