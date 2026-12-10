// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/NiagaraHLSLSyntaxHighlighter.h"
#include "NiagaraEditorStyle.h"
#include "Framework/Text/SlateTextRun.h"

TSharedRef<FNiagaraHLSLSyntaxHighlighter> FNiagaraHLSLSyntaxHighlighter::Create(const FSyntaxTextStyle& InSyntaxTextStyle)
{
	return MakeShareable(new FNiagaraHLSLSyntaxHighlighter(CreateTokenizer(), InSyntaxTextStyle));
}

FNiagaraHLSLSyntaxHighlighter::FSyntaxTextStyle FNiagaraHLSLSyntaxHighlighter::GetSyntaxTextStyle()
{
	return FSyntaxTextStyle( FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.Normal"),
			FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.Operator"),
			FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.Keyword"),
			FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.String"),
			FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.Number"),
			FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.Comment"),
			FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.PreProcessorKeyword"),
			FNiagaraEditorStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.HLSL.Error"));
}


FNiagaraHLSLSyntaxHighlighter::FNiagaraHLSLSyntaxHighlighter(TSharedPtr<ISyntaxTokenizer> InTokenizer, const FSyntaxTextStyle& InSyntaxTextStyle) :
	FHLSLSyntaxHighlighterMarshaller(MoveTemp(InTokenizer), InSyntaxTextStyle)
{
}
