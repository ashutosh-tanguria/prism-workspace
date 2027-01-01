package io.prism.pocket

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.Color
import android.graphics.ImageFormat
import android.graphics.Matrix
import android.graphics.SurfaceTexture
import android.hardware.camera2.*
import android.media.ImageReader
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.view.Surface
import android.view.TextureView
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color as ComposeColor
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import com.google.zxing.BinaryBitmap
import com.google.zxing.PlanarYUVLuminanceSource
import com.google.zxing.common.HybridBinarizer
import com.google.zxing.qrcode.QRCodeReader
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics

@SuppressLint("MissingPermission")
private class CameraController(
    private val context: Context,
    private val texture: TextureView,
    private val onPreviewCorners: (DocumentCorners?) -> Unit,
    private val onQr: ((String) -> Unit)?,
    private val onShutter: () -> Unit,
    private val onPhoto: (Bitmap, DocumentCorners) -> Unit,
    private val onError: (String) -> Unit
) : TextureView.SurfaceTextureListener {
    private val thread = HandlerThread("PrismScannerCamera").also { it.start() }
    private val handler = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())
    private var previewTarget: Surface? = null
    @Volatile private var device: CameraDevice? = null
    @Volatile private var session: CameraCaptureSession? = null
    private var analysisReader: ImageReader? = null
    private var captureReader: ImageReader? = null
    private var sensorOrientation = 90
    private var lastAnalysis = 0L
    @Volatile private var capturing = false
    @Volatile var flash = false
    @Volatile private var closed = false
    private var previewSizeCache = android.util.Size(640, 480)
    var needsNewPage by mutableStateOf(false)
        private set
    private var emptyFrames = 0
    private val detected = ArrayDeque<Pair<DocumentCorners, Long>>()

    fun start() {
        texture.surfaceTextureListener = this
        if (texture.isAvailable) open()
    }

    fun setFlashEnabled(enabled: Boolean) {
        if (flash == enabled) return
        flash = enabled
        val s = session ?: return
        val camera = device ?: return
        val target = previewTarget ?: return
        val analysis = analysisReader?.surface ?: return
        handler.post {
            runCatching {
                val request = camera.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW)
                request.addTarget(target)
                request.addTarget(analysis)
                val af = deviceCharacteristics(camera.id)?.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES)
                if (af != null && af.any { it == CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE }) {
                    request.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE)
                }
                request.set(CaptureRequest.FLASH_MODE,
                    if (enabled) CaptureRequest.FLASH_MODE_TORCH else CaptureRequest.FLASH_MODE_OFF)
                s.setRepeatingRequest(request.build(), null, handler)
            }
        }
    }

    fun stop() {
        if (closed) return
        closed = true
        texture.surfaceTextureListener = null
        handler.post {
            runCatching { session?.stopRepeating() }
            runCatching { session?.close() }
            session = null
            runCatching { device?.close() }
            device = null
            runCatching { analysisReader?.close() }
            analysisReader = null
            runCatching { captureReader?.close() }
            captureReader = null
            previewTarget?.release()
            previewTarget = null
        }
        thread.quitSafely()
    }

    override fun onSurfaceTextureAvailable(surface: SurfaceTexture, width: Int, height: Int) {
        if (!closed) open()
    }

    override fun onSurfaceTextureSizeChanged(surface: SurfaceTexture, width: Int, height: Int) {
        configureTransform(width, height, previewSizeCache.width, previewSizeCache.height)
    }
    override fun onSurfaceTextureDestroyed(surface: SurfaceTexture): Boolean = true
    override fun onSurfaceTextureUpdated(surface: SurfaceTexture) = Unit

    private fun open() {
        val manager = context.getSystemService(Context.CAMERA_SERVICE) as CameraManager
        try {
            val id = manager.cameraIdList.firstOrNull { candidate ->
                manager.getCameraCharacteristics(candidate).get(CameraCharacteristics.LENS_FACING) ==
                    CameraCharacteristics.LENS_FACING_BACK
            } ?: manager.cameraIdList.firstOrNull() ?: run {
                onError("No camera is available on this device")
                return
            }
            val chars = manager.getCameraCharacteristics(id)
            val map = chars.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
            val previewSize = map?.getOutputSizes(SurfaceTexture::class.java)
                ?.filter { it.width * it.height in (320 * 240)..(1920 * 1080) }
                ?.minByOrNull { kotlin.math.abs(it.width.toFloat() / it.height - 4f / 3f) }
                ?: android.util.Size(640, 480)
            val analysisSize = map?.getOutputSizes(ImageFormat.YUV_420_888)
                ?.filter { it.width * it.height in (160 * 120)..(1280 * 720) }
                ?.minByOrNull { kotlin.math.abs(it.width.toFloat() / it.height - 4f / 3f) }
                ?: android.util.Size(640, 480)
            val captureSize = map?.getOutputSizes(ImageFormat.JPEG)
                ?.filter { it.width * it.height <= 12_000_000 }
                ?.maxByOrNull { it.width.toLong() * it.height }
                ?: android.util.Size(1920, 1080)
            sensorOrientation = chars.get(CameraCharacteristics.SENSOR_ORIENTATION) ?: 90
            analysisReader = ImageReader.newInstance(analysisSize.width, analysisSize.height,
                ImageFormat.YUV_420_888, 2).apply {
                setOnImageAvailableListener({ reader -> analyze(reader) }, handler)
            }
            captureReader = ImageReader.newInstance(captureSize.width, captureSize.height,
                ImageFormat.JPEG, 2).apply {
                setOnImageAvailableListener({ reader ->
                    val image = runCatching { reader.acquireLatestImage() }.getOrNull() ?: return@setOnImageAvailableListener
                    try {
                        val bytes = image.planes[0].buffer.let { buf ->
                            val copy = ByteArray(buf.remaining())
                            buf.get(copy)
                            copy
                        }
                        val bitmap = DocumentImaging.decodeBytes(bytes,2600)
                        val crop = runCatching { DocumentImaging.detectDocumentCorners(bitmap)?.corners }
                            .getOrNull() ?: DocumentCorners.FULL
                        main.post { if (closed) bitmap.recycle() else onPhoto(bitmap,crop) }
                    } catch (e: Exception) {
                        main.post {
                            capturing = false
                            needsNewPage = false
                            if (!closed) onError(e.message?.take(120) ?: "Cannot process photo")
                        }
                    } finally {
                        image.close()
                    }
                }, handler)
            }
            previewSizeCache = previewSize
            configureTransform(texture.width, texture.height, previewSize.width, previewSize.height)
            manager.openCamera(id, object : CameraDevice.StateCallback() {
                override fun onOpened(camera: CameraDevice) {
                    if (closed) { camera.close(); return }
                    device = camera
                    createSession(camera, previewSize)
                }
                override fun onDisconnected(camera: CameraDevice) {
                    camera.close(); device = null
                    main.post { if (!closed) onError("Camera disconnected") }
                }
                override fun onError(camera: CameraDevice, error: Int) {
                    camera.close(); device = null
                    main.post { if (!closed) onError("Camera unavailable ($error)") }
                }
            }, handler)
        } catch (e: Exception) {
            onError(e.message?.take(120) ?: "Camera permission or hardware unavailable")
        }
    }

    private fun configureTransform(viewW: Int, viewH: Int, previewW: Int, previewH: Int) {
        if (viewW <= 0 || viewH <= 0 || previewW <= 0 || previewH <= 0) return
        val rotation = texture.display?.rotation ?: Surface.ROTATION_0
        val matrix = Matrix()
        val viewRect = android.graphics.RectF(0f, 0f, viewW.toFloat(), viewH.toFloat())
        val bufferRect = android.graphics.RectF(0f, 0f, previewH.toFloat(), previewW.toFloat())
        val centerX = viewRect.centerX(); val centerY = viewRect.centerY()
        if (rotation == Surface.ROTATION_90 || rotation == Surface.ROTATION_270) {
            bufferRect.offset(centerX - bufferRect.centerX(), centerY - bufferRect.centerY())
            matrix.setRectToRect(viewRect, bufferRect, Matrix.ScaleToFit.FILL)
            val scale = maxOf(viewH.toFloat() / previewH, viewW.toFloat() / previewW)
            matrix.postScale(scale, scale, centerX, centerY)
            matrix.postRotate(90f * (rotation - 2), centerX, centerY)
        } else if (rotation == Surface.ROTATION_180) {
            matrix.postRotate(180f, centerX, centerY)
        }
        main.post { texture.setTransform(matrix) }
    }

    private fun createSession(camera: CameraDevice, previewSize: android.util.Size) {
        val surfaceTexture = texture.surfaceTexture ?: return
        surfaceTexture.setDefaultBufferSize(previewSize.width, previewSize.height)
        val previewSurface = Surface(surfaceTexture).also { previewTarget = it }
        val surfaces = listOf(previewSurface, analysisReader!!.surface, captureReader!!.surface)
        try {
            @Suppress("DEPRECATION")
            camera.createCaptureSession(surfaces, object : CameraCaptureSession.StateCallback() {
                override fun onConfigured(s: CameraCaptureSession) {
                    if (closed) { s.close(); return }
                    session = s
                    try {
                        val request = camera.createCaptureRequest(CameraDevice.TEMPLATE_PREVIEW)
                        request.addTarget(previewSurface)
                        request.addTarget(analysisReader!!.surface)
                        val af = deviceCharacteristics(camera.id)?.get(CameraCharacteristics.CONTROL_AF_AVAILABLE_MODES)
                        if (af != null && af.any { it == CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE }) {
                            request.set(CaptureRequest.CONTROL_AF_MODE, CaptureRequest.CONTROL_AF_MODE_CONTINUOUS_PICTURE)
                        }
                        request.set(CaptureRequest.FLASH_MODE,
                            if (flash) CaptureRequest.FLASH_MODE_TORCH else CaptureRequest.FLASH_MODE_OFF)
                        s.setRepeatingRequest(request.build(), null, handler)
                    } catch (e: Exception) {
                        main.post { if (!closed) onError("Camera preview failed") }
                    }
                }
                override fun onConfigureFailed(s: CameraCaptureSession) {
                    main.post { if (!closed) onError("Camera session could not start") }
                }
            }, handler)
        } catch (e: Exception) {
            main.post { if (!closed) onError("Camera session could not start") }
        }
    }

    private fun deviceCharacteristics(id: String): CameraCharacteristics? = runCatching {
        (context.getSystemService(Context.CAMERA_SERVICE) as CameraManager).getCameraCharacteristics(id)
    }.getOrNull()

    private fun analyze(reader: ImageReader) {
        val image = runCatching { reader.acquireLatestImage() }.getOrNull() ?: return
        try {
            val now = System.currentTimeMillis()
            if (now - lastAnalysis < 350 || capturing) return
            lastAnalysis = now
            val plane = image.planes[0]
            val buffer = plane.buffer
            val data = ByteArray(buffer.remaining())
            buffer.get(data)
            if (onQr != null) {
                val source = PlanarYUVLuminanceSource(data, plane.rowStride, image.height,
                    0, 0, image.width, image.height, false)
                val code = QRCodeReader().decode(BinaryBitmap(HybridBinarizer(source))).text
                main.post { if (!closed) onQr.invoke(code.trim()) }
                return
            }
            val result = DocumentImaging.detectDocumentCornersFromLuma(data, image.width, image.height, plane.rowStride)
            main.post {
                if (closed) return@post
                if (result == null) {
                    detected.clear()
                    if (++emptyFrames >= 2) needsNewPage = false
                } else {
                    emptyFrames = 0
                    detected.addLast(result.corners to now)
                    while (detected.size > 3) detected.removeFirst()
                }
                val rotation = (sensorOrientation - (texture.display?.rotation ?: 0)*90 + 360)%360
                onPreviewCorners(result?.corners?.let { corners ->
                    val points = corners.points().map { p ->
                        when (rotation) {
                            90 -> Offset(1-p.y,p.x)
                            180 -> Offset(1-p.x,1-p.y)
                            270 -> Offset(p.y,1-p.x)
                            else -> p
                        }
                    }
                    val start = (4-rotation/90)%4
                    DocumentCorners(points[start],points[(start+1)%4],points[(start+2)%4],points[(start+3)%4])
                })
            }
        } catch (_: Exception) {
        } finally {
            image.close()
        }
    }

    fun capture() {
        if (capturing) return
        val camera = device ?: return
        val s = session ?: return
        detected.clear()
        capturing = true
        emptyFrames = 0
        needsNewPage = true
        try {
            val request = camera.createCaptureRequest(CameraDevice.TEMPLATE_STILL_CAPTURE)
            request.addTarget(captureReader!!.surface)
            val rotation = texture.display?.rotation ?: Surface.ROTATION_0
            val jpegRotation = when (rotation) {
                Surface.ROTATION_90 -> 90
                Surface.ROTATION_180 -> 180
                Surface.ROTATION_270 -> 270
                else -> 0
            }
            val degrees = (sensorOrientation - jpegRotation + 360) % 360
            request.set(CaptureRequest.JPEG_ORIENTATION, degrees)
            request.set(CaptureRequest.FLASH_MODE,
                if (flash) CaptureRequest.FLASH_MODE_TORCH else CaptureRequest.FLASH_MODE_OFF)
            if (flash) request.set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON)
            request.set(CaptureRequest.CONTROL_MODE, CaptureRequest.CONTROL_MODE_AUTO)
            s.capture(request.build(), object : CameraCaptureSession.CaptureCallback() {
                override fun onCaptureStarted(session: CameraCaptureSession, request: CaptureRequest,
                                              timestamp: Long, frameNumber: Long) {
                    main.post { if (!closed) onShutter() }
                }
                override fun onCaptureFailed(session: CameraCaptureSession, request: CaptureRequest, failure: CaptureFailure) {
                    capturing = false
                    main.post { needsNewPage = false; if (!closed) onError("Capture failed. Try again.") }
                }
            }, handler)
        } catch (e: Exception) {
            capturing = false
            main.post { needsNewPage = false; if (!closed) onError("Capture failed") }
        }
    }

    fun autoReady(): Boolean {
        if (capturing || needsNewPage) return false
        val now = System.currentTimeMillis()
        while (detected.isNotEmpty() && now - detected.first().second > 2600) detected.removeFirst()
        return detected.size >= 3 && detected.takeLast(3).all { (c, t) ->
            now - t < 1500 && c.points().zip(detected.last().first.points()).all { (a, b) ->
                kotlin.math.abs(a.x - b.x) < .04f && kotlin.math.abs(a.y - b.y) < .04f
            }
        }
    }
}

@Composable
internal fun CameraScanner(
    autoCapture: Boolean,
    flash: Boolean,
    onGallery: (() -> Unit)? = null,
    onQr: ((String) -> Unit)? = null,
    onCaptured: (Bitmap, DocumentCorners) -> Unit,
    onError: (String) -> Unit,
    onPreviewCorners: (DocumentCorners?) -> Unit = {}
) {
    val context = LocalContext.current
    var granted by remember {
        mutableStateOf(context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED)
    }
    val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { ok ->
        granted = ok
        if (!ok) onError("Camera permission is needed to scan documents")
    }
    LaunchedEffect(Unit) {
        if (!granted) launcher.launch(Manifest.permission.CAMERA)
    }
    if (!granted) {
        Box(Modifier.fillMaxSize().background(ComposeColor.Black), contentAlignment = Alignment.Center) {
            Column(horizontalAlignment = Alignment.CenterHorizontally) {
                Text("Camera permission required for live scanning", color = ComposeColor.White)
                Spacer(Modifier.height(8.dp))
                Button(onClick = { launcher.launch(Manifest.permission.CAMERA) }) { Text("Allow camera") }
            }
        }
        return
    }
    var processing by remember { mutableStateOf(false) }
    var corners by remember { mutableStateOf<DocumentCorners?>(null) }
    var error by remember { mutableStateOf("") }
    var controller by remember { mutableStateOf<CameraController?>(null) }
    var lastAuto by remember { mutableLongStateOf(0L) }
    LaunchedEffect(controller, flash) {
        controller?.setFlashEnabled(flash)
    }
    val lifecycle = androidx.lifecycle.compose.LocalLifecycleOwner.current.lifecycle
    var resumed by remember { mutableStateOf(false) }
    DisposableEffect(lifecycle) {
        val observer = androidx.lifecycle.LifecycleEventObserver { _, _ ->
            resumed = lifecycle.currentState.isAtLeast(androidx.lifecycle.Lifecycle.State.RESUMED)
            if (!resumed) {
                processing = false
                controller?.stop()
                controller = null
                corners = null
            }
        }
        lifecycle.addObserver(observer)
        onDispose {
            lifecycle.removeObserver(observer)
            controller?.stop()
        }
    }
    if (!resumed) return
    val captureCallback by rememberUpdatedState(onCaptured)
    MainThreadAutoCapture(autoCapture, controller, { lastAuto }) { lastAuto = System.currentTimeMillis() }
    val landscape = androidx.compose.ui.platform.LocalConfiguration.current.orientation ==
        android.content.res.Configuration.ORIENTATION_LANDSCAPE
    Box(Modifier.fillMaxSize().background(ComposeColor.Black)) {
        val space = when {
            onQr != null -> Modifier
            landscape -> Modifier.padding(horizontal = 92.dp)
            else -> Modifier.padding(bottom = 92.dp)
        }
        Box(space.fillMaxSize(), contentAlignment = Alignment.Center) {
            Box(Modifier.aspectRatio(if (landscape) 4f/3f else 3f/4f)) {
                androidx.compose.ui.viewinterop.AndroidView(
                    factory = { ctx ->
                        TextureView(ctx).apply {
                            addOnAttachStateChangeListener(object : android.view.View.OnAttachStateChangeListener {
                                override fun onViewAttachedToWindow(v: android.view.View) {
                                    val c = CameraController(ctx, this@apply,
                                        onPreviewCorners = { c2 ->
                                            corners = c2
                                            onPreviewCorners(c2)
                                        },
                                        onQr = onQr,
                                        onShutter = {
                                            processing = true
                                            performHapticFeedback(android.view.HapticFeedbackConstants.CONFIRM)
                                        },
                                        onPhoto = { bitmap, crop -> captureCallback(bitmap,crop) },
                                        onError = { msg -> processing = false; error = msg; onError(msg) })
                                    controller = c
                                    c.start()
                                }
                                override fun onViewDetachedFromWindow(v: android.view.View) {
                                    controller?.stop(); controller = null
                                }
                            })
                        }
                    },
                    modifier = Modifier.fillMaxSize()
                )
                Canvas(Modifier.fillMaxSize()) {
                    val c = corners ?: return@Canvas
                    val pts = c.points().map { Offset(it.x * size.width, it.y * size.height) }
                    val path = Path().apply {
                        moveTo(pts[0].x, pts[0].y)
                        for (i in 1 until pts.size) lineTo(pts[i].x, pts[i].y)
                        close()
                    }
                    drawPath(path, ComposeColor(0xFF58E0B5), style = Stroke(width = 4f))
                    for (p in pts) drawCircle(ComposeColor.White, 7f, p)
                }
                if (processing) {
                    Box(Modifier.fillMaxSize().background(ComposeColor.White.copy(alpha = .32f)),
                        contentAlignment = Alignment.Center) { CircularProgressIndicator() }
                }
            }
            if (error.isNotBlank()) {
                Surface(Modifier.align(Alignment.TopCenter).padding(12.dp),
                    color = ComposeColor(0xCC331111), shape = MaterialTheme.shapes.medium) {
                    Text(error, color = ComposeColor.White, modifier = Modifier.padding(10.dp))
                }
            }
            if (autoCapture) {
                Surface(Modifier.align(Alignment.BottomCenter).padding(bottom = 8.dp),
                    color = ComposeColor(0xAA111111), shape = MaterialTheme.shapes.small) {
                    Text(if (controller?.needsNewPage == true) "Lift the page out of view to rearm, or tap capture"
                        else "Auto capture · hold steady over the document", color = ComposeColor.White,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp))
                }
            }
        }
        if (onQr == null) {
            val capture = if (landscape) Alignment.CenterEnd else Alignment.BottomCenter
            val gallery = if (landscape) Alignment.CenterStart else Alignment.BottomStart
            if (onGallery != null) TextButton(enabled = !processing, onClick = onGallery,
                modifier = Modifier.align(gallery).padding(start = 8.dp, bottom = if (landscape) 0.dp else 22.dp)) {
                Text("Gallery", color = ComposeColor.White)
            }
            Box(Modifier.align(capture).padding(10.dp).semantics { contentDescription = "Capture" }
                .size(72.dp).background(ComposeColor.White.copy(alpha = .92f), CircleShape)
                .padding(7.dp).background(ComposeColor(0xFF161922), CircleShape)
                .clickable(enabled = !processing) { controller?.capture() }) {
                Box(Modifier.align(Alignment.Center).size(48.dp)
                    .background(ComposeColor.White, CircleShape))
            }
        }
    }
}

@Composable
private fun MainThreadAutoCapture(
    enabled: Boolean,
    controller: CameraController?,
    lastAuto: () -> Long,
    onTriggered: () -> Unit
) {
    if (!enabled || controller == null) return
    LaunchedEffect(enabled, controller) {
        while (true) {
            kotlinx.coroutines.delay(700)
            if (controller.autoReady() && System.currentTimeMillis() - lastAuto() > 2400) {
                onTriggered()
                controller.capture()
            }
        }
    }
}
