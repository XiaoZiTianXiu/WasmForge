// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net.Mime;
using Microsoft.AspNetCore.Mvc;

namespace HordeServer.Utilities
{
	/// <summary>
	/// Class to return a file stream without the "content-disposition: attachment" header
	/// </summary>
	public class InlineFileStreamResult : FileStreamResult
	{
		/// <summary>
		/// The suggested download filename
		/// </summary>
		readonly string _fileName;

		/// <summary>
		/// Constructor
		/// </summary>
		public InlineFileStreamResult(System.IO.Stream stream, string mimeType, string fileName)
			: base(stream, mimeType)
		{
			_fileName = fileName;
		}

		/// <inheritdoc/>
		public override Task ExecuteResultAsync(ActionContext context)
		{
			ContentDisposition contentDisposition = new ContentDisposition();
			contentDisposition.Inline = true;
			contentDisposition.FileName = _fileName;
			context.HttpContext.Response.Headers["Content-Disposition"] = contentDisposition.ToString();

			return base.ExecuteResultAsync(context);
		}
	}
}
