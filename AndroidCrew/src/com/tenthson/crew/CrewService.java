package com.tenthson.crew;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.*;
import android.os.*;
import android.util.Base64;
import java.io.ByteArrayInputStream;
import java.security.KeyStore;
import java.security.cert.*;
import javax.net.ssl.*;
import okhttp3.OkHttpClient;
import org.json.*;

/** The WebView can go away without interrupting a listen session. No saved credentials. */
public final class CrewService extends Service {
    interface Observer { void update(JSONObject snapshot); void picture(JSONObject frame); }
    final class Local extends Binder { CrewService get() { return CrewService.this; } }
    private final Local binder = new Local();
    private final Handler main = new Handler(Looper.getMainLooper());
    private NotificationManager notifications;
    private PowerManager.WakeLock lock;
    private Observer observer;
    private JSONObject state;
    private volatile CrewSession session;
    private CrewAudio audio;
    private static final int ID = 681;
    private static final String CHANNEL = "headset", MUTE = "crew.MUTE", LEAVE = "crew.LEAVE";
    private String banner = "";
    private boolean speaker, backgroundTalk, micService;
    private long lastAlert;
    private volatile int generation;

    @Override public IBinder onBind(Intent intent) { return binder; }
    @Override public void onCreate() {
        super.onCreate();
        notifications = getSystemService(NotificationManager.class);
        notifications.createNotificationChannel(new NotificationChannel(CHANNEL,"Active crew session",NotificationManager.IMPORTANCE_LOW));
        lock = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "EPP:CrewAudio");
        lock.setReferenceCounted(false);
    }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        if (i != null && LEAVE.equals(i.getAction())) leave();
        else if (i != null && MUTE.equals(i.getAction())) silence();
        else if (session == null) stopSelf(id);
        return START_NOT_STICKY;
    }

    void observe(Observer o) { observer = o; publish(); }
    void detach(Observer o) { if (observer == o) observer = null; }
    boolean connected() { return session != null; }
    private boolean permitted(String permission) { return checkSelfPermission(permission)==PackageManager.PERMISSION_GRANTED; }
    private PendingIntent action(String name) {
        return PendingIntent.getService(this,0,new Intent(this,CrewService.class).setAction(name),PendingIntent.FLAG_IMMUTABLE);
    }
    private Notification notification() {
        return new Notification.Builder(this,CHANNEL)
            .setSmallIcon(R.drawable.intercom).setContentTitle("EPP Crew").setContentText(banner)
            .setContentIntent(PendingIntent.getActivity(this,0,new Intent(this,MainActivity.class),PendingIntent.FLAG_IMMUTABLE))
            .addAction(new Notification.Action.Builder(null,"Mute mic",action(MUTE)).build())
            .addAction(new Notification.Action.Builder(null,"Disconnect",action(LEAVE)).build())
            .setVisibility(Notification.VISIBILITY_PRIVATE).setOnlyAlertOnce(true)
            .setOngoing(true).setShowWhen(false).build();
    }

    // Start or upgrade foreground types only on an explicit gesture in the visible activity.
    private void foreground(boolean mic) {
        if (Build.VERSION.SDK_INT >= 29) {
            int flags = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK;
            if (mic && Build.VERSION.SDK_INT >= 30) flags |= ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE;
            startForeground(ID,notification(),flags);
        } else startForeground(ID,notification());
        micService = mic;
    }

    static OkHttpClient client(String origin,String certificate) throws Exception {
        OkHttpClient.Builder b = new OkHttpClient.Builder().followRedirects(false).followSslRedirects(false);
        if (!certificate.isEmpty()) {
            if (!origin.matches("https://[0-9.]+:[0-9]{1,5}") || certificate.length()>4096)
                throw new IllegalArgumentException();
            // An ephemeral, explicitly scanned practice certificate is the only anchor
            // for this one client. OkHttp still validates the server's IP subjectAltName.
            X509Certificate leaf = (X509Certificate)CertificateFactory.getInstance("X.509")
                .generateCertificate(new ByteArrayInputStream(Base64.decode(certificate,Base64.DEFAULT)));
            leaf.checkValidity();
            KeyStore store = KeyStore.getInstance(KeyStore.getDefaultType());
            store.load(null,null);
            store.setCertificateEntry("practice",leaf);
            TrustManagerFactory factory = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
            factory.init(store);
            X509TrustManager tm = (X509TrustManager)factory.getTrustManagers()[0];
            SSLContext tls = SSLContext.getInstance("TLS");
            tls.init(null,new TrustManager[]{tm},null);
            b.sslSocketFactory(tls.getSocketFactory(),tm)
             .certificatePinner(new okhttp3.CertificatePinner.Builder()
                .add(new java.net.URI(origin).getHost(),okhttp3.CertificatePinner.pin(leaf)).build());
        }
        return b.build();
    }

    void join(JSONObject pairing) throws Exception {
        leave();
        String origin = pairing.getString("origin");
        OkHttpClient client = client(origin, pairing.optString("cert"));
        startService(new Intent(this,CrewService.class));
        banner = "Connecting · mic off";
        try { foreground(false); }
        catch (RuntimeException ex) { stopSelf(); throw ex; }
        final int id = ++generation;
        final CrewAudio engine = new CrewAudio(this,new CrewAudio.Listener() {
            @Override public void sendPcm(byte[] frame) {
                CrewSession current = session;
                if (current != null && id==generation) current.sendPcm(frame);
            }
            @Override public void audioStopped(String reason) {
                if (session!=null && id==generation) session.audioStopped(reason);
            }
        });
        audio=engine;
        session=new CrewSession(client,engine,new CrewSession.Listener() {
            @Override public void onAlert(String kind) { if (id == generation) vibrate(); }
            @Override public void onPicture(JSONObject frame) {
                if (generation==id && observer!=null) observer.picture(frame);
            }
            @Override public void onState(JSONObject next) {
                if (id!=generation) return;
                state=next;
                if ("error".equals(state.optString("status"))) { end(); publish(); return; }
                if (!state.optBoolean("live") && !state.optBoolean("pending")) backgroundTalk=false;
                JSONObject outgoing = state.optJSONObject("outgoing");
                String title = !state.optBoolean("ready") ? "Connecting · mic off" :
                    outgoing != null && state.optBoolean("live") ? "Whisper only · " + outgoing.optString("name") :
                    state.optBoolean("live") ? (state.has("whisper") && !state.isNull("whisper") ?
                    "Private call · mic live" : "Crew · mic live") :
                    state.optBoolean("audio") ? "Listening · mic off" : "Text only · mic off";
                if (!title.equals(banner)) { banner=title; notifications.notify(ID,notification()); }
                if (state.optBoolean("audio") && !lock.isHeld()) lock.acquire();
                if (!state.optBoolean("audio") && lock.isHeld()) lock.release();
                publish();
            }
        });
        session.start(origin,pairing.optString("show"),pairing.optString("key"));
    }

    void vibrate() {
        long now = SystemClock.elapsedRealtime();
        if (now-lastAlert<800) return;
        lastAlert=now;
        getSystemService(Vibrator.class).vibrate(VibrationEffect.createOneShot(120,VibrationEffect.DEFAULT_AMPLITUDE));
    }
    private void publish() {
        if (observer==null || state==null) return;
        try {
            state.put("route",audio==null?"Audio off":audio.route()).put("speaker",speaker);
            state.put("backgroundTalk",backgroundTalk);
            observer.update(state);
        } catch (JSONException ignored) { }
    }
    void dispatch(JSONObject cmd) {
        if (session==null) return;
        String type=cmd.optString("type");
        boolean on=cmd.optBoolean("on");
        if ("speaker".equals(type)) {
            speaker=on;
            audio.speaker(on);
            publish();
            main.postDelayed(this::publish,400);
            return;
        }
        if ("mic".equals(type) && on) {
            if (!permitted(Manifest.permission.RECORD_AUDIO)) return;
            if (!micService) foreground(true);
            backgroundTalk=cmd.optBoolean("latch") && cmd.optBoolean("background") &&
                notifications.areNotificationsEnabled() && notifications.getNotificationChannel(CHANNEL).getImportance()!=0;
        }
        session.command(cmd);
    }
    // Process both edges on the main thread. A delayed WebView callback must never
    // open the microphone after the user has already released the headset button.
    void headsetDown() {
        if (state==null || !state.optBoolean("ready") || !state.optBoolean("audio")
                || !state.isNull("whisper") || state.optBoolean("pending") || state.optBoolean("live")
                || state.optJSONArray("talk")==null || state.optJSONArray("talk").length()==0) return;
        try { dispatch(new JSONObject().put("type","mic").put("on",true)); }
        catch (RuntimeException | JSONException failed) { silence(); }
    }
    void silence() { backgroundTalk=false; if (session!=null) session.mute(); }
    void hidden() { if (!backgroundTalk) silence(); }
    void leave() {
        end();
        state=new JSONObject();
        try { state.put("status","closed"); } catch (JSONException ignored) { }
        publish();
    }
    private void end() {
        ++generation;
        main.removeCallbacksAndMessages(null);
        CrewSession old=session;
        session=null;
        if (old!=null) old.close();
        audio=null;
        speaker=backgroundTalk=micService=false;
        if (lock.isHeld()) lock.release();
        if (!banner.isEmpty()) { stopForeground(STOP_FOREGROUND_REMOVE); stopSelf(); }
        banner="";
    }
    @Override public void onDestroy() { observer=null; end(); super.onDestroy(); }
}
