// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
package com.epicgames.unreal;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.graphics.Bitmap;
import android.graphics.Bitmap.Config;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.hardware.HardwareBuffer;
import android.opengl.GLES20;
import android.util.AttributeSet;
import android.util.Log;
import android.os.SystemClock;
import android.os.Message;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.ConsoleMessage;
import android.webkit.JsResult;
import android.webkit.JsPromptResult;
import android.webkit.WebBackForwardList;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import androidx.webkit.WebSettingsCompat;
import androidx.webkit.WebViewCompat;
import androidx.webkit.WebViewFeature;
import java.io.ByteArrayInputStream;


// Simple layout to apply absolute positioning for the WebView
class WebViewPositionLayout extends ViewGroup
{
	public WebViewPositionLayout(Context context, WebViewControl inWebViewControl)
	{
        super(context);
		webViewControl = inWebViewControl;
	}

	@Override
	protected void onLayout(boolean changed, int left, int top, int right, int bottom)
	{
		webViewControl.webView.layout(webViewControl.curX,webViewControl.curY,webViewControl.curX+webViewControl.curW,webViewControl.curY+webViewControl.curH);
		if (webViewControl.closeButton != null)
		{
			webViewControl.closeButton.layout(webViewControl.curX,webViewControl.curY,webViewControl.curX+webViewControl.curW,webViewControl.curY+webViewControl.curH);
		}
	}

	private WebViewControl webViewControl;
}

// Wrapper for the layout and WebView for the C++ to call
class WebViewControl
{

	private static int initialWidth = 500;
	private static int initialHeight = 500;
	private static final String TAG = "WebViewControl";

	private boolean SwizzlePixels = true;
	private boolean VulkanRenderer = false;
	private volatile boolean WaitOnBitmapRender = false;
	
	private static final int CAPTURE_MODE_INVALID = 0;
	private static final int CAPTURE_MODE_BITMAP_COPY = 1;
	private static final int CAPTURE_MODE_SURFACE_TEXTURE_COPY = 2;
	private static final int CAPTURE_MODE_HARDWARE_BUFFER_COPY = 3;

	private int captureMode = CAPTURE_MODE_INVALID;

	private static final int ImageReaderQueueLength = 16;
	private BitmapRenderer.UpdateParam updateParam = new BitmapRenderer.UpdateParam();

	private Bitmap TargetBitmap = null;
	private Canvas TargetCanvas = null;
	private java.nio.Buffer TargetBitmapFrameData = null;


	private BitmapRenderer mBitmapRenderer = null;
	private OESTextureRenderer mOESTextureRenderer = null;

	public class FrameUpdateInfo 
	{
		public java.nio.Buffer Buffer;
		public Bitmap Bitmap;
		public boolean FrameReady;
		public boolean RegionChanged;
		public float UScale;
		public float UOffset;
		public float VScale;
		public float VOffset;
	}

	public WebViewControl(long inNativePtr, int width, int height, boolean swizzlePixels, boolean vulkanRenderer, final boolean bEnableRemoteDebugging, final boolean bUseTransparency, final boolean bEnableDomStorage, final int inCaptureMode, final String userAgentApplication, boolean bEnableFloatingCloseButton, final boolean bEnablePaymentRequest)
	{
		final WebViewControl w = this;

		initialWidth = width;
		initialHeight = height;
		SwizzlePixels = swizzlePixels;
		VulkanRenderer = vulkanRenderer;
		WaitOnBitmapRender = false;
		captureMode = inCaptureMode;

		nativePtr = inNativePtr;

		if (captureMode == CAPTURE_MODE_BITMAP_COPY)
		{
			TargetBitmap = Bitmap.createBitmap(initialWidth, initialHeight, Config.ARGB_8888);
			TargetCanvas = new Canvas(TargetBitmap);
		}
		else
		{
			TargetBitmap = null;
			TargetCanvas = null;
		}

		//GameActivity.Log.debug("WebViewControl width=" + width + ", height=" + height);

		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				WebView.setWebContentsDebuggingEnabled(bEnableRemoteDebugging && !GameActivity.IS_SHIPPING_CONFIG);
				
				// create the WebView
				webView = new GLWebView(GameActivity.Get());
				webView.setWebViewClient(new ViewClient());
				webView.setWebChromeClient(new ChromeClient());

				// Expose the active WebView provider's package + version in the UA so the server
				// can detect unsupported WebView versions and adjust page behavior accordingly.
				String UserAgent = WebSettings.getDefaultUserAgent(GameActivity.Get()) + " " + userAgentApplication;
				PackageInfo webViewPackage = WebViewCompat.getCurrentWebViewPackage(GameActivity.Get());
				if (webViewPackage != null && webViewPackage.versionName != null)
				{
					UserAgent += " AndroidSystemWebView/" + webViewPackage.versionName;
				}

				webView.getSettings().setUserAgentString(UserAgent);
				webView.getSettings().setJavaScriptEnabled(true);
				webView.getSettings().setJavaScriptCanOpenWindowsAutomatically(true);
				webView.getSettings().setAllowFileAccess( true );
				webView.getSettings().setAllowContentAccess( true );
				webView.getSettings().setAllowFileAccessFromFileURLs(true);
				webView.getSettings().setAllowUniversalAccessFromFileURLs(true);
				webView.getSettings().setSupportMultipleWindows(true);
				webView.getSettings().setDomStorageEnabled(bEnableDomStorage);
				webView.getSettings().setMixedContentMode(WebSettings.MIXED_CONTENT_ALWAYS_ALLOW);

				webView.getSettings().setCacheMode( WebSettings.LOAD_DEFAULT );
				webView.getSettings().setLoadWithOverviewMode(true);
				webView.getSettings().setUseWideViewPort(true);

				// Enable the W3C PaymentRequest API in this WebView (requires WebView 137+).
				if (bEnablePaymentRequest && WebViewFeature.isFeatureSupported(WebViewFeature.PAYMENT_REQUEST))
				{
					WebSettingsCompat.setPaymentRequestEnabled(webView.getSettings(), true);
				}

				//3D is the default if not using Bitmap
				webView.SetBitmapDraw(TargetCanvas);
				webView.SetAndroid3DBrowser(TargetBitmap == null);

				if (bUseTransparency)
				{
					webView.setBackgroundColor(Color.TRANSPARENT);
				}

				// if needed for compatiblity we can set this configrules variable
				boolean bUseSoftwareLayer = "true".equals(GameActivity.Get().ConfigRulesVars.getOrDefault("Android.ForceSoftwareWebView", "false"));
				if (bUseSoftwareLayer)
				{
					webView.setLayerType(View.LAYER_TYPE_SOFTWARE, null);
				}

				// Wrap the webview in a layout that will do absolute positioning for us
				positionLayout = new WebViewPositionLayout(GameActivity.Get(), w);
				ViewGroup.LayoutParams params = new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);

				positionLayout.addView(webView, params);

				if (bEnableFloatingCloseButton)
				{
					closeButton = new CloseButton(GameActivity.Get(), positionLayout, w);
					closeButton.setElevation(webView.getElevation() + 0.1f);
				}

				bShown = false;
				NextURL = null;
				NextContent = null;
				curX = curY = curW = curH = 0;
			}
		});
	}
	
	boolean PendingSetAndroid3DBrowser;
	public void SetAndroid3DBrowser(boolean InIsAndroid3DBrowser)
	{
		PendingSetAndroid3DBrowser = (TargetBitmap == null) ? InIsAndroid3DBrowser : false;
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				webView.SetAndroid3DBrowser(PendingSetAndroid3DBrowser);
			}
		});
	}

	boolean PendingSetVisibility;
	public void SetVisibility(boolean InIsVisible)
	{
		PendingSetVisibility = InIsVisible;
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				webView.setVisibility(PendingSetVisibility? View.VISIBLE: View.GONE);
			}
		});
	}
	
	public boolean didResolutionChange()
	{
		if (null != mOESTextureRenderer)
		{
			return mOESTextureRenderer.resolutionChanged();
		}
		if (null != mBitmapRenderer)
		{
			return mBitmapRenderer.resolutionChanged();
		}
		return false;
	}

	public void release()
	{
		if (null != mOESTextureRenderer)
		{
			while (WaitOnBitmapRender) ;
			releaseOESTextureRenderer();
		}
		if (null != mBitmapRenderer)
		{
			while (WaitOnBitmapRender) ;
			releaseBitmapRenderer();
		}

		if (TargetCanvas != null)
		{
			TargetCanvas = null;
		}
		if (TargetBitmap != null)
		{
			TargetBitmap.recycle();
			TargetBitmap = null;
		}

		Close();
	}

	public void ExecuteJavascript(final String script)
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				if(webView != null)
				{
					webView.evaluateJavascript(script, null);
				}
			}
		});
	}
	public void LoadURL(final String url)
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				NextURL = url;
				NextContent = null;
			}
		});
	}

	public void LoadString(final String contents, final String url)
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				NextURL = url;
				NextContent = contents;
			}
		});
	}

	public void StopLoad()
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				webView.stopLoading();
			}
		});
	}

	public void Reload()
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				webView.reload();
			}
		});
	}

	public void ShowFloatingCloseButton(boolean bShow, boolean bDraggable)
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				if (closeButton == null)
				{
					GameActivity.Log.warn("Close button not enabled in config. Add config for Engine:[Browser]bEnableFloatingCloseButton=true");
				}
				else
				{
					closeButton.ShowFloatingCloseButton(bShow, bDraggable);
				}
			}
		});
	}

	public void GoBackOrForward(final int Steps)
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				webView.goBackOrForward(Steps);
			}
		});
	}

	public boolean CanGoBackOrForward(int Steps)
	{
		return webView.canGoBackOrForward(Steps);
	}

	public void SendTouchEvent(int event, float x, float y)
	{
		final int actionType = event;
		final long actionTime = SystemClock.uptimeMillis();
		final float actionX = webView.getLeft() + (x * webView.getWidth());
		final float actionY = webView.getTop() + (y * webView.getHeight());
		//GameActivity.Log.debug("SendTouchEvent(event=" + event + ", x=" + x + ", y=" + y + ") = " + actionX + ", " + actionY);
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				long eventTime = SystemClock.uptimeMillis();
				webView.onTouchEvent(MotionEvent.obtain(
					actionTime,
					eventTime,
					actionType,
					actionX,
					actionY,
					0
				));
			}
		});
	}

	private static class KeyTableData
	{
		public final int key;
		public final int meta;

		KeyTableData (int keycode, int metadata)
		{
			key = keycode;
			meta = metadata;
		}
	}
	
	private static final KeyTableData[] KeyTableList = {
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 0
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 1
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 2
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 3
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 4
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 5
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 6
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 7
		new KeyTableData(KeyEvent.KEYCODE_DEL, 0),	// 8
		new KeyTableData(KeyEvent.KEYCODE_TAB, 0),	// 9
		new KeyTableData(KeyEvent.KEYCODE_ENTER, 0),	// 10
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 11
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 12
		new KeyTableData(KeyEvent.KEYCODE_ENTER, 0),	// 13
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 14
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 15
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 16
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 17
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 18
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 19
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 20
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 21
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 22
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 23
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 24
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 25
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 26
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 27
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 28
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 29
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 30
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0),	// 31
		new KeyTableData(KeyEvent.KEYCODE_SPACE, 0),	// 32
		new KeyTableData(KeyEvent.KEYCODE_1, KeyEvent.META_SHIFT_ON),	// 33
		new KeyTableData(KeyEvent.KEYCODE_APOSTROPHE, KeyEvent.META_SHIFT_ON),	// 34
		new KeyTableData(KeyEvent.KEYCODE_POUND, 0),	// 35
		new KeyTableData(KeyEvent.KEYCODE_4, KeyEvent.META_SHIFT_ON),	// 36
		new KeyTableData(KeyEvent.KEYCODE_5, KeyEvent.META_SHIFT_ON),	// 37
		new KeyTableData(KeyEvent.KEYCODE_7, KeyEvent.META_SHIFT_ON),	// 38
		new KeyTableData(KeyEvent.KEYCODE_APOSTROPHE, 0),	// 39
		new KeyTableData(KeyEvent.KEYCODE_NUMPAD_LEFT_PAREN, 0),	// 40
		new KeyTableData(KeyEvent.KEYCODE_NUMPAD_RIGHT_PAREN, 0),	// 41
		new KeyTableData(KeyEvent.KEYCODE_STAR, 0),	// 42
		new KeyTableData(KeyEvent.KEYCODE_PLUS, 0),	// 43
		new KeyTableData(KeyEvent.KEYCODE_COMMA, 0),	// 44
		new KeyTableData(KeyEvent.KEYCODE_MINUS, 0),	// 45
		new KeyTableData(KeyEvent.KEYCODE_PERIOD, 0),	// 46
		new KeyTableData(KeyEvent.KEYCODE_SLASH, 0),	// 47
		new KeyTableData(KeyEvent.KEYCODE_0, 0),	// 48
		new KeyTableData(KeyEvent.KEYCODE_1, 0),	// 49
		new KeyTableData(KeyEvent.KEYCODE_2, 0),	// 50
		new KeyTableData(KeyEvent.KEYCODE_3, 0),	// 51
		new KeyTableData(KeyEvent.KEYCODE_4, 0),	// 52
		new KeyTableData(KeyEvent.KEYCODE_5, 0),	// 53
		new KeyTableData(KeyEvent.KEYCODE_6, 0),	// 54
		new KeyTableData(KeyEvent.KEYCODE_7, 0),	// 55
		new KeyTableData(KeyEvent.KEYCODE_8, 0),	// 56
		new KeyTableData(KeyEvent.KEYCODE_9, 0),	// 57
		new KeyTableData(KeyEvent.KEYCODE_SEMICOLON, KeyEvent.META_SHIFT_ON),	// 58
		new KeyTableData(KeyEvent.KEYCODE_SEMICOLON, 0),	// 59
		new KeyTableData(KeyEvent.KEYCODE_COMMA, KeyEvent.META_SHIFT_ON),	// 60
		new KeyTableData(KeyEvent.KEYCODE_EQUALS, 0),	// 61
		new KeyTableData(KeyEvent.KEYCODE_PERIOD, KeyEvent.META_SHIFT_ON),	// 62
		new KeyTableData(KeyEvent.KEYCODE_SLASH, KeyEvent.META_SHIFT_ON),	// 63
		new KeyTableData(KeyEvent.KEYCODE_AT, 0),	// 64
		new KeyTableData(KeyEvent.KEYCODE_A, KeyEvent.META_SHIFT_ON),	// 65
		new KeyTableData(KeyEvent.KEYCODE_B, KeyEvent.META_SHIFT_ON),	// 66
		new KeyTableData(KeyEvent.KEYCODE_C, KeyEvent.META_SHIFT_ON),	// 67
		new KeyTableData(KeyEvent.KEYCODE_D, KeyEvent.META_SHIFT_ON),	// 68
		new KeyTableData(KeyEvent.KEYCODE_E, KeyEvent.META_SHIFT_ON),	// 69
		new KeyTableData(KeyEvent.KEYCODE_F, KeyEvent.META_SHIFT_ON),	// 70
		new KeyTableData(KeyEvent.KEYCODE_G, KeyEvent.META_SHIFT_ON),	// 71
		new KeyTableData(KeyEvent.KEYCODE_H, KeyEvent.META_SHIFT_ON),	// 72
		new KeyTableData(KeyEvent.KEYCODE_I, KeyEvent.META_SHIFT_ON),	// 73
		new KeyTableData(KeyEvent.KEYCODE_J, KeyEvent.META_SHIFT_ON),	// 74
		new KeyTableData(KeyEvent.KEYCODE_K, KeyEvent.META_SHIFT_ON),	// 75
		new KeyTableData(KeyEvent.KEYCODE_L, KeyEvent.META_SHIFT_ON),	// 76
		new KeyTableData(KeyEvent.KEYCODE_M, KeyEvent.META_SHIFT_ON),	// 77
		new KeyTableData(KeyEvent.KEYCODE_N, KeyEvent.META_SHIFT_ON),	// 78
		new KeyTableData(KeyEvent.KEYCODE_O, KeyEvent.META_SHIFT_ON),	// 79
		new KeyTableData(KeyEvent.KEYCODE_P, KeyEvent.META_SHIFT_ON),	// 80
		new KeyTableData(KeyEvent.KEYCODE_Q, KeyEvent.META_SHIFT_ON),	// 81
		new KeyTableData(KeyEvent.KEYCODE_R, KeyEvent.META_SHIFT_ON),	// 82
		new KeyTableData(KeyEvent.KEYCODE_S, KeyEvent.META_SHIFT_ON),	// 83
		new KeyTableData(KeyEvent.KEYCODE_T, KeyEvent.META_SHIFT_ON),	// 84
		new KeyTableData(KeyEvent.KEYCODE_U, KeyEvent.META_SHIFT_ON),	// 85
		new KeyTableData(KeyEvent.KEYCODE_V, KeyEvent.META_SHIFT_ON),	// 86
		new KeyTableData(KeyEvent.KEYCODE_W, KeyEvent.META_SHIFT_ON),	// 87
		new KeyTableData(KeyEvent.KEYCODE_X, KeyEvent.META_SHIFT_ON),	// 88
		new KeyTableData(KeyEvent.KEYCODE_Y, KeyEvent.META_SHIFT_ON),	// 89
		new KeyTableData(KeyEvent.KEYCODE_Z, KeyEvent.META_SHIFT_ON),	// 90
		new KeyTableData(KeyEvent.KEYCODE_LEFT_BRACKET, 0),	// 91
		new KeyTableData(KeyEvent.KEYCODE_BACKSLASH, 0),	// 92
		new KeyTableData(KeyEvent.KEYCODE_RIGHT_BRACKET, 0),	// 93
		new KeyTableData(KeyEvent.KEYCODE_6, KeyEvent.META_SHIFT_ON),	// 94
		new KeyTableData(KeyEvent.KEYCODE_MINUS, KeyEvent.META_SHIFT_ON),	// 95
		new KeyTableData(KeyEvent.KEYCODE_GRAVE, 0),	// 96
		new KeyTableData(KeyEvent.KEYCODE_A, 0),	// 97
		new KeyTableData(KeyEvent.KEYCODE_B, 0),	// 98
		new KeyTableData(KeyEvent.KEYCODE_C, 0),	// 99
		new KeyTableData(KeyEvent.KEYCODE_D, 0),	// 100
		new KeyTableData(KeyEvent.KEYCODE_E, 0),	// 101
		new KeyTableData(KeyEvent.KEYCODE_F, 0),	// 102
		new KeyTableData(KeyEvent.KEYCODE_G, 0),	// 103
		new KeyTableData(KeyEvent.KEYCODE_H, 0),	// 104
		new KeyTableData(KeyEvent.KEYCODE_I, 0),	// 105
		new KeyTableData(KeyEvent.KEYCODE_J, 0),	// 106
		new KeyTableData(KeyEvent.KEYCODE_K, 0),	// 107
		new KeyTableData(KeyEvent.KEYCODE_L, 0),	// 108
		new KeyTableData(KeyEvent.KEYCODE_M, 0),	// 109
		new KeyTableData(KeyEvent.KEYCODE_N, 0),	// 110
		new KeyTableData(KeyEvent.KEYCODE_O, 0),	// 111
		new KeyTableData(KeyEvent.KEYCODE_P, 0),	// 112
		new KeyTableData(KeyEvent.KEYCODE_Q, 0),	// 113
		new KeyTableData(KeyEvent.KEYCODE_R, 0),	// 114
		new KeyTableData(KeyEvent.KEYCODE_S, 0),	// 115
		new KeyTableData(KeyEvent.KEYCODE_T, 0),	// 116
		new KeyTableData(KeyEvent.KEYCODE_U, 0),	// 117
		new KeyTableData(KeyEvent.KEYCODE_V, 0),	// 118
		new KeyTableData(KeyEvent.KEYCODE_W, 0),	// 119
		new KeyTableData(KeyEvent.KEYCODE_X, 0),	// 120
		new KeyTableData(KeyEvent.KEYCODE_Y, 0),	// 121
		new KeyTableData(KeyEvent.KEYCODE_Z, 0),	// 122
		new KeyTableData(KeyEvent.KEYCODE_LEFT_BRACKET, KeyEvent.META_SHIFT_ON),	// 123
		new KeyTableData(KeyEvent.KEYCODE_BACKSLASH, KeyEvent.META_SHIFT_ON),	// 124
		new KeyTableData(KeyEvent.KEYCODE_RIGHT_BRACKET, KeyEvent.META_SHIFT_ON),	// 125
		new KeyTableData(KeyEvent.KEYCODE_GRAVE, KeyEvent.META_SHIFT_ON),	// 126
		new KeyTableData(KeyEvent.KEYCODE_UNKNOWN, 0)	// 127
	};

	public boolean SendKeyEvent(boolean bDown, int keycode)
	{
		if (keycode < 0 || keycode > 127)
		{
			return false;
		}

		final int actionType = bDown ? KeyEvent.ACTION_DOWN : KeyEvent.ACTION_UP;
		final long actionTime = SystemClock.uptimeMillis();
		final int actionCode = KeyTableList[keycode].key;
		final int actionMeta = KeyTableList[keycode].meta;
//		GameActivity.Log.debug("SendTouchEvent(event=" + (bDown ? "Down" : "Up") + ", key=" + keycode + ", code=" + actionCode + ", meta=" + actionMeta);
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				long eventTime = SystemClock.uptimeMillis();
				webView.dispatchKeyEvent(new KeyEvent(actionTime, eventTime, actionType, actionCode, 0, actionMeta));
			}
		});
		return true;
	}

	// called from C++ paint event
	public void Update(final int x, final int y, final int width, final int height)
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				if (bClosed)
				{
					// queued up run()s can occur after Close() called; don't want to show it again
					return;
				}
				if (!bShown)
				{
					GameActivity.Get().AddExtraIgnoreView(webView);
					bShown = true;
					
					// add to the activitiy, on top of the SurfaceView
					ViewGroup.LayoutParams params = new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);			
					GameActivity.Get().addContentView(positionLayout, params);
					if(!webView.IsAndroid3DBrowser && TargetBitmap == null)
					{
						//GameActivity.Log.warn("request focus create");
						webView.requestFocus();
					}
				}
				else
				{
					if(webView != null)
					{
						if(NextContent != null)
						{
							webView.loadDataWithBaseURL(NextURL, NextContent, "text/html", "UTF-8", null);
							NextURL = null;
							NextContent = null;
						}
						else
						if(NextURL != null)
						{

							int colPos = NextURL.indexOf(':');

							boolean bNeedsPrefix = colPos < 0;;

							if(!bNeedsPrefix  && !NextURL.equalsIgnoreCase("about:blank"))
							{
								try
								{
									String UrlAddress = NextURL.substring(colPos + 1);

									//check if the address contains only numbers
									bNeedsPrefix = UrlAddress.matches("[0-9]+"); // it's a port number, and URLs like "google.com:80" also need the "http://" prefix

									//try to correct malformed protocols, like "http:www.google.com"
									if(!bNeedsPrefix)
									{
										String UrlProtocol = NextURL.substring(0, colPos);
																			
										if((NextURL.equalsIgnoreCase("http") || NextURL.equalsIgnoreCase("https")) && !UrlAddress.startsWith("/"))
										{
											NextURL = UrlProtocol + "://" + UrlAddress;
										}
									}

								}
								catch(IndexOutOfBoundsException e)
								{}
							}

							if(bNeedsPrefix)
							{
								//default scheme is http://
								NextURL = "http://" + NextURL;
							}

							webView.loadUrl(NextURL);
							NextURL = null;
						}
						else
						if(!webView.IsAndroid3DBrowser && TargetBitmap == null)
						{
							//GameActivity.Log.warn("request focus");
							webView.requestFocus();
						}

					}		
				}
				if( (webView != null) && (x != curX || y != curY || width != curW || height != curH))
				{
					curX = x;
					curY = y;
					curW = width;
					curH = height;
					positionLayout.requestLayout();
				}
			}
		});
	}

	public void Close()
	{
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				if (bShown)
				{
					GameActivity.Get().RemoveExtraIgnoreView(webView);
					ViewGroup parent = (ViewGroup)webView.getParent();
					if (parent != null)
					{
						parent.removeView(webView);
					}
					if (closeButton != null)
					{
						closeButton.destroy();
					}
					parent = (ViewGroup)positionLayout.getParent();
					if (parent != null)
					{
						parent.removeView(positionLayout);
					}
					bShown = false;
				}
				bClosed = true;
			}
		});
	}

	public native void FloatingCloseButtonPressed();

	// ======================================================================================
	private boolean CreateBitmapRenderer()
	{
		releaseBitmapRenderer();

		Log.d(TAG, "CreateBitmapRenderer: captureMode=" + captureMode + ", vulkan=" + VulkanRenderer + ", size=" + initialWidth + "x" + initialHeight);

		if (captureMode == CAPTURE_MODE_HARDWARE_BUFFER_COPY)
		{
			mBitmapRenderer = new BitmapRendererImageReader(SwizzlePixels, VulkanRenderer,
					initialWidth, initialHeight, ImageReaderQueueLength);
		}
		else if (captureMode == CAPTURE_MODE_SURFACE_TEXTURE_COPY)
		{
			mBitmapRenderer = new BitmapRendererLegacy(SwizzlePixels, VulkanRenderer, false);
		}
		else
		{
			Log.w(TAG, "CreateBitmapRenderer: unexpected captureMode=" + captureMode);
			return false;
		}

		if (!mBitmapRenderer.isValid())
		{
			Log.e(TAG, "CreateBitmapRenderer: renderer is not valid!");
			mBitmapRenderer = null;
			return false;
		}

		Log.d(TAG, "CreateBitmapRenderer: renderer created successfully, surface=" + (mBitmapRenderer.getSurface() != null));

		// set this here as the size may have been set before the GL resources were created.
		mBitmapRenderer.setSize(initialWidth, initialHeight);
		if (captureMode == CAPTURE_MODE_SURFACE_TEXTURE_COPY && mBitmapRenderer.getSurfaceTexture() != null)
		{
			mBitmapRenderer.getSurfaceTexture().setDefaultBufferSize(initialWidth, initialHeight);
		}
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				if (null != mBitmapRenderer.getSurface())
				{
					Log.d(TAG, "CreateBitmapRenderer: setting surface on webView, webView=" + (webView != null));
					webView.setSurface(mBitmapRenderer.getSurface());
					webView.invalidate();
				}
				else
				{
					Log.e(TAG, "Null surface retrieved from the bitmap renderer.");
				}
			}
		});

		return true;
	}

	void releaseBitmapRenderer()
	{
		if (null != mBitmapRenderer)
		{
			mBitmapRenderer.release();
			mBitmapRenderer = null;
		}
	}

	public void initBitmapRenderer()
	{
		// if not already allocated.
		// Create bitmap renderer's gl resources in the renderer thread.
		if (null == mBitmapRenderer)
		{
			if (!CreateBitmapRenderer())
			{
				GameActivity.Log.warn("initBitmapRenderer failed to alloc mBitmapRenderer ");
				release();
			  }
		}
	}

	public BitmapRenderer.FrameData getVideoLastMediaFrameData()
	{
		if (captureMode == CAPTURE_MODE_HARDWARE_BUFFER_COPY)
		{
			initBitmapRenderer();
			if (mBitmapRenderer != null)
			{
				WaitOnBitmapRender = true;
				BitmapRenderer.FrameData data = mBitmapRenderer.updateFrameData(updateParam);
				WaitOnBitmapRender = false;
				return data;
			}
		}
		return null;
	}

	public FrameUpdateInfo getVideoLastFrameBitmap()
	{
		if (captureMode != CAPTURE_MODE_BITMAP_COPY || TargetBitmap == null || webView == null)
		{
			return null;
		}

		// trigger a draw (it will go to onDraw to do the actual update)
		webView.draw(TargetCanvas);

		FrameUpdateInfo frameUpdateInfo = new FrameUpdateInfo();

		frameUpdateInfo.Bitmap = TargetBitmap;
		frameUpdateInfo.FrameReady = true;
		frameUpdateInfo.RegionChanged = false;
		return frameUpdateInfo;
	}

	public FrameUpdateInfo getVideoLastFrameData()
	{
		if (captureMode != CAPTURE_MODE_SURFACE_TEXTURE_COPY)
		{
			return null;
		}

		if (TargetBitmap != null)
		{
			if (null == TargetBitmapFrameData)
			{
				TargetBitmapFrameData = java.nio.ByteBuffer.allocateDirect(initialWidth * initialHeight * 4);
			}

			// note RGBA vs BGRA so not really correct
			TargetBitmapFrameData.position(0);
			TargetBitmap.copyPixelsToBuffer(TargetBitmapFrameData);
			TargetBitmapFrameData.position(0);

			FrameUpdateInfo frameUpdateInfo = new FrameUpdateInfo();

			frameUpdateInfo.Buffer = TargetBitmapFrameData;
			frameUpdateInfo.FrameReady = true;
			frameUpdateInfo.RegionChanged = false;
			return frameUpdateInfo;
		}

		initBitmapRenderer();
		if (null != mBitmapRenderer)
		{
			WaitOnBitmapRender = true;
			updateParam.destTexture = 0;
			BitmapRenderer.FrameData data = mBitmapRenderer.updateFrameData(updateParam);
			WaitOnBitmapRender = false;
			if (data != null)
			{
				FrameUpdateInfo frameUpdateInfo = new FrameUpdateInfo();
				frameUpdateInfo.Buffer = data.binaryBuffer;
				frameUpdateInfo.FrameReady = true;
				frameUpdateInfo.RegionChanged = false;
				return frameUpdateInfo;
			}
		}
		return null;
	}

	public FrameUpdateInfo getVideoLastFrame(int destTexture)
	{
		if (captureMode == CAPTURE_MODE_HARDWARE_BUFFER_COPY || captureMode == CAPTURE_MODE_BITMAP_COPY)
		{
			return null;
		}

		initBitmapRenderer();
		if (null != mBitmapRenderer)
		{
			WaitOnBitmapRender = true;
			updateParam.destTexture = destTexture;
			BitmapRenderer.FrameData data = mBitmapRenderer.updateFrameData(updateParam);
			WaitOnBitmapRender = false;
			if (data != null)
			{
				FrameUpdateInfo frameUpdateInfo = new FrameUpdateInfo();
				frameUpdateInfo.FrameReady = data.frameReady;
				frameUpdateInfo.RegionChanged = false;
				return frameUpdateInfo;
			}
		}
		return null;
	}

	private boolean CreateOESTextureRenderer(int OESTextureId)
	{
		releaseOESTextureRenderer();

		mOESTextureRenderer = new OESTextureRenderer(OESTextureId);
		if (!mOESTextureRenderer.isValid())
		{
			mOESTextureRenderer = null;
			return false;
		}
		
		// set this here as the size may have been set before the GL resources were created.
		mOESTextureRenderer.setSize(initialWidth, initialHeight);
		GameActivity.Get().runOnUiThread(new Runnable()
		{
			@Override
			public void run()
			{
				webView.setSurface(mOESTextureRenderer.getSurface());
			}
		});
		return true;
	}

	void releaseOESTextureRenderer()
	{
		if (null != mOESTextureRenderer)
		{
			mOESTextureRenderer.release();
			mOESTextureRenderer = null;
		}
	}
	
	public FrameUpdateInfo updateVideoFrame(int externalTextureId)
	{
		if (null == mOESTextureRenderer)
		{
			if (!CreateOESTextureRenderer(externalTextureId))
			{
				GameActivity.Log.warn("updateVideoFrame failed to alloc mOESTextureRenderer ");
				release();
				return null;
			}
		}

		WaitOnBitmapRender = true;
		FrameUpdateInfo result = mOESTextureRenderer.updateVideoFrame();
		WaitOnBitmapRender = false;
		return result;
	}
	
	/*
		This handles events for our OES texture
	*/
	class OESTextureRenderer
		implements android.graphics.SurfaceTexture.OnFrameAvailableListener
	{
		private android.graphics.SurfaceTexture mSurfaceTexture = null;
		private int mTextureWidth = -1;
		private int mTextureHeight = -1;
		private android.view.Surface mSurface = null;
		private boolean mFrameAvailable = false;
		private int mTextureID = -1;
		private float[] mTransformMatrix = new float[16];
		private boolean mTextureSizeChanged = true;
		private int GL_TEXTURE_EXTERNAL_OES = 0x8D65;

		private float mUScale = 1.0f;
		private float mVScale = -1.0f;
		private float mUOffset = 0.0f;
		private float mVOffset = 1.0f;

		public OESTextureRenderer(int OESTextureId)
		{
			mTextureID = OESTextureId;

			mSurfaceTexture = new android.graphics.SurfaceTexture(mTextureID);
			mSurfaceTexture.setDefaultBufferSize(initialWidth, initialHeight);

			mSurfaceTexture.setOnFrameAvailableListener(this);
			mSurface = new android.view.Surface(mSurfaceTexture);
		}

		public void release()
		{
			if (null != mSurface)
			{
				mSurface.release();
				mSurface = null;
			}
			if (null != mSurfaceTexture)
			{
				mSurfaceTexture.release();
				mSurfaceTexture = null;
			}
		}

		public boolean isValid()
		{
			return mSurfaceTexture != null;
		}

		public void onFrameAvailable(android.graphics.SurfaceTexture st)
		{
			synchronized(this)
			{
				mFrameAvailable = true;
			}
		}

		public android.graphics.SurfaceTexture getSurfaceTexture()
		{
			return mSurfaceTexture;
		}

		public android.view.Surface getSurface()
		{
			return mSurface;
		}

		public int getExternalTextureId()
		{
			return mTextureID;
		}

		// NOTE: Synchronized with updateFrameData to prevent frame
		// updates while the surface may need to get reallocated.
		public void setSize(int width, int height)
		{
			synchronized(this)
			{
				if (width != mTextureWidth ||
					height != mTextureHeight)
				{
					mTextureWidth = width;
					mTextureHeight = height;
					mTextureSizeChanged = true;
				}
			}
		}

		public boolean resolutionChanged()
		{
			boolean changed;
			synchronized(this)
			{
				changed = mTextureSizeChanged;
				mTextureSizeChanged = false;
			}
			return changed;
		}

		public FrameUpdateInfo updateVideoFrame()
		{
			synchronized(this)
			{
				return getFrameUpdateInfo();
			}
		}

		private FrameUpdateInfo getFrameUpdateInfo()
		{
			FrameUpdateInfo frameUpdateInfo = new FrameUpdateInfo();

			frameUpdateInfo.Buffer = null;
			frameUpdateInfo.FrameReady = false;
			frameUpdateInfo.RegionChanged = false;
			frameUpdateInfo.UScale = mUScale;
			frameUpdateInfo.UOffset = mUOffset;

			// note: the matrix has V flipped
			frameUpdateInfo.VScale = -mVScale;
			frameUpdateInfo.VOffset = 1.0f - mVOffset;

			if (!mFrameAvailable)
			{
				// We only return fresh data when we generate it. At other
				// time we return nothing to indicate that there was nothing
				// new to return. The media player deals with this by keeping
				// the last frame around and using that for rendering.
				return frameUpdateInfo;
			}

			mFrameAvailable = false;
			if (null == mSurfaceTexture)
			{
				// Can't update if there's no surface to update into.
				return frameUpdateInfo;
			}

			frameUpdateInfo.FrameReady = true;

			// Get the latest video texture frame.
			
			mSurfaceTexture.updateTexImage();

			// updateTexImage binds an external texture to active texture unit
			// make sure to unbind it to prevent state leak
			GLES20.glBindTexture(GL_TEXTURE_EXTERNAL_OES, 0);
						
			return frameUpdateInfo;
		}
	};

	// ======================================================================================


	class GLWebView extends WebView 
	{
		private android.view.Surface mSurface = null;
		public boolean IsAndroid3DBrowser = false;
		public boolean bBitmapDraw = false;
		Canvas TargetCanvas = null;

		// default constructors
		public GLWebView(Context context) {
			super(context);
			init();
		}

		public GLWebView(Context context, AttributeSet attrs) {
			super(context, attrs);
			init();
		}

		public GLWebView(Context context, AttributeSet attrs, int defStyle) {
			super(context, attrs, defStyle);
			init();
		}

		public void init()
		{
		
			setOnTouchListener(new View.OnTouchListener() {
				@Override
				public boolean onTouch(View v, MotionEvent event) {
					return IsAndroid3DBrowser || bBitmapDraw;
				}
			});
		
		}

		public void SetBitmapDraw(Canvas InCanvas)
		{
			boolean InBitmapDraw = InCanvas != null;
			synchronized(this)
			{
				if(bBitmapDraw != InBitmapDraw)
				{
					TargetCanvas = InCanvas;
					bBitmapDraw = InBitmapDraw;
					webView.setFocusableInTouchMode(!(IsAndroid3DBrowser || bBitmapDraw));
				}
			}
		}

		public void SetAndroid3DBrowser(boolean InIsAndroid3DBrowser)
		{
			synchronized(this)
			{
				if(IsAndroid3DBrowser != InIsAndroid3DBrowser)
				{
					IsAndroid3DBrowser = InIsAndroid3DBrowser;
					webView.setFocusableInTouchMode(!(IsAndroid3DBrowser || bBitmapDraw));
				}
			}
		}

		@Override
		protected void onLayout(boolean changed, int left, int top, int right, int bottom)
		{
			super.onLayout(changed, left, top, right, bottom);
		}

		// draw magic
		@Override
		public void onDraw( Canvas canvas ) 
		{
			if (bBitmapDraw)
			{
				TargetCanvas.save();
				float xScale = TargetCanvas.getWidth() / (float) canvas.getWidth();
				TargetCanvas.translate(-getScrollX(), -getScrollY());
				super.onDraw(TargetCanvas);
				TargetCanvas.restore();
				//GameActivity.Log.debug("onDraw: res: " + TargetCanvas.getWidth() + " x " + TargetCanvas.getHeight() + ", scroll:" + getScrollX() + " x " + getScrollY());
				return;
			}

			//returns canvas attached to gl texture to draw on
			Canvas glAttachedCanvas = null;
			if(!IsAndroid3DBrowser)
			{
				super.onDraw(canvas);
			}
			else if (mSurface != null) 
			{
				try 
				{
					glAttachedCanvas = mSurface.lockHardwareCanvas();
					//draw the view to provided canvas

					//translate canvas to reflect view scrolling
					float xScale = glAttachedCanvas.getWidth() / (float) canvas.getWidth();
					glAttachedCanvas.scale(xScale, xScale);
					glAttachedCanvas.translate(-getScrollX(), -getScrollY());
					super.onDraw(glAttachedCanvas);
					mSurface.unlockCanvasAndPost(glAttachedCanvas);
				}
				catch (Exception e)
				{
					Log.e(TAG, "error while rendering view to gl: " + e);
				}
			}
		}

		public void setSurface(android.view.Surface surface)
		{
			mSurface = surface;
		}
	}

	private class ViewClient
		extends WebViewClient
	{
		@Override
		public WebResourceResponse shouldInterceptRequest(WebView View, String Url)
		{
			byte[] Result = shouldInterceptRequestImpl(Url);
			if (Result != null)
			{
				return new WebResourceResponse("text/html", "utf8", new ByteArrayInputStream(Result));
			}
			else
			{
				return null;
			}
		}

		@Override
		public native boolean shouldOverrideUrlLoading(WebView View, String Url);

		@Override
		public void onPageStarted(WebView View, String Url, Bitmap Favicon)
		{
			WebBackForwardList History = View.copyBackForwardList();
			onPageLoad(Url, true, History.getSize(), History.getCurrentIndex());
		}

		@Override
		public void onPageFinished(WebView View, String Url)
		{
			WebBackForwardList History = View.copyBackForwardList();
			onPageLoad(Url, false, History.getSize(), History.getCurrentIndex());
		}

		@Override
		public native void onReceivedError(WebView View, int ErrorCode, String Description, String Url);

		public native void onPageLoad(String Url, boolean bIsLoading, int HistorySize, int HistoryPosition);
		private native byte[] shouldInterceptRequestImpl(String Url);

		public long GetNativePtr()
		{
			return WebViewControl.this.nativePtr;
		}
	}

	private class ChromeClient
		extends WebChromeClient
	{
		public native boolean onJsAlert(WebView View, String Url, String Message, JsResult Result);
		public native boolean onJsBeforeUnload(WebView View, String Url, String Message, JsResult Result);
		public native boolean onJsConfirm(WebView View, String Url, String Message, JsResult Result);
		public native boolean onJsPrompt(WebView View, String Url, String Message, String DefaultValue, JsPromptResult Result);
		public native void onReceivedTitle(WebView View, String Title);

		public long GetNativePtr()
		{
			return WebViewControl.this.nativePtr;
		}

		@Override
		public boolean onCreateWindow(WebView View, boolean isDialog, boolean isUserGesture, Message resultMsg)
		{
			WebView newView = new WebView(GameActivity.Get());
			View.addView(newView);
            WebView.WebViewTransport transport = (WebView.WebViewTransport) resultMsg.obj;
            transport.setWebView(newView);
            resultMsg.sendToTarget();
            return true;
		}

		@Override
		public boolean onConsoleMessage(ConsoleMessage cm) {
			GameActivity.Log.warn(cm.message() + " -- From line "
				+ cm.lineNumber() + " of "
				+ cm.sourceId() );
			return true;
		}
	}
	public long GetNativePtr()
	{
		return nativePtr;
	}
		
	public GLWebView webView;
	public CloseButton closeButton;
	private WebViewPositionLayout positionLayout;
	public int curX, curY, curW, curH;
	private boolean bShown;
	private boolean bClosed;
	private String NextURL;
	private String NextContent;
	
	// Address of the native SAndroidWebBrowserWidget object
	private long nativePtr;

	public class CloseButton extends View implements View.OnTouchListener {

		private final static float CLICK_DRAG_TOLERANCE = 10;
		final float Radius = 25f;
		final float Size = 20f;
		final float OutlineSize = 2f;
		final float Margin = 18f; // dp
		private final RectF ViewRect = new RectF();
		private final Paint BackgroundPaint;
		private final Paint CrossPaint;
		private final Paint CrossOutlinePaint;
		float RectWidth = 0f;
		float SafeSpaceWidth = 0f;
		float SafeSpaceHeight = 0f;
		private float downRawX, downRawY;
		private float downDisplacementX, downDisplacementY;
		private float xDisplacement, yDisplacement;
		private WebViewControl WebView;
		private boolean bIsDraggable = false;

		public CloseButton(Context context, ViewGroup parent, WebViewControl InWebView) {
			super(context);

			WebView = InWebView;
			BackgroundPaint = new Paint();
			BackgroundPaint.setColor(Color.argb(20, 20, 20, 20));
			CrossPaint = new Paint();
			CrossPaint.setColor(Color.WHITE);
			CrossPaint.setStrokeWidth(5);
			CrossOutlinePaint = new Paint();
			CrossOutlinePaint.setColor(Color.BLACK);
			CrossOutlinePaint.setStrokeWidth(10);
			SafeSpaceWidth = pixelsFromDp(Margin);
			SafeSpaceHeight = pixelsFromDp(Margin);

			parent.addView(this, new ViewGroup.MarginLayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

			setOutlineProvider(null);
			ShowFloatingCloseButton(false, false);
			invalidate();
		}

		public void destroy() {
			setOnTouchListener(null);
			if (getParent() != null) {
				((ViewGroup) getParent()).removeView(this);
			}
		}

		public float pixelsFromDp(final float dp) {
			return dp * getContext().getResources().getDisplayMetrics().density;
		}

		@Override
		public void onSizeChanged(int Width, int Height, int OldWidth, int OldHeight) {
			xDisplacement = 0;
			yDisplacement = 0;
			ViewRect.set(0, 0, Width, Height);
			RectWidth = ViewRect.width();
		}

		public float GetOriginX()
		{
			return RectWidth - SafeSpaceWidth - 2 * Size + xDisplacement;
		}

		public float GetOriginY()
		{
			return SafeSpaceHeight + yDisplacement;
		}
		@Override
		public void draw(Canvas Canvas) {
			super.draw(Canvas);

			// Draw background
			//Canvas.drawCircle(RectWidth - SafeSpaceWidth, SafeSpaceHeight, Radius, BackgroundPaint);

			// Draw cross
			float originX = GetOriginX();
			float originY = GetOriginY();

			Canvas.drawLine(
				originX - OutlineSize,
				originY - OutlineSize,
				originX + OutlineSize + Size * 2,
				originY + OutlineSize + Size * 2,
				CrossOutlinePaint);
			Canvas.drawLine(
				originX - OutlineSize,
				originY + OutlineSize + Size * 2,
				originX + OutlineSize + Size * 2,
				originY - OutlineSize,
				CrossOutlinePaint);
			Canvas.drawLine(
				originX,
				originY,
				originX + Size * 2,
				originY + Size * 2,
				CrossPaint);
			Canvas.drawLine(
				originX,
				originY + Size * 2,
				originX + Size * 2,
				originY,
				CrossPaint);

			invalidate();
		}

		public void ShowFloatingCloseButton(boolean bShow, boolean bDraggable)
		{
			bIsDraggable = bDraggable;
			if (bShow)
			{
				setOnTouchListener(this);
				setVisibility(View.VISIBLE);
			}
			else
			{
				setOnTouchListener(null);
				setVisibility(View.GONE);
			}
		}

		public boolean IsTouchInside(float X, float Y) {
			float originX = GetOriginX();
			float originY = GetOriginY();

			RectF rect = new RectF(
				originX - Size * 0.5f,
				originY - Size * 0.5f,
				originX + Size * 2.5f,
				originY + Size * 2.5f
			);
			int[] rawViewOrigin = new int[2];
			getLocationOnScreen(rawViewOrigin);
			return rect.contains(X - rawViewOrigin[0], Y - rawViewOrigin[1]);
		}

		@Override
		public boolean onTouch(View view, MotionEvent motionEvent) {
			boolean IsInside = IsTouchInside(motionEvent.getRawX(), motionEvent.getRawY());

			switch (motionEvent.getAction()) {
				case MotionEvent.ACTION_DOWN: {
					//add the offset so we can drag again after a displacement
					downRawX = motionEvent.getRawX() ;
					downRawY = motionEvent.getRawY();

					downDisplacementX = downRawX - xDisplacement;
					downDisplacementY = downRawY - yDisplacement;

					if (IsInside)
					{
						return true;
					}
					return false;
				}
				case MotionEvent.ACTION_MOVE: {
					if (bIsDraggable)
					{
						float newXDisplacement = motionEvent.getRawX() - downDisplacementX;
						float newYDisplacement = motionEvent.getRawY() - downDisplacementY;

						int viewWidth = view.getWidth();
						int viewHeight = view.getHeight();

						xDisplacement = Math.max(-(viewWidth - 2 * SafeSpaceWidth - 2 * Size), Math.min(0, newXDisplacement));
						yDisplacement = Math.max(0, Math.min(viewHeight - 2 * SafeSpaceHeight - 2 * Size, newYDisplacement));
					}
					return true;
				}
				case MotionEvent.ACTION_UP: {
					float upRawX = motionEvent.getRawX();
					float upRawY = motionEvent.getRawY();

					float upDX = upRawX - downRawX;
					float upDY = upRawY - downRawY;

					if (Math.abs(upDX) < CLICK_DRAG_TOLERANCE && Math.abs(upDY) < CLICK_DRAG_TOLERANCE) { 
						// A click
						return performClick();
					}

					return true;
				}
			}
			return false;
		}

		@Override
		public boolean performClick() {
			WebView.FloatingCloseButtonPressed();
			return super.performClick();
		}
	}
}
