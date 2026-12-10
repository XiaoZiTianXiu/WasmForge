// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolTool.h"
#include "UObject/GCObject.h"

namespace UE::ModelContextProtocol::Private
{
	extern int32 NumUnfinishedToolInvocations;

	// Tool registration can change while an invocation still owns UObject references.
	class FToolInvocation : public FGCObject
	{
	public:
		explicit FToolInvocation(const TSharedPtr<IModelContextProtocolTool>& InTool) : Tool(InTool)
		{
			check(IsInGameThread());
			++NumUnfinishedToolInvocations;
		}

		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			Tool->AddReferencedObjects(Collector);
		}

		virtual FString GetReferencerName() const override { return TEXT("MCP tool invocation"); }

		void Complete()
		{
			if (!Tool.IsValid())
			{
				return;
			}
			check(IsInGameThread());
			// Retained callback copies can be destroyed on workers, where unregistering during GC is unsafe.
			UnregisterGCObject();
			Tool.Reset();
			--NumUnfinishedToolInvocations;
		}

	private:
		TSharedPtr<IModelContextProtocolTool> Tool;
	};
}
