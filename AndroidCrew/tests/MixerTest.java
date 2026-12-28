package com.tenthson.crew;

import java.util.*;

/** Host JVM test. Compile this with CrewAudio.java and Android 36 android.jar on the classpath. */
public final class MixerTest {
    static final short[] samples = new short[320];
    static final CrewAudio.Mixer mix = new CrewAudio.Mixer();
    static byte[] pcm(long stream, int level) {
        byte[] p=new byte[644];
        for (int i=0; i<4; i++) p[i]=(byte)(stream >>> (8*i));
        for (int i=4; i<644; i+=2) {p[i]=(byte)level;p[i+1]=(byte)(level>>8);}
        return p;
    }
    static void verify(int expected) {
        mix.render(samples);
        for (short s : samples) if(s!=expected) throw new AssertionError(s+" != "+expected);
    }
    public static void main(String[] args) {
        mix.receive(null);mix.receive(new byte[643]);mix.receive(pcm(0,1200));verify(0);verify(0);
        mix.receive(pcm(1,-2304));verify(0);verify(-2304);verify(0);
        mix.receive(pcm(1,-25000));mix.receive(pcm(2,-26000));verify(0);verify(-30000);mix.flush();
        long high=0xFFFFFFFEL;
        HashMap<Long,Float> levels = new HashMap<>();
        levels.put(high,.5f); levels.put(2L,0f);
        mix.levels(levels,new HashSet<>(Arrays.asList(3L)),4L,.25f);
        mix.receive(pcm(high,1000));mix.receive(pcm(2,999));mix.receive(pcm(3,3000));verify(0);verify(1250);
        mix.receive(pcm(high,1000));mix.receive(pcm(3,4000));mix.receive(pcm(4,250));verify(0);
        mix.render(samples);
        if(samples[0]<1000 || samples[0]>1020 || samples[319]<950 || samples[319]>960) throw new AssertionError("ducking "+samples[0]+" "+samples[319]);
        mix.flush();mix.receive(pcm(1,1000));mix.flush();verify(0);verify(0);
        for (int i=0; i<7; i++) mix.receive(pcm(1,100+i));verify(0);verify(106);
        byte[] wire=pcm(1,1234); mix.receive(wire); Arrays.fill(wire,(byte)0); verify(0);verify(1234);
        for (int i=0; i<500; i++) {
            mix.receive(pcm(1,4200)); if(i==0) verify(0);else verify(4200);
        }
        verify(4200); verify(0);
        // The departed source is removed from the playout buffer without
        // losing queued voice on any of the other fourteen streams.
        mix.flush();
        levels.clear();
        for(long id=1; id<=15; id++) levels.put(id,1f);
        mix.levels(levels,Collections.emptySet(),0,1);
        for(long id=1; id<=15; id++) {
            mix.receive(pcm(id,1000));
            mix.receive(pcm(id,1000));
        }
        verify(15000);
        levels.remove(15L);
        mix.levels(levels,Collections.emptySet(),0,1);
        verify(14000);
        verify(0);
        System.out.println("PASS wire framing, signed PCM, limiter, unsigned stream IDs, gain, mute, program, IFB duck, flush, overload, buffer ownership, 15 streams and Whisper release");
    }
}
