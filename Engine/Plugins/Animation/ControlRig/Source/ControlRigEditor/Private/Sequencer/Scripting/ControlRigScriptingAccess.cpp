// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/Scripting/ControlRigScriptingAccess.h"

#include "AssetScriptingUtils.h"
#include "ControlRigAssetReference.h"
#include "CoreGlobals.h"
#include "Misc/AssertionMacros.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "SequencerScriptingAccess.h"
#include "UObject/Stack.h"

namespace UE::ControlRigEditor::Scripting
{
	static FScopedErrorCapture* ActiveErrorCapture = nullptr;

	/** The active capture, unless a script frame has been pushed since it began (a nested script call raises to its own caller). */
	static FScopedErrorCapture* GetCapturingScope()
	{
		if (ActiveErrorCapture && ActiveErrorCapture->IsAtScopeFrame())
		{
			return ActiveErrorCapture;
		}
		return nullptr;
	}

	FScopedErrorCapture::FScopedErrorCapture()
		: Outer(ActiveErrorCapture)
		, ScriptFrame(FFrame::GetThreadLocalTopStackFrame())
	{
		check(IsInGameThread());
		ActiveErrorCapture = this;
	}

	FScopedErrorCapture::~FScopedErrorCapture()
	{
		check(ActiveErrorCapture == this);
		ActiveErrorCapture = Outer;
	}

	FString FScopedErrorCapture::GetErrors() const
	{
		return FString::Join(Errors, TEXT("\n"));
	}

	bool FScopedErrorCapture::IsAtScopeFrame() const
	{
		return IsInGameThread() && ScriptFrame == FFrame::GetThreadLocalTopStackFrame();
	}

	void RaiseError(const FString& Message)
	{
		if (FScopedErrorCapture* Capture = GetCapturingScope())
		{
			Capture->Errors.Add(Message);
			return;
		}
		UE::SequencerScripting::RaiseScriptingChannelError(Message);
	}

	void RaiseErrorIfScripted(const FString& Message)
	{
		if (IsScriptCall())
		{
			RaiseError(Message);
		}
	}

	bool IsScriptCall()
	{
		return GetCapturingScope() != nullptr || FFrame::GetThreadLocalTopStackFrame() != nullptr;
	}

	bool CheckNotNull(const UObject* Object, const TCHAR* FunctionName, const TCHAR* Message)
	{
		if (!Object)
		{
			RaiseError(FString::Printf(TEXT("%s: %s"), FunctionName, Message));
			return false;
		}
		return true;
	}

	bool CheckAccess(const UObject* Object, bool bRequireWritable, const TCHAR* FunctionName, const TCHAR* NullMessage)
	{
		if (!CheckNotNull(Object, FunctionName, NullMessage))
		{
			return false;
		}
		FString Error;
		if (!UE::SequencerScripting::IsObjectAccessibleForScripting(Object, bRequireWritable, Error))
		{
			RaiseError(FString::Printf(TEXT("%s: %s"), FunctionName, *Error));
			return false;
		}
		return true;
	}

	bool CheckAssetReference(const UObject* Referencing, const UObject* Referenced, const TCHAR* FunctionName)
	{
		return CheckAssetReferences(Referencing, MakeArrayView(&Referenced, 1), FunctionName);
	}

	bool CheckAssetReferences(const UObject* Referencing, TConstArrayView<const UObject*> Referenced, const TCHAR* FunctionName)
	{
		FString Error;
		if (!UE::SequencerScripting::IsAssetReferenceAllowedForScripting(Referencing, Referenced, Error))
		{
			RaiseError(FString::Printf(TEXT("%s: %s"), FunctionName, *Error));
			return false;
		}
		return true;
	}

	bool CheckLinkReferences(const UObject* LevelSequence, const UObject* AnimSequence, const TCHAR* FunctionName)
	{
		FString Error;
		if (!UE::SequencerScripting::IsAnimSequenceLinkAllowedForScripting(LevelSequence, AnimSequence, Error))
		{
			RaiseError(FString::Printf(TEXT("%s: %s"), FunctionName, *Error));
			return false;
		}
		return true;
	}

	const UObject* GetRigReferenceAsset(const FControlRigAssetStrongReference& Reference)
	{
		if (const UObject* EditorAsset = Reference.GetEditorAsset())
		{
			return EditorAsset;
		}
		return Reference.Get();
	}

	bool CheckNewAsset(const FString& ObjectPath, const TCHAR* FunctionName)
	{
		switch (AssetScriptingUtils::GetNewAssetAccess(ObjectPath))
		{
		case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
			RaiseError(FString::Printf(TEXT("%s: The asset path '%s' is not allowed in this editor"), FunctionName, *ObjectPath));
			return false;
		case AssetScriptingUtils::EAssetAccess::NotVisible:
			RaiseError(FString::Printf(TEXT("%s: The folder of '%s' is not visible in this editor"), FunctionName, *ObjectPath));
			return false;
		case AssetScriptingUtils::EAssetAccess::ReadOnly:
			RaiseError(FString::Printf(TEXT("%s: The folder of '%s' is not writable in this editor"), FunctionName, *ObjectPath));
			return false;
		default:
			return true;
		}
	}

	UMovieScene* CheckMovieScene(const UMovieSceneSequence* Sequence, bool bRequireWritable, const TCHAR* FunctionName)
	{
		if (!CheckAccess(Sequence, bRequireWritable, FunctionName, TEXT("The level sequence is null")))
		{
			return nullptr;
		}
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		if (!MovieScene)
		{
			RaiseError(FString::Printf(TEXT("%s: The level sequence has no movie scene"), FunctionName));
			return nullptr;
		}
		if (bRequireWritable && MovieScene->IsReadOnly())
		{
			RaiseError(FString::Printf(TEXT("%s: The level sequence is read-only"), FunctionName));
			return nullptr;
		}
		return MovieScene;
	}
}
