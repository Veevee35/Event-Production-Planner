package com.tenthson.crew;

import java.util.*;
import java.util.concurrent.*;

/** Android playback and capture boundary, at the actual 644-byte relay framing. */
final class CrewAudio {
    final BlockingQueue<byte[]> frames = new LinkedBlockingQueue<>();
    volatile boolean live;
    volatile long interrupt;
    volatile Map<Long,Float> gains;
    volatile Set<Long> feeds;
    volatile float programGain;
    boolean start() { return true; }
    void talk(boolean enable) { live = enable; }
    void receive(byte[] frame) { frames.offer(frame); }
    void levels(Map<Long,Float> gains, Set<Long> feeds, long interrupt, float programGain) {
        this.gains = gains;
        this.feeds = feeds;
        this.interrupt = interrupt;
        this.programGain = programGain;
    }
    void close() { live = false; flush(); }
    void flush() { frames.clear(); }
}
