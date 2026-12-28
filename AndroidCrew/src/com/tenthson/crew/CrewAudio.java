package com.tenthson.crew;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioFocusRequest;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioRecord;
import android.media.AudioTrack;
import android.media.MediaRecorder;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;

import java.util.ArrayDeque;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.Map;
import java.util.Set;

/** One foreground voice session. Only the protocol can authorize transmission. */
final class CrewAudio implements AutoCloseable {
    interface Listener {
        void sendPcm(byte[] frame);
        void audioStopped(String reason);
    }

    // ShowServer/channels.py raw mode, 20 ms signed little-endian mono.
    private static final int RATE = 16000, SAMPLES = 320, BYTES = 640;
    private final AudioManager manager;
    private final Listener listener;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Object micLock = new Object();
    private volatile Session active;
    private boolean loud;

    CrewAudio(Context context, Listener listener) {
        manager = context.getSystemService(AudioManager.class);
        this.listener = listener;
    }

    // Each connection gets its own mixer, capture gate and focus callback.
    // A late callback or a buffered read from a previous show cannot revive it.
    private final class Session extends AudioDeviceCallback {
        final Mixer mixer = new Mixer();
        final AudioAttributes attributes = new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build();
        final AudioFocusRequest focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(attributes).setWillPauseWhenDucked(true)
                .setOnAudioFocusChangeListener(change -> {
                    if (change < 0) fail("Audio interrupted. Rejoin voice when ready.");
                }, main).build();
        AudioTrack output;
        boolean hasFocus, modeSet, watching, legacySco;
        int headset = -1;
        volatile boolean speaking, stopped;
        volatile long take;
        volatile int discard;

        synchronized void gate(boolean on) {
            if (stopped || speaking == on) return;
            take++;
            speaking = on;
            notifyAll();
        }

        synchronized void halt() {
            stopped = true;
            speaking = false;
            take++;
            notifyAll();
        }

        void fail(String message) {
            halt();
            main.post(() -> {
                if (active != this) return;
                close();
                listener.audioStopped(message);
            });
        }

        @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] devices) {
            if (stopped || active != this) return;
            for (AudioDeviceInfo d : devices) {
                if (d.getId() == headset) {
                    fail("Headset disconnected. Rejoin voice to choose a new output.");
                    return;
                }
            }
            chooseRoute();
        }

        @Override public void onAudioDevicesAdded(AudioDeviceInfo[] devices) {
            if (!stopped && active == this) chooseRoute();
        }

        @SuppressWarnings("deprecation")
        void chooseRoute() {
            try {
                AudioDeviceInfo best = null;
                if (Build.VERSION.SDK_INT >= 31) {
                    for (AudioDeviceInfo d : manager.getAvailableCommunicationDevices()) {
                        if (rank(d) > rank(best)) best = d;
                    }
                    if (best == null || !manager.setCommunicationDevice(best)) {
                        fail("No matching audio output. Check your headset or speaker setting.");
                        return;
                    }
                } else {
                    for (AudioDeviceInfo d : manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
                        if (rank(d) > rank(best)) best = d;
                    }
                    boolean sco = best != null && best.getType() == AudioDeviceInfo.TYPE_BLUETOOTH_SCO;
                    if (legacySco && !sco) manager.stopBluetoothSco();
                    if (!legacySco && sco) manager.startBluetoothSco();
                    legacySco = sco;
                    manager.setSpeakerphoneOn(loud);
                }
                headset = rank(best) >= 2 ? best.getId() : -1;
            } catch (RuntimeException e) {
                fail("Audio output unavailable. Check headset access and rejoin voice.");
            }
        }

        int rank(AudioDeviceInfo device) {
            if (device == null) return 0;
            int type = device.getType();
            if (loud) return type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER ? 1 : 0;
            switch (type) {
                case AudioDeviceInfo.TYPE_USB_HEADSET:
                case AudioDeviceInfo.TYPE_USB_DEVICE:
                case AudioDeviceInfo.TYPE_WIRED_HEADSET:
                case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: return 3;
                case AudioDeviceInfo.TYPE_BLUETOOTH_SCO:
                case AudioDeviceInfo.TYPE_BLE_HEADSET:
                case AudioDeviceInfo.TYPE_HEARING_AID: return 2;
                case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE: return 1;
                default: return 0;
            }
        }

        void playback() {
            try {
                Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO);
                short[] samples = new short[SAMPLES];
                int previous = 0;
                while (!stopped) {
                    if (previous != discard) {
                        previous = discard;
                        output.pause();
                        output.flush();
                        if (stopped) break;
                        output.play();
                    }
                    mixer.render(samples);
                    int offset = 0;
                    while (!stopped && previous == discard && offset < SAMPLES) {
                        int n = output.write(samples, offset, SAMPLES - offset, AudioTrack.WRITE_BLOCKING);
                        if (n <= 0) throw new IllegalStateException();
                        offset += n;
                    }
                }
            } catch (RuntimeException e) {
                if (!stopped) fail("Audio output stopped. Check your device and rejoin voice.");
            } finally {
                output.release();
            }
        }

        void capture() {
            try {
                Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO);
                while (!stopped) {
                    long current;
                    synchronized (this) {
                        while (!speaking && !stopped) wait();
                        current = take;
                    }
                    synchronized (micLock) {
                        if (speaking && current == take) record(current);
                    }
                }
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                if (!stopped) fail("Recording interrupted. Rejoin voice.");
            } catch (RuntimeException e) {
                if (!stopped) fail("Microphone unavailable. Check microphone access and rejoin voice.");
            }
        }

        // One recorder per open-mic interval. Never queue or reuse samples
        // after a mute, hold release, call boundary or socket disconnect.
        void record(long current) {
            final int input = AudioFormat.CHANNEL_IN_MONO, pcm = AudioFormat.ENCODING_PCM_16BIT;
            int minimum = AudioRecord.getMinBufferSize(RATE, input, pcm);
            if (minimum <= 0) throw new IllegalStateException();
            AudioRecord mic = new AudioRecord(MediaRecorder.AudioSource.VOICE_COMMUNICATION,
                    RATE, input, pcm, Math.max(minimum, BYTES * 3));
            try {
                if (!speaking || take != current) return;
                mic.startRecording();
                if (mic.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING)
                    throw new IllegalStateException();
                while (speaking && take == current) {
                    byte[] frame = new byte[BYTES];
                    int offset = 0;
                    while (offset < BYTES && speaking && take == current) {
                        int n = mic.read(frame, offset, BYTES - offset, AudioRecord.READ_BLOCKING);
                        if (n <= 0) throw new IllegalStateException();
                        offset += n;
                    }
                    // Serialize the final check and enqueue with gate(). A late
                    // Whisper frame must never be sent on a new crew route.
                    synchronized (this) {
                        if (speaking && take == current) listener.sendPcm(frame);
                    }
                }
            } finally {
                mic.release();
            }
        }
    }

    boolean start() {
        if (active != null) return !active.stopped;
        Session s = new Session();
        active = s;
        try {
            if (manager.requestAudioFocus(s.focus) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED)
                throw new IllegalStateException();
            s.hasFocus = true;
            manager.setMode(AudioManager.MODE_IN_COMMUNICATION);
            s.modeSet = true;
            s.chooseRoute();
            if (s.stopped) throw new IllegalStateException();
            manager.registerAudioDeviceCallback(s, main);
            s.watching = true;
            int channel = AudioFormat.CHANNEL_OUT_MONO, pcm = AudioFormat.ENCODING_PCM_16BIT;
            int minimum = AudioTrack.getMinBufferSize(RATE, channel, pcm);
            if (minimum <= 0) throw new IllegalStateException();
            s.output = new AudioTrack.Builder().setAudioAttributes(s.attributes)
                    .setAudioFormat(new AudioFormat.Builder().setSampleRate(RATE)
                            .setEncoding(pcm).setChannelMask(channel).build())
                    .setBufferSizeInBytes(Math.max(BYTES * 2, minimum))
                    .setTransferMode(AudioTrack.MODE_STREAM).build();
            s.output.play();
            new Thread(s::capture, "Crew microphone").start();
            new Thread(s::playback, "Crew return").start();
            return true;
        } catch (RuntimeException e) {
            if (s.output != null) s.output.release();
            close();
            return false;
        }
    }

    void speaker(boolean enabled) {
        loud = enabled;
        Session s = active;
        if (s != null && !s.stopped) s.chooseRoute();
    }

    String route() {
        Session s = active;
        if (s == null || s.stopped || s.output == null) return "Audio off";
        try {
            AudioDeviceInfo device = s.output.getRoutedDevice();
            if (device == null) return "Connecting audio";
            switch (device.getType()) {
                case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE: return "Earpiece";
                case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return "Speaker";
                case AudioDeviceInfo.TYPE_BLUETOOTH_SCO:
                case AudioDeviceInfo.TYPE_BLE_HEADSET: return "Bluetooth";
                case AudioDeviceInfo.TYPE_WIRED_HEADSET:
                case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: return "Headphones";
                case AudioDeviceInfo.TYPE_USB_HEADSET:
                case AudioDeviceInfo.TYPE_USB_DEVICE: return "USB headset";
                default: return "System audio";
            }
        } catch (RuntimeException ignored) { return "Audio off"; }
    }

    void talk(boolean enabled) {
        Session s = active;
        if (s != null) s.gate(enabled);
    }

    void receive(byte[] wire) {
        Session s = active;
        if (s != null && !s.stopped) s.mixer.receive(wire);
    }

    void levels(Map<Long, Float> gain, Set<Long> program, long ifb, float volume) {
        Session s = active;
        if (s != null) s.mixer.levels(gain, program, ifb, volume);
    }

    void flush() {
        Session s = active;
        if (s != null) {
            s.mixer.flush();
            s.discard++;
        }
    }

    @Override @SuppressWarnings("deprecation")
    public void close() {
        Session s = active;
        if (s == null) return;
        active = null;
        s.halt();
        if (s.watching) manager.unregisterAudioDeviceCallback(s);
        if (s.modeSet) {
            try {
                if (Build.VERSION.SDK_INT >= 31) manager.clearCommunicationDevice();
                else {
                    if (s.legacySco) manager.stopBluetoothSco();
                    manager.setSpeakerphoneOn(false);
                }
            } catch (RuntimeException ignored) { }
            manager.setMode(AudioManager.MODE_NORMAL);
        }
        if (s.hasFocus) manager.abandonAudioFocusRequest(s.focus);
    }

    static final class Mixer {
        private static final class Channel {
            final ArrayDeque<byte[]> queue = new ArrayDeque<>();
            boolean ready;
        }

        private final Map<Long, Channel> channels = new HashMap<>();
        private final float[] sum = new float[SAMPLES];
        private Map<Long, Float> gains = Collections.emptyMap();
        private Set<Long> program = Collections.emptySet();
        private long ifb;
        private float volume = 1f, duck = 1f, limiter = 1f;

        synchronized void levels(Map<Long, Float> gain, Set<Long> feeds, long interrupt, float level) {
            // Retire only the departed source. Ending a Whisper must not
            // interrupt other speakers or drain the running program return.
            channels.keySet().retainAll(gain.keySet());
            gains = new HashMap<>(gain);
            program = new HashSet<>(feeds);
            ifb = interrupt;
            volume = normalize(level);
        }

        private static float normalize(float gain) {
            return gain > 0 ? Math.min(1.5f, gain) : 0;
        }

        synchronized void flush() {
            channels.clear();
            duck = limiter = 1f;
        }

        synchronized void receive(byte[] wire) {
            if (wire == null || wire.length != BYTES + 4) return;
            long id = (wire[0] & 255) | (wire[1] & 255) << 8 | (wire[2] & 255) << 16
                    | (wire[3] & 255L) << 24;
            if (id == 0) return;
            Channel c = channels.get(id);
            if (c == null) {
                if (channels.size() >= 128) return;
                channels.put(id, c = new Channel());
            }
            // Prefer current speech to stale bursts after a Wi-Fi stall.
            if (c.queue.size() >= 6) c.queue.clear();
            c.queue.addLast(wire.clone());
        }

        synchronized void render(short[] output) {
            java.util.Arrays.fill(sum, 0);
            boolean interrupt = channels.containsKey(ifb);
            float target = interrupt ? .2f : 1f;
            float next = duck + (target - duck) * (interrupt ? .92f : .12f);
            Iterator<Map.Entry<Long, Channel>> it = channels.entrySet().iterator();
            while (it.hasNext()) {
                Map.Entry<Long, Channel> entry = it.next();
                Channel c = entry.getValue();
                // Buffer a single frame initially for packet jitter.
                if (!c.ready) {
                    c.ready = true;
                    if (c.queue.size() < 2) continue;
                }
                byte[] packet = c.queue.removeFirst();
                if (c.queue.isEmpty()) it.remove();
                Long id = entry.getKey();
                Float level = gains.get(id);
                float gain = level == null ? 1f : normalize(level);
                boolean pgm = program.contains(id);
                if (pgm) gain *= volume;
                for (int i = 0, j = 4; i < SAMPLES; i++, j += 2) {
                    int pcm = (packet[j] & 255) | packet[j + 1] << 8;
                    float scale = pgm ? duck + (next - duck) * i / SAMPLES : 1f;
                    sum[i] += pcm * gain * scale;
                }
            }
            duck = next;
            float peak = 1f;
            for (float sample : sum) peak = Math.max(peak, Math.abs(sample));
            limiter = Math.min(30000f / peak, limiter + (1f - limiter) * .12f);
            for (int i = 0; i < SAMPLES; i++) output[i] = (short) Math.round(sum[i] * limiter);
        }
    }
}
