// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolTool.h"

#define DECLARE_UNREALCANVAS_MCP_TOOL(ClassName, ToolName) \
	struct ClassName : public IModelContextProtocolTool \
	{ \
		virtual FString GetName() const override { return TEXT(ToolName); } \
		virtual FString GetDescription() const override; \
		virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override; \
		virtual FModelContextProtocolToolResult Run(const TSharedPtr<FJsonObject>& Params) override; \
	}

#define DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(ClassName, ToolName) \
	struct ClassName : public IModelContextProtocolTool \
	{ \
		virtual FString GetName() const override { return TEXT(ToolName); } \
		virtual FString GetDescription() const override; \
		virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override; \
		virtual void RunAsync( \
			const FModelContextProtocolToolRequestId& RequestId, \
			const TSharedPtr<FJsonObject>& Params, \
			const FResultCallback& OnComplete) override; \
	}
