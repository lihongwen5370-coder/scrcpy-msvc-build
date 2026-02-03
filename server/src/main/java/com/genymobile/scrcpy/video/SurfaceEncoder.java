package com.genymobile.scrcpy.video;

import com.genymobile.scrcpy.AndroidVersions;
import com.genymobile.scrcpy.AsyncProcessor;
import com.genymobile.scrcpy.Options;
import com.genymobile.scrcpy.device.ConfigurationException;
import com.genymobile.scrcpy.device.Size;
import com.genymobile.scrcpy.device.Streamer;
import com.genymobile.scrcpy.util.Codec;
import com.genymobile.scrcpy.util.CodecOption;
import com.genymobile.scrcpy.util.CodecUtils;
import com.genymobile.scrcpy.util.IO;
import com.genymobile.scrcpy.util.Ln;
import com.genymobile.scrcpy.util.LogUtils;

import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaFormat;
import android.os.Build;
import android.os.Looper;
import android.os.SystemClock;
import android.view.Surface;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

public class SurfaceEncoder implements AsyncProcessor {

    private static final int DEFAULT_I_FRAME_INTERVAL = 2; // seconds (reduced from 10 for faster TCP client startup)
    private static final int REPEAT_FRAME_DELAY_US = 100_000; // repeat after 100ms
    private static final long KEYFRAME_REQUEST_INTERVAL_MS = 1500;
    private static final String KEY_MAX_FPS_TO_ENCODER = "max-fps-to-encoder";

    // Keep the values in descending order
    private static final int[] MAX_SIZE_FALLBACK = {2560, 1920, 1600, 1280, 1024, 800};
    private static final int MAX_CONSECUTIVE_ERRORS = 3;

    private final SurfaceCapture capture;
    private final Streamer streamer;
    private final String encoderName;
    private final List<CodecOption> codecOptions;
    private final int videoBitRate;
    private final float maxFps;
    private final int iFrameInterval;
    private final boolean downsizeOnError;

    private boolean firstFrameSent;
    private int consecutiveErrors;
    private long lastKeyframeMs = -1;
    private long lastKeyframeRequestMs = -1;
    private final Object codecLock = new Object();
    private MediaCodec runningCodec;

    private Thread thread;
    private final AtomicBoolean stopped = new AtomicBoolean();

    private final CaptureReset reset = new CaptureReset();

    public SurfaceEncoder(SurfaceCapture capture, Streamer streamer, Options options) {
        this.capture = capture;
        this.streamer = streamer;
        this.videoBitRate = options.getVideoBitRate();
        this.maxFps = options.getMaxFps();
        this.iFrameInterval = options.getIFrameInterval();
        this.codecOptions = options.getVideoCodecOptions();
        this.encoderName = options.getVideoEncoder();
        this.downsizeOnError = options.getDownsizeOnError();
    }

    private void streamCapture() throws IOException, ConfigurationException {
        Codec codec = streamer.getCodec();
        MediaCodec mediaCodec = createMediaCodec(codec, encoderName);
        MediaFormat format = createFormat(codec.getMimeType(), videoBitRate, maxFps, iFrameInterval, codecOptions);

        capture.init(reset);

        try {
            boolean alive;
            boolean headerWritten = false;

            do {
                reset.consumeReset(); // If a capture reset was requested, it is implicitly fulfilled
                capture.prepare();
                Size size = capture.getSize();
                if (!headerWritten) {
                    streamer.writeVideoHeader(size);
                    headerWritten = true;
                }

                format.setInteger(MediaFormat.KEY_WIDTH, size.getWidth());
                format.setInteger(MediaFormat.KEY_HEIGHT, size.getHeight());

                Surface surface = null;
                boolean mediaCodecStarted = false;
                boolean captureStarted = false;
                try {
                    mediaCodec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
                    surface = mediaCodec.createInputSurface();

                    capture.start(surface);
                    captureStarted = true;

                    mediaCodec.start();
                    mediaCodecStarted = true;
                    setRunningCodec(mediaCodec);

                    // Request an I-frame immediately after starting to ensure we have a keyframe available
                    lastKeyframeMs = -1;
                    lastKeyframeRequestMs = -1;
                    requestSyncFrame(mediaCodec);

                    // Set the MediaCodec instance to "interrupt" (by signaling an EOS) on reset
                    reset.setRunningMediaCodec(mediaCodec);

                    if (stopped.get()) {
                        alive = false;
                    } else {
                        boolean resetRequested = reset.consumeReset();
                        if (!resetRequested) {
                            // If a reset is requested during encode(), it will interrupt the encoding by an EOS
                            encode(mediaCodec, streamer);
                        }
                        // The capture might have been closed internally (for example if the camera is disconnected)
                        alive = !stopped.get() && !capture.isClosed();
                    }
                } catch (IllegalStateException | IllegalArgumentException | IOException e) {
                    if (IO.isBrokenPipe(e)) {
                        // Do not retry on broken pipe, which is expected on close because the socket is closed by the client
                        throw e;
                    }
                    Ln.e("Capture/encoding error: " + e.getClass().getName() + ": " + e.getMessage());
                    if (!prepareRetry(size)) {
                        throw e;
                    }
                    alive = true;
                } finally {
                    setRunningCodec(null);
                    reset.setRunningMediaCodec(null);
                    if (captureStarted) {
                        capture.stop();
                    }
                    if (mediaCodecStarted) {
                        try {
                            mediaCodec.stop();
                        } catch (IllegalStateException e) {
                            // ignore (just in case)
                        }
                    }
                    mediaCodec.reset();
                    if (surface != null) {
                        surface.release();
                    }
                }
            } while (alive);
        } finally {
            mediaCodec.release();
            capture.release();
        }
    }

    private boolean prepareRetry(Size currentSize) {
        if (firstFrameSent) {
            ++consecutiveErrors;
            if (consecutiveErrors >= MAX_CONSECUTIVE_ERRORS) {
                // Definitively fail
                return false;
            }

            // Wait a bit to increase the probability that retrying will fix the problem
            SystemClock.sleep(50);
            return true;
        }

        if (!downsizeOnError) {
            // Must fail immediately
            return false;
        }

        // Downsizing on error is only enabled if an encoding failure occurs before the first frame (downsizing later could be surprising)

        int newMaxSize = chooseMaxSizeFallback(currentSize);
        if (newMaxSize == 0) {
            // Must definitively fail
            return false;
        }

        boolean accepted = capture.setMaxSize(newMaxSize);
        if (!accepted) {
            return false;
        }

        // Retry with a smaller size
        Ln.i("Retrying with -m" + newMaxSize + "...");
        return true;
    }

    private static int chooseMaxSizeFallback(Size failedSize) {
        int currentMaxSize = Math.max(failedSize.getWidth(), failedSize.getHeight());
        for (int value : MAX_SIZE_FALLBACK) {
            if (value < currentMaxSize) {
                // We found a smaller value to reduce the video size
                return value;
            }
        }
        // No fallback, fail definitively
        return 0;
    }

    private void encode(MediaCodec codec, Streamer streamer) throws IOException {
        MediaCodec.BufferInfo bufferInfo = new MediaCodec.BufferInfo();
        Codec streamCodec = streamer.getCodec();

        boolean eos;
        do {
            int outputBufferId = codec.dequeueOutputBuffer(bufferInfo, -1);
            try {
                eos = (bufferInfo.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
                // On EOS, there might be data or not, depending on bufferInfo.size
                if (outputBufferId >= 0 && bufferInfo.size > 0) {
                    ByteBuffer codecBuffer = codec.getOutputBuffer(outputBufferId);
                    if (codecBuffer == null) {
                        continue;
                    }

                    boolean isConfig = (bufferInfo.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0;
                    if (!isConfig) {
                        // If this is not a config packet, then it contains a frame
                        firstFrameSent = true;
                        consecutiveErrors = 0;
                    }

                    ByteBuffer outputBuffer = codecBuffer.duplicate();
                    outputBuffer.position(bufferInfo.offset);
                    outputBuffer.limit(bufferInfo.offset + bufferInfo.size);

                    boolean keyFrame = (bufferInfo.flags & MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0;
                    if (!keyFrame && !isConfig && isKeyFrameByNal(streamCodec, outputBuffer)) {
                        keyFrame = true;
                    }

                    updateKeyframeState(codec, keyFrame, isConfig);
                    streamer.writePacket(outputBuffer, bufferInfo.presentationTimeUs, isConfig, keyFrame);
                }
            } finally {
                if (outputBufferId >= 0) {
                    codec.releaseOutputBuffer(outputBufferId, false);
                }
            }
        } while (!eos);
    }

    private void updateKeyframeState(MediaCodec codec, boolean keyFrame, boolean isConfig) {
        if (isConfig) {
            return;
        }
        long now = SystemClock.uptimeMillis();
        if (keyFrame) {
            lastKeyframeMs = now;
            return;
        }
        if (lastKeyframeRequestMs < 0 || now - lastKeyframeRequestMs >= KEYFRAME_REQUEST_INTERVAL_MS) {
            requestSyncFrame(codec);
        }
    }

    public void requestKeyframe() {
        MediaCodec codec;
        synchronized (codecLock) {
            codec = runningCodec;
        }
        if (codec == null) {
            return;
        }
        long now = SystemClock.uptimeMillis();
        if (lastKeyframeRequestMs >= 0 && now - lastKeyframeRequestMs < KEYFRAME_REQUEST_INTERVAL_MS) {
            return;
        }
        lastKeyframeRequestMs = now;
        requestSyncFrame(codec);
    }

    private void setRunningCodec(MediaCodec codec) {
        synchronized (codecLock) {
            runningCodec = codec;
        }
    }

    private void requestSyncFrame(MediaCodec codec) {
        try {
            android.os.Bundle params = new android.os.Bundle();
            params.putInt(android.media.MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0);
            codec.setParameters(params);
            lastKeyframeRequestMs = SystemClock.uptimeMillis();
        } catch (IllegalStateException e) {
            Ln.w("Could not request sync frame: " + e.getMessage());
        }
    }

    private static boolean isKeyFrameByNal(Codec codec, ByteBuffer buffer) {
        if (codec == null || buffer == null || buffer.remaining() < 1) {
            return false;
        }
        String mimeType = codec.getMimeType();
        if (MediaFormat.MIMETYPE_VIDEO_AVC.equals(mimeType)) {
            return containsH264Idr(buffer);
        }
        if (MediaFormat.MIMETYPE_VIDEO_HEVC.equals(mimeType)) {
            return containsH265Idr(buffer);
        }
        return false;
    }

    private static boolean containsH264Idr(ByteBuffer buffer) {
        return containsKeyframeAnnexB(buffer, true) || containsKeyframeAvcc(buffer, true);
    }

    private static boolean containsH265Idr(ByteBuffer buffer) {
        return containsKeyframeAnnexB(buffer, false) || containsKeyframeAvcc(buffer, false);
    }

    private static boolean containsKeyframeAnnexB(ByteBuffer buffer, boolean h264) {
        int offset = buffer.position();
        int limit = buffer.limit();
        for (int i = offset; i + 3 < limit; ++i) {
            if (buffer.get(i) == 0x00 && buffer.get(i + 1) == 0x00) {
                int startCodeLen = 0;
                if (buffer.get(i + 2) == 0x01) {
                    startCodeLen = 3;
                } else if (i + 3 < limit && buffer.get(i + 2) == 0x00 && buffer.get(i + 3) == 0x01) {
                    startCodeLen = 4;
                }
                if (startCodeLen == 0) {
                    continue;
                }
                int nalStart = i + startCodeLen;
                if (nalStart >= limit) {
                    continue;
                }
                int nalHeader = buffer.get(nalStart) & 0xff;
                if (isKeyframeNal(h264, nalHeader)) {
                    return true;
                }
            }
        }
        return false;
    }

    private static boolean containsKeyframeAvcc(ByteBuffer buffer, boolean h264) {
        int offset = buffer.position();
        int limit = buffer.limit();
        while (offset + 4 <= limit) {
            int nalSize = ((buffer.get(offset) & 0xff) << 24)
                    | ((buffer.get(offset + 1) & 0xff) << 16)
                    | ((buffer.get(offset + 2) & 0xff) << 8)
                    | (buffer.get(offset + 3) & 0xff);
            offset += 4;
            if (nalSize <= 0 || offset + nalSize > limit) {
                return false;
            }
            int nalHeader = buffer.get(offset) & 0xff;
            if (isKeyframeNal(h264, nalHeader)) {
                return true;
            }
            offset += nalSize;
        }
        return false;
    }

    private static boolean isKeyframeNal(boolean h264, int nalHeader) {
        if (h264) {
            int nalType = nalHeader & 0x1f;
            return nalType == 5;
        }
        int nalType = (nalHeader >> 1) & 0x3f;
        return nalType == 19 || nalType == 20 || nalType == 21;
    }

    private static MediaCodec createMediaCodec(Codec codec, String encoderName) throws IOException, ConfigurationException {
        if (encoderName != null) {
            Ln.d("Creating encoder by name: '" + encoderName + "'");
            try {
                MediaCodec mediaCodec = MediaCodec.createByCodecName(encoderName);
                String mimeType = Codec.getMimeType(mediaCodec);
                if (!codec.getMimeType().equals(mimeType)) {
                    Ln.e("Video encoder type for \"" + encoderName + "\" (" + mimeType + ") does not match codec type (" + codec.getMimeType() + ")");
                    throw new ConfigurationException("Incorrect encoder type: " + encoderName);
                }
                return mediaCodec;
            } catch (IllegalArgumentException e) {
                Ln.e("Video encoder '" + encoderName + "' for " + codec.getName() + " not found\n" + LogUtils.buildVideoEncoderListMessage());
                throw new ConfigurationException("Unknown encoder: " + encoderName);
            } catch (IOException e) {
                Ln.e("Could not create video encoder '" + encoderName + "' for " + codec.getName() + "\n" + LogUtils.buildVideoEncoderListMessage());
                throw e;
            }
        }

        try {
            MediaCodec mediaCodec = MediaCodec.createEncoderByType(codec.getMimeType());
            Ln.d("Using video encoder: '" + mediaCodec.getName() + "'");
            return mediaCodec;
        } catch (IOException | IllegalArgumentException e) {
            Ln.e("Could not create default video encoder for " + codec.getName() + "\n" + LogUtils.buildVideoEncoderListMessage());
            throw e;
        }
    }

    private static MediaFormat createFormat(String videoMimeType, int bitRate, float maxFps, int iFrameInterval,
                                            List<CodecOption> codecOptions) {
        MediaFormat format = new MediaFormat();
        format.setString(MediaFormat.KEY_MIME, videoMimeType);
        format.setInteger(MediaFormat.KEY_BIT_RATE, bitRate);
        // must be present to configure the encoder, but does not impact the actual frame rate, which is variable
        format.setInteger(MediaFormat.KEY_FRAME_RATE, 60);
        format.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
        if (Build.VERSION.SDK_INT >= AndroidVersions.API_24_ANDROID_7_0) {
            format.setInteger(MediaFormat.KEY_COLOR_RANGE, MediaFormat.COLOR_RANGE_LIMITED);
        }
        int resolvedIFrameInterval = iFrameInterval >= 0 ? iFrameInterval : DEFAULT_I_FRAME_INTERVAL;
        format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, resolvedIFrameInterval);
        // display the very first frame, and recover from bad quality when no new frames
        format.setLong(MediaFormat.KEY_REPEAT_PREVIOUS_FRAME_AFTER, REPEAT_FRAME_DELAY_US); // µs
        if (maxFps > 0) {
            // The key existed privately before Android 10:
            // <https://android.googlesource.com/platform/frameworks/base/+/625f0aad9f7a259b6881006ad8710adce57d1384%5E%21/>
            // <https://github.com/Genymobile/scrcpy/issues/488#issuecomment-567321437>
            format.setFloat(KEY_MAX_FPS_TO_ENCODER, maxFps);
        }

        if (codecOptions != null) {
            for (CodecOption option : codecOptions) {
                String key = option.getKey();
                Object value = option.getValue();
                CodecUtils.setCodecOption(format, key, value);
                Ln.d("Video codec option set: " + key + " (" + value.getClass().getSimpleName() + ") = " + value);
            }
        }

        return format;
    }

    @Override
    public void start(TerminationListener listener) {
        thread = new Thread(() -> {
            // Some devices (Meizu) deadlock if the video encoding thread has no Looper
            // <https://github.com/Genymobile/scrcpy/issues/4143>
            Looper.prepare();

            try {
                streamCapture();
            } catch (ConfigurationException e) {
                // Do not print stack trace, a user-friendly error-message has already been logged
            } catch (IOException e) {
                // Broken pipe is expected on close, because the socket is closed by the client
                if (!IO.isBrokenPipe(e)) {
                    Ln.e("Video encoding error", e);
                }
            } finally {
                Ln.d("Screen streaming stopped");
                listener.onTerminated(true);
            }
        }, "video");
        thread.start();
    }

    @Override
    public void stop() {
        if (thread != null) {
            stopped.set(true);
            reset.reset();
        }
    }

    @Override
    public void join() throws InterruptedException {
        if (thread != null) {
            thread.join();
        }
    }
}
