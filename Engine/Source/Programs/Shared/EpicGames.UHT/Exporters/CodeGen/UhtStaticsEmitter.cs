// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Text;
using EpicGames.UHT.Types;
using EpicGames.UHT.Utils;

namespace EpicGames.UHT.Exporters.CodeGen
{
	class UhtStaticsEmitter : IDisposable
	{
		private readonly StringBuilder _builder;

		public UhtStaticsEmitter(StringBuilder builder, IUhtSingletonNameProvider provider, UhtObject obj)
		{
			_builder = builder;
			EmitMacro(provider.GetSingletonName(obj, UhtSingletonType.Statics));
		}

		public UhtStaticsEmitter(StringBuilder builder, string definition)
		{
			_builder = builder;
			EmitMacro(definition);
		}

		public void Dispose()
		{
			_builder.AppendLine("#undef UHT_STATICS");
		}

		private void EmitMacro(string definition)
		{
			_builder.AppendLine($$"""
				#ifdef UHT_STATICS
				#error UHT_STATICS already defined
				#endif
				#define UHT_STATICS {{definition}}
				""");
		}
	}
}
