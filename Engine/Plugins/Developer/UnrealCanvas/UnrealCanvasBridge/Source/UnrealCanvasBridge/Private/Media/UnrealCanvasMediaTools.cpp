// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Media/UnrealCanvasMediaTools.h"

#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "JsonDomBuilder.h"
#include "Media/UnrealCanvasMediaJobs.h"
#include "ModelContextProtocolToolResults.h"

namespace UE::UnrealCanvasBridge::Media::Tools
{
	FJsonDomBuilder::FObject StringProperty(const TCHAR* InDescription)
	{
		FJsonDomBuilder::FObject Property;
		Property.Set(TEXT("type"), TEXT("string"));
		Property.Set(TEXT("description"), InDescription);
		return Property;
	}

	FJsonDomBuilder::FObject ObjectProperty(const TCHAR* InDescription)
	{
		FJsonDomBuilder::FObject Property;
		Property.Set(TEXT("type"), TEXT("object"));
		Property.Set(TEXT("description"), InDescription);
		return Property;
	}

	TSharedPtr<FJsonObject> JobIdSchema()
	{
		FJsonDomBuilder::FObject Properties;
		Properties.Set(TEXT("jobId"), StringProperty(TEXT("Id MediaJobStart returned.")));
		FJsonDomBuilder::FArray Required;
		Required.Add(TEXT("jobId"));
		FJsonDomBuilder::FObject Schema;
		Schema.Set(TEXT("type"), TEXT("object"));
		Schema.Set(TEXT("properties"), Properties);
		Schema.Set(TEXT("required"), Required);
		return Schema.AsJsonObject().ToSharedPtr();
	}

	/** Media jobs live on the game thread; tool calls arrive on the MCP server's. */
	void RunOnGameThread(TFunction<FModelContextProtocolToolResult()> InWork, const IModelContextProtocolTool::FResultCallback& OnComplete)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Work = MoveTemp(InWork), OnComplete](float) -> bool
		{
			OnComplete(Work());
			return false;
		}));
	}

	FModelContextProtocolToolResult StatusResult(const FString& InJobId, const FMediaJobStatus& InStatus)
	{
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("jobId"), InJobId);
		Result.Set(TEXT("state"), LexToString(InStatus.State));
		Result.Set(TEXT("progress"), InStatus.Progress);
		FJsonDomBuilder::FArray Outputs;
		for (const FString& Output : InStatus.Outputs)
		{
			Outputs.Add(Output);
		}
		Result.Set(TEXT("outputs"), Outputs);
		if (!InStatus.Error.IsEmpty())
		{
			Result.Set(TEXT("error"), InStatus.Error);
		}
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}
}

FString FUnrealCanvasMediaJobStartTool::GetDescription() const
{
	return TEXT(
		"Start a media job on the editor's transcoder, the work Unreal Canvas does without ffmpeg: transcode a video, trim "
		"it, change its frame rate, transform its picture (crop, scale, flip, rotate, place on a canvas), encode an "
		"image sequence, or extract one frame. Returns {jobId}; poll MediaJobStatus. Input is 'input' (a media file) "
		"or 'sequence' {pattern, frameRate} (frames/frame_%06d.png). Output is 'output' (a file: .mp4 writes H.264 "
		"with AAC audio, .tmv a tiled mip video, .png/.jpg/.bmp/.tga the frame at trim.start) or 'outputSequence' "
		"{dir, pattern} (one image per frame). Optional: 'transform' (Unreal Canvas's TransformPlan: crop {x,y,w,h}, "
		"layerWidth, layerHeight, flipH, flipV, rotateDeg, canvasWidth, canvasHeight, offsetX, offsetY, background "
		"black|white|transparent), 'overlay' {input (an image or video), transform (a TransformPlan with the "
		"transform's canvas, which places it), mode over|screen|add|lighten|darken|multiply|difference, opacity 0..1, "
		"end hold|loop|hide (what a video overlay shows after its last frame)}, 'trim' {start, duration} in seconds, "
		"'frameRate', 'audio' (default true: an mp4 carries the input's sound; a sound track that cannot be decoded "
		"fails the job instead of being dropped), 'audioInput' (a file to take the sound from instead), "
		"'audioTrim' {start, duration} in seconds (the part of audioInput to carry, for frames cut from a "
		"trimmed video). An 'output' ending in .wav writes the input's first audio track alone as 16-bit PCM "
		"('audioOnly' true says so explicitly), with 'trim'.");
}

TSharedPtr<FJsonObject> FUnrealCanvasMediaJobStartTool::GetInputJsonSchema() const
{
	using namespace UE::UnrealCanvasBridge::Media::Tools;
	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("input"), StringProperty(TEXT("Absolute path of the media file to read.")));
	Properties.Set(TEXT("sequence"), ObjectProperty(TEXT("Image sequence to read instead: {pattern: absolute printf-style path, frameRate: number}.")));
	Properties.Set(TEXT("output"), StringProperty(TEXT("Absolute path of the file to write; the extension picks the format.")));
	Properties.Set(TEXT("outputSequence"), ObjectProperty(TEXT("Image sequence to write instead: {dir, pattern: frame_%06d.png}.")));
	Properties.Set(TEXT("transform"), ObjectProperty(TEXT("Picture transform (Unreal Canvas's TransformPlan).")));
	Properties.Set(TEXT("overlay"), ObjectProperty(TEXT("Image or video drawn over each frame: {input, transform, mode, opacity, end}.")));
	Properties.Set(TEXT("trim"), ObjectProperty(TEXT("{start, duration} in seconds; duration 0 or absent reads to the end.")));

	FJsonDomBuilder::FObject FrameRate;
	FrameRate.Set(TEXT("type"), TEXT("number"));
	FrameRate.Set(TEXT("description"), TEXT("Output frame rate; source frames are dropped or repeated to match."));
	Properties.Set(TEXT("frameRate"), FrameRate);

	FJsonDomBuilder::FObject Audio;
	Audio.Set(TEXT("type"), TEXT("boolean"));
	Audio.Set(TEXT("description"), TEXT("Carry sound into a video output (default true)."));
	Properties.Set(TEXT("audio"), Audio);
	Properties.Set(TEXT("audioInput"), StringProperty(TEXT("Absolute path of a file to take the sound from.")));
	Properties.Set(TEXT("audioTrim"), ObjectProperty(TEXT("{start, duration} in seconds: the part of audioInput the output carries.")));
	FJsonDomBuilder::FObject AudioOnly;
	AudioOnly.Set(TEXT("type"), TEXT("boolean"));
	AudioOnly.Set(TEXT("description"), TEXT("Write only the input's first audio track, as a 16-bit PCM .wav (output must end in .wav); 'trim' applies."));
	Properties.Set(TEXT("audioOnly"), AudioOnly);

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasMediaJobStartTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::Media;
	Tools::RunOnGameThread([Params]() -> FModelContextProtocolToolResult
	{
		if (!Params.IsValid())
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing params."));
		}
		FMediaJobRequest Request;
		FString Error;
		if (!ParseMediaJobRequest(*Params, Request, Error))
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		const FString JobId = FMediaJobs::Get().Start(Request, Error);
		if (JobId.IsEmpty())
		{
			return UE::ModelContextProtocol::MakeErrorResult(Error);
		}
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("jobId"), JobId);
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}, OnComplete);
}

FString FUnrealCanvasMediaJobStatusTool::GetDescription() const
{
	return TEXT("State of a media job: {jobId, state: running|done|failed|cancelled, progress 0..1, outputs: [files], error}.");
}

TSharedPtr<FJsonObject> FUnrealCanvasMediaJobStatusTool::GetInputJsonSchema() const
{
	return UE::UnrealCanvasBridge::Media::Tools::JobIdSchema();
}

void FUnrealCanvasMediaJobStatusTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::Media;
	Tools::RunOnGameThread([Params]() -> FModelContextProtocolToolResult
	{
		FString JobId;
		if (!Params.IsValid() || !Params->TryGetStringField(TEXT("jobId"), JobId))
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("'jobId' is required."));
		}
		FMediaJobStatus Status;
		if (!FMediaJobs::Get().GetStatus(JobId, Status))
		{
			return UE::ModelContextProtocol::MakeErrorResult(FString::Printf(TEXT("No media job \"%s\"."), *JobId));
		}
		return Tools::StatusResult(JobId, Status);
	}, OnComplete);
}

FString FUnrealCanvasMediaJobCancelTool::GetDescription() const
{
	return TEXT("Stop a running media job. Returns {cancelled: true} if it was running.");
}

TSharedPtr<FJsonObject> FUnrealCanvasMediaJobCancelTool::GetInputJsonSchema() const
{
	return UE::UnrealCanvasBridge::Media::Tools::JobIdSchema();
}

void FUnrealCanvasMediaJobCancelTool::RunAsync(const FModelContextProtocolToolRequestId& /*RequestId*/, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete)
{
	using namespace UE::UnrealCanvasBridge::Media;
	Tools::RunOnGameThread([Params]() -> FModelContextProtocolToolResult
	{
		FString JobId;
		if (!Params.IsValid() || !Params->TryGetStringField(TEXT("jobId"), JobId))
		{
			return UE::ModelContextProtocol::MakeErrorResult(TEXT("'jobId' is required."));
		}
		FJsonDomBuilder::FObject Result;
		Result.Set(TEXT("cancelled"), FMediaJobs::Get().Cancel(JobId));
		return UE::ModelContextProtocol::MakeTextResult(Result.ToString());
	}, OnComplete);
}

namespace UE::UnrealCanvasBridge
{
	void AddMediaTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasMediaJobStartTool>());
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasMediaJobStatusTool>());
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasMediaJobCancelTool>());
	}
}
