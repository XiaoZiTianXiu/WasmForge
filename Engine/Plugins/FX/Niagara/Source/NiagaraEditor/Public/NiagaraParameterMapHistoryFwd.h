// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

struct FNiagaraCompilationGraphBridge;
struct FNiagaraCompilationDigestBridge;

template<typename GraphBridge>
struct TNiagaraParameterMapHistory;

template<typename GraphBridge>
class TNiagaraParameterMapHistoryBuilder;

template<typename GraphBridge>
class TNiagaraParameterMapHistoryWithMetaDataBuilder;

using FNiagaraParameterMapHistory = TNiagaraParameterMapHistory<FNiagaraCompilationGraphBridge>;
using FNiagaraParameterMapHistoryBuilder = TNiagaraParameterMapHistoryBuilder<FNiagaraCompilationGraphBridge>;
using FNiagaraParameterMapHistoryWithMetaDataBuilder = TNiagaraParameterMapHistoryWithMetaDataBuilder<FNiagaraCompilationGraphBridge>;
