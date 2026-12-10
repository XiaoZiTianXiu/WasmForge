// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WindowShare/UnrealCanvasWindowShareTools.h"

#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "JsonDomBuilder.h"
#include "Misc/Optional.h"
#include "ModelContextProtocolToolResults.h"
#include "WindowShare/UnrealCanvasWindowShare.h"

namespace UE::UnrealCanvasBridge::WindowShare::Tools
{
	static FJsonDomBuilder::FObject TypedProperty(const TCHAR* InType, const TCHAR* InDescription)
	{
		FJsonDomBuilder::FObject Property;
		Property.Set(TEXT("type"), InType);
		Property.Set(TEXT("description"), InDescription);
		return Property;
	}

	static FJsonDomBuilder::FObject WindowIdProperty()
	{
		return TypedProperty(TEXT("string"), TEXT("The windowId OpenAssetEditorInCard returned."));
	}

	static TSharedPtr<FJsonObject> MakeSchema(const FJsonDomBuilder::FObject& InProperties, std::initializer_list<const TCHAR*> InRequired)
	{
		FJsonDomBuilder::FArray Required;
		for (const TCHAR* Name : InRequired)
		{
			Required.Add(Name);
		}
		FJsonDomBuilder::FObject Schema;
		Schema.Set(TEXT("type"), TEXT("object"));
		Schema.Set(TEXT("properties"), InProperties);
		Schema.Set(TEXT("required"), Required);
		return Schema.AsJsonObject().ToSharedPtr();
	}

	/** Shares live on the game thread; tool calls arrive on the MCP server's. */
	static void RunOnGameThread(TFunction<FModelContextProtocolToolResult()> InWork, const IModelContextProtocolTool::FResultCallback& OnComplete)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Work = MoveTemp(InWork), OnComplete](float) -> bool
		{
			OnComplete(Work());
			return false;
		}));
	}

	/** The windowId field, as the decimal string the tools return or, leniently, as a number. */
	static bool ParseWindowId(const TSharedPtr<FJsonObject>& Params, uint32& OutWindowId, FString& OutError)
	{
		FString Text;
		double Number = 0.0;
		uint64 Value = 0;
		if (Params.IsValid() && Params->TryGetStringField(TEXT("windowId"), Text))
		{
			Text.TrimStartAndEndInline();
			const bool bDigitsOnly = !Text.IsEmpty() && Text.Len() <= 10 && !Text.Contains(TEXT(".")) && !Text.Contains(TEXT("-"))
				&& !Text.Contains(TEXT("+")) && Text.IsNumeric();
			if (bDigitsOnly)
			{
				LexFromString(Value, *Text);
			}
		}
		else if (Params.IsValid() && Params->TryGetNumberField(TEXT("windowId"), Number) && FMath::IsFinite(Number) && Number >= 1.0
			&& Number <= MAX_uint32)
		{
			Value = static_cast<uint64>(Number);
		}
		if (Value == 0 || Value > MAX_uint32)
		{
			OutError = TEXT("Say which window: windowId is the id OpenAssetEditorInCard returned.");
			return false;
		}
		OutWindowId = static_cast<uint32>(Value);
		return true;
	}

	/** A positive pixel count, rounded. */
	static bool ParseExtent(const TSharedPtr<FJsonObject>& Params, const TCHAR* Field, int32& OutValue, FString& OutError)
	{
		double Number = 0.0;
		if (!Params.IsValid() || !Params->TryGetNumberField(Field, Number) || !FMath::IsFinite(Number) || Number < 1.0 || Number > 65536.0)
		{
			OutError = FString::Printf(TEXT("Give the card's %s in pixels, a whole number above 0."), Field);
			return false;
		}
		OutValue = FMath::RoundToInt32(Number);
		return true;
	}

	static bool ParseDpi(const TSharedPtr<FJsonObject>& Params, TOptional<float>& OutDpi, FString& OutError)
	{
		double Number = 0.0;
		const TSharedPtr<FJsonValue> Value = Params.IsValid() ? Params->TryGetField(TEXT("dpi")) : nullptr;
		if (!Value.IsValid() || Value->IsNull())
		{
			return true;
		}
		if (!Value->TryGetNumber(Number) || !FMath::IsFinite(Number) || Number <= 0.0)
		{
			OutError = TEXT("dpi is the card's device pixel ratio, a number above 0 such as 1, 1.5 or 2.");
			return false;
		}
		OutDpi = static_cast<float>(Number);
		return true;
	}

	static FString WindowIdString(uint32 WindowId)
	{
		return FString::Printf(TEXT("%u"), WindowId);
	}
}

FString FUnrealCanvasOpenAssetEditorInCardTool::GetDescription() const
{
	return TEXT(
		"Open an asset's editor (an IK Retargeter, IK Rig, material, Blueprint, ...) in a window of its own, to show "
		"and use it live in an Unreal Canvas card. Only in an editor running in the background (offscreen). The window "
		"is width x height pixels, which is the size of the frames; dpi scales the UI inside (the card's "
		"devicePixelRatio). Returns {windowId, port, width, height, title}: frames of the window and input to it go "
		"over the window stream on port (127.0.0.1), selected by windowId. An asset already open in a card keeps its "
		"window, resized to this request. Asset editors that open inside the level editor (Sequencer) cannot be "
		"shown in a card.");
}

TSharedPtr<FJsonObject> FUnrealCanvasOpenAssetEditorInCardTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::WindowShare::Tools;
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("assetPath"), TypedProperty(TEXT("string"), TEXT("The asset to open: an object path (/Game/Folder/Asset.Asset) or a package path (/Game/Folder/Asset).")));
	Properties.Set(TEXT("width"), TypedProperty(TEXT("integer"), TEXT("The card's width in device pixels (320 to 2048).")));
	Properties.Set(TEXT("height"), TypedProperty(TEXT("integer"), TEXT("The card's height in device pixels (240 to 2048).")));
	Properties.Set(TEXT("dpi"), TypedProperty(TEXT("number"), TEXT("Device pixels per layout pixel of the UI inside (0.5 to 4; default 1).")));
	return MakeSchema(Properties, {TEXT("assetPath"), TEXT("width"), TEXT("height")});
}

void FUnrealCanvasOpenAssetEditorInCardTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	Tools::RunOnGameThread([Params]() -> FModelContextProtocolToolResult
	{
		FString AssetPath;
		if (!Params.IsValid() || !Params->TryGetStringField(TEXT("assetPath"), AssetPath) || AssetPath.TrimStartAndEnd().IsEmpty())
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("Say which asset to open: assetPath, such as /Game/Folder/Asset."));
		}
		int32 Width = 0;
		int32 Height = 0;
		TOptional<float> Dpi;
		FString Error;
		if (!Tools::ParseExtent(Params, TEXT("width"), Width, Error) || !Tools::ParseExtent(Params, TEXT("height"), Height, Error)
			|| !Tools::ParseDpi(Params, Dpi, Error))
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		FShareInfo Share;
		if (!OpenShare(AssetPath, Width, Height, Dpi.Get(1.0f), Share, Error))
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("windowId"), Tools::WindowIdString(Share.WindowId));
		Result.Set(TEXT("port"), GetStreamPort());
		Result.Set(TEXT("width"), Share.Width);
		Result.Set(TEXT("height"), Share.Height);
		Result.Set(TEXT("title"), Share.Title);
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}, OnComplete);
}

FString FUnrealCanvasResizeSharedWindowTool::GetDescription() const
{
	return TEXT(
		"Resize a window OpenAssetEditorInCard opened, to follow its card. Width and height are device pixels; dpi, "
		"when given, rescales the UI inside. Returns the window's {width, height} after the resize, clamped to "
		"320-2048 x 240-2048; frames take that size from the next one drawn.");
}

TSharedPtr<FJsonObject> FUnrealCanvasResizeSharedWindowTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::WindowShare::Tools;
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("windowId"), WindowIdProperty());
	Properties.Set(TEXT("width"), TypedProperty(TEXT("integer"), TEXT("The card's width in device pixels.")));
	Properties.Set(TEXT("height"), TypedProperty(TEXT("integer"), TEXT("The card's height in device pixels.")));
	Properties.Set(TEXT("dpi"), TypedProperty(TEXT("number"), TEXT("Optional: device pixels per layout pixel of the UI inside.")));
	return MakeSchema(Properties, {TEXT("windowId"), TEXT("width"), TEXT("height")});
}

void FUnrealCanvasResizeSharedWindowTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	Tools::RunOnGameThread([Params]() -> FModelContextProtocolToolResult
	{
		uint32 WindowId = 0;
		int32 Width = 0;
		int32 Height = 0;
		TOptional<float> Dpi;
		FString Error;
		if (!Tools::ParseWindowId(Params, WindowId, Error) || !Tools::ParseExtent(Params, TEXT("width"), Width, Error)
			|| !Tools::ParseExtent(Params, TEXT("height"), Height, Error) || !Tools::ParseDpi(Params, Dpi, Error))
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		FShareInfo Share;
		if (!ResizeShare(WindowId, Width, Height, Dpi, Share, Error))
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("width"), Share.Width);
		Result.Set(TEXT("height"), Share.Height);
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}, OnComplete);
}

FString FUnrealCanvasCloseSharedWindowTool::GetDescription() const
{
	return TEXT(
		"Close a window OpenAssetEditorInCard opened, and the asset editor in it. Returns {closed, kept, unsaved}: "
		"closed is false when the window had closed already, or when kept is true: the asset editor asks about changes "
		"before it closes (a material's changes not applied yet), so it and its window stay open, and opening the "
		"asset in a card again shows them. unsaved says the asset had changes that were not saved, which stay in the "
		"editor's memory (opening the asset again shows them) until saved or the editor quits. Clients reading a "
		"closed window's frames get its closed block.");
}

TSharedPtr<FJsonObject> FUnrealCanvasCloseSharedWindowTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::WindowShare::Tools;
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("windowId"), WindowIdProperty());
	return MakeSchema(Properties, {TEXT("windowId")});
}

void FUnrealCanvasCloseSharedWindowTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	Tools::RunOnGameThread([Params]() -> FModelContextProtocolToolResult
	{
		uint32 WindowId = 0;
		FString Error;
		if (!Tools::ParseWindowId(Params, WindowId, Error))
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		bool bUnsaved = false;
		bool bKept = false;
		const bool bClosed = CloseShare(WindowId, bUnsaved, bKept);
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("closed"), bClosed);
		Result.Set(TEXT("kept"), bKept);
		Result.Set(TEXT("unsaved"), bUnsaved);
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}, OnComplete);
}

FString FUnrealCanvasListSharedWindowsTool::GetDescription() const
{
	return TEXT(
		"The windows OpenAssetEditorInCard has open: {port, windows: [{windowId, assetPath, title, width, height}]}. "
		"port is the window stream's, 0 while no window has been opened.");
}

TSharedPtr<FJsonObject> FUnrealCanvasListSharedWindowsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), FJsonDomBuilder::FObject());
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasListSharedWindowsTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& /*Params*/, const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::WindowShare;
	Tools::RunOnGameThread([]() -> FModelContextProtocolToolResult
	{
		FJsonDomBuilder::FArray Windows;
		for (const FShareInfo& Share : ListShares())
		{
			FJsonDomBuilder::FObject Window;
			Window.Set(TEXT("windowId"), Tools::WindowIdString(Share.WindowId));
			Window.Set(TEXT("assetPath"), Share.AssetPath);
			Window.Set(TEXT("title"), Share.Title);
			Window.Set(TEXT("width"), Share.Width);
			Window.Set(TEXT("height"), Share.Height);
			Windows.Add(Window);
		}
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("port"), GetStreamPort());
		Result.Set(TEXT("windows"), Windows);
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}, OnComplete);
}

namespace UE::UnrealCanvasBridge
{
	void AddWindowShareTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasOpenAssetEditorInCardTool>());
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasResizeSharedWindowTool>());
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasCloseSharedWindowTool>());
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasListSharedWindowsTool>());
	}
}
