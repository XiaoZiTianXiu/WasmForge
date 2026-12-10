// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using Microsoft.Extensions.Logging;
using Serilog;
using Serilog.Templates;

namespace UnrealGameSync
{
	static class Logging
	{
		public static ILoggerProvider CreateLoggerProvider(FileReference file)
		{
			Serilog.ILogger logger = new LoggerConfiguration()
				.Enrich.FromLogContext()
				.MinimumLevel.Verbose()
				.WriteTo.File(new ExpressionTemplate("[{@t:HH:mm:ss.fff} {@l:w3}] {Concat('[', Substring(SourceContext, LastIndexOf(SourceContext, '.') + 1, 14), ']'),16} {Indent}{@m}{@x}\n"), file.FullName, rollingInterval: RollingInterval.Day, rollOnFileSizeLimit: true, fileSizeLimitBytes: 20 * 1024 * 1024, retainedFileCountLimit: 10)
				.CreateLogger();

			return new Serilog.Extensions.Logging.SerilogLoggerProvider(logger, true);
		}
	}
}
