package com.tenthson.crew;

import android.os.Handler;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.BooleanSupplier;
import okhttp3.*;
import okio.ByteString;
import org.json.*;

/** Two app endpoints plus a controller publishing program, IFB and tally. */
final class SessionTest implements CrewSession.Listener {
    static final OkHttpClient client = new OkHttpClient();
    static String origin, key;
    volatile JSONObject state = new JSONObject();
    final CrewAudio audio = new CrewAudio();
    final CrewSession session = new CrewSession(client,audio,this);
    final Set<String> alerts = ConcurrentHashMap.newKeySet();

    @Override public void onState(JSONObject data) { state = data; }
    @Override public void onAlert(String name) { alerts.add(name); }
    static void mainThread(Runnable work) throws Exception { Handler.main.submit(work).get(4,TimeUnit.SECONDS); }
    static JSONObject obj(Object... kv) {
        JSONObject object = new JSONObject();
        for (int i = 0; i < kv.length; i+=2) object.put((String)kv[i],kv[i+1]);
        return object;
    }
    void send(Object... args) throws Exception { mainThread(() -> session.command(obj(args))); }
    void until(String name, BooleanSupplier condition) throws Exception {
        long until = System.nanoTime() + 9000000000L;
        while (!condition.getAsBoolean()) {
            if (Handler.fault.get() != null) throw new AssertionError(Handler.fault.get());
            if (System.nanoTime() > until) throw new AssertionError(name + ": " + state);
            Thread.sleep(15);
        }
    }
    static void api(Object... data) throws Exception {
        Request request = new Request.Builder().url(origin+"/api").header("Authorization","Bearer "+key)
                .post(RequestBody.create(MediaType.get("application/json"),obj(data).toString())).build();
        try (Response res = client.newCall(request).execute()) {
            if (!res.isSuccessful()) throw new AssertionError(res.body().string());
        }
    }
    static byte[] frame(int value) { byte[] pcm = new byte[640]; Arrays.fill(pcm,(byte)value); return pcm; }
    void hear(int value) throws Exception {
        byte[] data = audio.frames.poll(2,TimeUnit.SECONDS);
        if (data == null || !Arrays.equals(frame(value),Arrays.copyOfRange(data,4,data.length)))
            throw new AssertionError("Missing audio " + value + " state=" + state);
    }
    static final class Director extends WebSocketListener {
        final BlockingQueue<JSONObject> events = new LinkedBlockingQueue<>();
        final WebSocket ws;
        Director(String secret) {
            ws = client.newWebSocket(new Request.Builder().url(origin+"/channels").header("Origin",origin).build(),this);
            post("type","join","key",secret,"show","set","console",true,"studio",true);
        }
        @Override public void onMessage(WebSocket w, String text) { events.offer(new JSONObject(text)); }
        void post(Object... fields) { ws.send(obj(fields).toString()); }
        JSONObject next(String kind) throws Exception {
            while (true) {
                JSONObject e = events.poll(3,TimeUnit.SECONDS);
                assert e != null && !"error".equals(e.getString("type")) : kind + " " + e;
                if (kind.equals(e.getString("type"))) return e;
            }
        }
    }
    JSONObject find(String category,String who) {
        JSONArray records = state.optJSONArray(category);
        if (records != null) for (int i=0; i<records.length(); i++)
            if (who.equals(records.getJSONObject(i).getString("id"))) return records.getJSONObject(i);
        return new JSONObject();
    }

    static void test(JSONObject setup) throws Exception {
        origin = setup.getString("origin"); key = setup.getString("lead");
        String tech = setup.getString("phone");
        SessionTest lead = new SessionTest(), phone = new SessionTest();
        mainThread(() -> phone.session.start("http://192.0.2.10:8791","",tech));
        assert "error".equals(phone.state.optString("status"));
        mainThread(() -> phone.session.start(origin,"",tech));
        mainThread(() -> lead.session.start(origin,"",key));
        lead.until("booking discovery", () -> "choose".equals(lead.state.optString("status")));
        lead.send("type","show","id","set");
        phone.until("crew join", () -> phone.state.optBoolean("ready"));
        lead.until("planner join", () -> lead.state.optBoolean("ready"));
        phone.until("field booking name", () -> "Crew rehearsal".equals(phone.state.optString("showName")));
        String admin = lead.state.getJSONObject("user").getString("id");
        String id = phone.state.getJSONObject("user").getString("id");
        phone.until("directory", () -> phone.find("contacts",admin).has("name"));
        lead.until("online", () -> lead.find("roster",id).has("stream") && lead.find("contacts",id).has("name"));
        assert !phone.audio.live && !lead.audio.live;
        assert !phone.state.toString().contains(tech);
        phone.send("type","talk","channel","Stage","on",true);
        phone.send("type","listen","channel","Stage","on",true);
        phone.send("type","mic","on",true);
        lead.send("type","mic","on",true,"priority",true);
        lead.until("duplex", () -> phone.audio.live && lead.audio.live
                && lead.find("roster",id).getJSONArray("talk").length() == 2
                && phone.find("roster",admin).optBoolean("priority"));
        phone.send("type","gain","channel","Production","value",0.5);
        assert phone.audio.gains.containsValue(0.5f);
        lead.session.sendPcm(frame(1));
        phone.session.sendPcm(frame(2));
        phone.hear(1); lead.hear(2);
        phone.until("Whisper eligible", () -> phone.find("roster",admin).optBoolean("quickWhisper"));
        phone.send("type","mic","on",true,"whisperTo",admin,"latch",true);
        phone.until("Whisper only", () -> phone.state.optJSONObject("outgoing")!=null
                && phone.state.getJSONObject("outgoing").optLong("call")>=0xc0000000L
                && phone.audio.live && lead.state.getJSONArray("incoming").length()==1
                && lead.find("roster",id).getJSONArray("talk").length()==0);
        assert phone.audio.gains.containsValue(0.5f);
        assert phone.state.getJSONArray("listen").length()==2;
        lead.session.sendPcm(frame(11)); phone.session.sendPcm(frame(12));
        phone.hear(11); lead.hear(12);
        lead.send("type","mic","on",true,"whisperTo",id);
        phone.until("simultaneous private return", () -> lead.audio.live && lead.state.optJSONObject("outgoing")!=null
                && phone.state.getJSONArray("incoming").length()==1 && phone.audio.live
                && phone.find("roster",admin).getJSONArray("talk").length()==0);
        lead.session.sendPcm(frame(13)); phone.session.sendPcm(frame(14));
        phone.hear(13); lead.hear(14);
        phone.send("type","mic","on",false);
        lead.until("released Whisper", () -> lead.state.getJSONArray("incoming").length()==0);
        assert !phone.audio.live && phone.state.isNull("outgoing");
        assert lead.audio.live && phone.state.getJSONArray("incoming").length()==1;
        lead.send("type","mic","on",false);
        phone.until("released return", () -> phone.state.getJSONArray("incoming").length()==0);
        Thread.sleep(900); // Let the server's per-socket message budget refill between gesture bursts.
        mainThread(() -> {
            phone.session.command(obj("type","mic","on",true,"whisperTo",admin));
            phone.session.mute();
        });
        phone.send("type","mic","on",true,"whisperTo","missing");
        assert !phone.audio.live && !phone.state.optBoolean("pending") && phone.state.isNull("outgoing");
        phone.send("type","receiveWhispers","on",false);
        lead.until("opt out", () -> !lead.find("roster",id).optBoolean("quickWhisper"));
        assert !phone.audio.live && lead.state.getJSONArray("incoming").length()==0;
        phone.send("type","receiveWhispers","on",true);
        lead.until("opt in", () -> lead.find("roster",id).optBoolean("quickWhisper"));
        phone.send("type","mic","on",true);
        phone.until("back on public", () -> phone.audio.live);
        phone.send("type","talk","channel","Stage","on",false);
        assert !phone.audio.live;
        mainThread(lead.session::mute);
        phone.send("type","message","channel","Production","text","Test room");
        lead.until("channel text", () -> lead.state.getJSONArray("messages").length() == 1);
        phone.send("type","chat","channel","Stage");
        phone.until("channel switch", () -> "Stage".equals(phone.state.optString("channel")));
        assert phone.state.getJSONArray("messages").length() == 0;
        phone.send("type","thread","peer",admin);
        phone.until("opened thread", () -> admin.equals(phone.state.optString("peer")));
        lead.send("type","thread","peer",id);
        phone.send("type","direct","peer",admin,"text","Hello");
        lead.until("direct", () -> lead.state.getJSONArray("thread").length() == 1 && lead.alerts.contains("direct"));
        lead.send("type","read");
        lead.until("read cleared", () -> lead.find("contacts",id).optInt("unread",-1)==0);
        phone.send("type","whisper","op","invite","peer",admin);
        lead.until("incoming", () -> !lead.state.isNull("whisper") && lead.alerts.contains("whisper"));
        long call = lead.state.getJSONObject("whisper").getLong("call");
        lead.send("type","whisper","op","accept","call",call);
        phone.until("active", () -> "active".equals(phone.state.getJSONObject("whisper").getString("state"))
                && "active".equals(lead.state.getJSONObject("whisper").getString("state")));
        phone.send("type","mic","on",true);
        assert !phone.audio.live;
        phone.send("type","mic","on",true,"call",call);
        phone.session.sendPcm(frame(3)); lead.hear(3);
        lead.send("type","whisper","op","end","call",call);
        phone.until("private mic closed", () -> phone.state.isNull("whisper") && !phone.audio.live);
        phone.send("type","mic","on",true,"call",call);
        assert !phone.audio.live;
        phone.send("type","ifb","on",true);

        Director director = new Director(setup.getString("director"));
        director.next("ready");
        JSONArray roster = director.next("roster").getJSONArray("members");
        String source = roster.getJSONObject(roster.length()-1).getString("id");
        director.post("type","tally","program","Camera 1","preview","Camera 2");
        director.post("type","ifb","op","start","peer",id,"requestId",1);
        long ifb = director.next("ifb").getLong("call");
        phone.until("IFB", () -> phone.audio.interrupt > 0 && phone.alerts.contains("ifb"));
        assert "Camera 1".equals(phone.state.getJSONObject("tally").getString("program"));
        byte[] wire = new byte[644];
        for (int j=0; j<4; j++) wire[j] = (byte)(ifb >>> (8*j));
        System.arraycopy(frame(4),0,wire,4,640);
        director.ws.send(ByteString.of(wire)); phone.hear(4);
        director.post("type","ifb","op","end","call",ifb);
        director.post("type","route","listen",new JSONArray(),"talk",new JSONArray().put("Production"),
                "feed",obj("label","Program","channel","Production"));
        director.next("routed");
        phone.until("program feed", () -> phone.find("roster",source).has("feed"));
        phone.send("type","program","peer",source,"on",true);
        phone.send("type","gain","value",0.75);
        assert phone.audio.feeds.size() == 1 && phone.audio.programGain == .75f;
        director.post("type","beacon","peer",id);
        phone.until("beacon", () -> !phone.state.isNull("signal"));
        phone.send("type","confirmSignal","heard",true);
        director.next("signalReply");
        director.ws.send(ByteString.of(frame(5))); phone.hear(5);

        phone.send("type","department","value","Camera");
        api("action","live","op","add","nonce","add","version",0,"show","set","cues",
                new JSONArray().put(obj("title","Opening","departments",new JSONArray().put("Camera"))));
        phone.until("cue list", () -> phone.state.getJSONArray("cues").length()>0);
        api("action","live","op","call","nonce","standby","version",1,"show","set","phase","Standby");
        phone.until("cue target", () -> !phone.state.isNull("current") && phone.state.getJSONObject("current").getBoolean("canAck"));
        phone.send("type","ack","sequence",phone.state.getJSONObject("current").getString("sequence"));
        phone.until("cue answered", () -> "Ready".equals(phone.state.getJSONObject("current").getString("answer")));
        phone.until("stale tally cleared", () -> phone.state.getJSONObject("tally").getString("program").isEmpty());
        phone.send("type","mic","on",true,"whisperTo",admin);
        phone.until("Whisper with program", () -> phone.audio.live && phone.audio.feeds.size()==1 && phone.audio.programGain==.75f);
        director.ws.send(ByteString.of(frame(15))); phone.hear(15);
        api("action","intercom","op","assign","id",id,"show","set","version",0,"channels",JSONObject.NULL,"whisper",false);
        phone.until("revoked Whisper", () -> !phone.audio.live && phone.state.isNull("outgoing") && !phone.state.optBoolean("canWhisper"));
        phone.send("type","mic","on",true,"whisperTo",admin);
        assert !phone.audio.live && !phone.state.optBoolean("pending");
        phone.send("type","mic","on",true);
        phone.until("open", () -> phone.audio.live);
        api("action","intercom","op","assign","id",id,"show","set","version",1,"channels",new JSONArray().put("Stage"));
        phone.until("safe reassignment", () -> !phone.audio.live && phone.state.getJSONArray("talk").length()==0);
        mainThread(() -> phone.session.audioStopped("focus"));
        assert !phone.state.getBoolean("audio");
        phone.send("type","audio");
        assert phone.state.getBoolean("audio");
        phone.send("type","talk","channel","Stage","on",true);
        phone.send("type","mic","on",true);
        phone.until("mic before outage", () -> phone.audio.live);
        java.lang.reflect.Field socket = CrewSession.class.getDeclaredField("socket");
        socket.setAccessible(true);
        ((WebSocket) socket.get(phone.session)).cancel();
        phone.until("lost network", () -> "retrying".equals(phone.state.optString("status")));
        assert !phone.audio.live && phone.state.isNull("whisper");
        phone.until("rejoin", () -> phone.state.getBoolean("ready"));
        assert !phone.audio.live && phone.state.getJSONArray("talk").length()==0;
        assert phone.state.getJSONArray("listen").getString(0).equals("Stage");
        SessionTest replacement = new SessionTest();
        mainThread(() -> replacement.session.start(origin,"",tech));
        phone.until("superseded", () -> "error".equals(phone.state.optString("status")));
        assert phone.state.getJSONArray("contacts").length()==0 && phone.state.isNull("user");
        replacement.until("new station", () -> replacement.state.optBoolean("ready"));
        api("action","revoke","id",id);
        replacement.until("revoked", () -> "error".equals(replacement.state.optString("status")));
        assert replacement.state.isNull("user") && !replacement.state.optBoolean("audio");
        mainThread(() -> { phone.session.close(); lead.session.close(); replacement.session.close(); });
        director.ws.cancel();
        if (Handler.fault.get() != null) throw new AssertionError(Handler.fault.get());
    }

    public static void main(String[] args) {
        try {
            test(new JSONObject(new BufferedReader(new InputStreamReader(System.in)).readLine()));
            System.out.println("PASS: Android loopback session, duplex, priority, chat, DM, simultaneous Whisper, private calls, IFB, program, tally timeout, beacon, cues, reassignment, reconnect, duplicate sign-in and revocation.");
            System.exit(0);
        } catch (Throwable t) {
            t.printStackTrace();
            System.exit(1);
        }
    }
}
