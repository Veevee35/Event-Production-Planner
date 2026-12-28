package com.tenthson.crew;

import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import java.io.IOException;
import java.net.URI;
import java.util.*;
import java.util.concurrent.TimeUnit;
import javax.net.ssl.SSLException;
import okhttp3.*;
import okio.ByteString;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** A single crew station. All operations except audio callbacks are on the service main looper. */
final class CrewSession {
    interface Listener {
        void onState(JSONObject snapshot);
        void onAlert(String kind);
        default void onPicture(JSONObject picture) { }
    }

    private final Handler main = new Handler(Looper.getMainLooper());
    private final OkHttpClient client;
    private final CrewAudio audio;
    private final Listener listener;
    private final Set<Call> calls = new HashSet<>();
    private volatile WebSocket socket;
    private int generation, retries, routeId, probeId;
    private long lastProbe, tallyUntil, signalUntil, lastStation, lastBoard, joinVersion;
    private int latency = -1;
    private String origin, key, show = "", showName = "", status = "closed", reason = "";
    private String channel = "", chatPending = "", peer = "", department = "";
    private JSONObject user, whisper, ifb, signal, current, tally = emptyTally();
    private JSONArray shows = new JSONArray(), roster = new JSONArray(), contacts = new JSONArray();
    private JSONArray messages = new JSONArray(), thread = new JSONArray(), cues = new JSONArray();
    private final Set<String> channels = new LinkedHashSet<>(), listen = new LinkedHashSet<>(), talk = new LinkedHashSet<>();
    private final Map<String,Float> volumes = new HashMap<>();
    private final Map<String,Long> reads = new HashMap<>();
    private final Map<String,JSONArray> programs = new LinkedHashMap<>();
    private float programGain = 1;
    private boolean ready, playing, pending, live, priority, canPriority, acceptIfb, initialized;
    private boolean inviting, endingCall, threadPending, pollBusy;
    // A private call and a momentary Whisper have different monitoring rules.
    // One outgoing Whisper owns the mic. Any number can be heard alongside crew.
    private boolean quickSupported, canWhisper, receiveWhispers = true;
    private final Map<Long,JSONObject> incoming = new LinkedHashMap<>();
    private JSONObject outgoing;
    private int quickSerial;
    private long boardVersion = -1;

    // Stop capture before changing a destination. Audio callbacks may arrive on the OkHttp
    // reader or microphone thread. Never post PCM to the main/UI queue or replay it on retry.
    private final Object media = new Object();
    private Set<Long> permitted = Collections.emptySet();
    private long sendTag = -1;

    CrewSession(OkHttpClient base, CrewAudio audio, Listener listener) {
        this.client = base.newBuilder().followRedirects(false).followSslRedirects(false)
                .connectTimeout(8, TimeUnit.SECONDS).readTimeout(10, TimeUnit.SECONDS)
                .writeTimeout(8, TimeUnit.SECONDS).build();
        this.audio = audio;
        this.listener = listener;
    }

    private static JSONObject obj(Object... kv) {
        JSONObject result = new JSONObject();
        try {
            for (int i = 0; i < kv.length; i += 2)
                result.put((String) kv[i], kv[i+1] == null ? JSONObject.NULL : kv[i+1]);
            return result;
        } catch (JSONException e) { throw new IllegalArgumentException(e); }
    }
    private static String str(JSONObject o, String name) {
        return o == null || o.isNull(name) ? "" : o.optString(name, "");
    }
    private static JSONArray array(JSONObject o, String name) {
        JSONArray result = o == null ? null : o.optJSONArray(name);
        return result == null ? new JSONArray() : result;
    }
    private static JSONObject member(JSONArray members, String id) {
        for (int i = 0; i < members.length(); i++) {
            JSONObject person = members.optJSONObject(i);
            if (id.equals(str(person,"id"))) return person;
        }
        return null;
    }
    private static Set<String> names(JSONArray values) {
        Set<String> result = new LinkedHashSet<>();
        for (int i = 0; i < values.length(); i++) result.add(values.optString(i));
        return result;
    }
    private static String uuid() { return UUID.randomUUID().toString(); }
    private static JSONObject emptyTally() { return obj("program","","preview",""); }
    private static long now() { return SystemClock.elapsedRealtime(); }
    private void emit() {
        listener.onState(obj("status",status,"reason",reason,"ready",ready,"user",user,
                "shows",shows,"show",show,"showName",showName,"channels",new JSONArray(channels),
                "listen",new JSONArray(listen),"talk",new JSONArray(talk),"live",live,"pending",pending,
                "audio",playing,"priority",priority,"canPriority",canPriority,"roster",roster,
                "contacts",contacts,"channel",channel,"messages",messages,"peer",peer,"thread",thread,
                "whisper",whisper,"ifb",ifb,"acceptIfb",acceptIfb,"signal",signal,
                "quickSupported",quickSupported,"canWhisper",canWhisper,"receiveWhispers",receiveWhispers,
                "outgoing",outgoing,"incoming",new JSONArray(incoming.values()),
                "programs",new JSONArray(programs.keySet()),"tally",tally,"latency",latency,
                "volumes",new JSONObject(volumes),"programGain",programGain,
                "current",current,"cues",cues,"department",department,
                "threadPending",threadPending,"chatPending",chatPending));
    }

    void start(String address, String booking, String secret) {
        clearSession();
        try {
            URI url = URI.create(address.trim());
            HttpUrl parsed = HttpUrl.parse(address.trim());
            // Plain loopback is only for USB reverse forwarding, never the production LAN.
            if (parsed == null || url.getHost() == null || url.getRawUserInfo() != null
                    || url.getRawQuery() != null || url.getRawFragment() != null
                    || !url.getRawPath().matches("/?") || !parsed.host().equalsIgnoreCase(url.getHost())
                    || !(parsed.isHttps() || ("127.0.0.1".equals(url.getHost()) && "http".equals(url.getScheme()))))
                throw new IllegalArgumentException();
            origin = parsed.toString().substring(0, parsed.toString().length()-1);
        } catch (RuntimeException invalid) {
            fail("Enter the HTTPS server address without a path."); return;
        }
        key = secret == null ? "" : secret.trim();
        show = booking == null ? "" : booking.trim();
        if (!key.matches("[a-zA-Z0-9_-]{43}")) { fail("Enter your 43-character crew key."); return; }
        connect();
    }

    private void connect() {
        status = "connecting";
        reason = "";
        emit();
        api(obj("action","login"), (code, result) -> {
            if (!accepted(code)) return;
            user = result.optJSONObject("user");
            String role = str(user,"role");
            if ("planner".equals(role) || "admin".equals(role)) {
                api(obj("action","live","op","list"), (rc, list) -> {
                    if (!accepted(rc)) return;
                    shows = array(list,"shows");
                    if (shows.length() == 0) { fail("Create a booking in the Windows planner first."); return; }
                    if (show.isEmpty() && shows.length() == 1) show = str(shows.optJSONObject(0),"id");
                    if (show.isEmpty()) { status = "choose"; emit(); }
                    else choose(show);
                });
            } else if ("technician".equals(role) || "warehouse".equals(role)) {
                String assigned = str(user,"assignment");
                if (assigned.isEmpty() || (!show.isEmpty() && !show.equals(assigned))) {
                    fail("This key is assigned to a different booking."); return;
                }
                show = assigned;
                boolean needName = showName.isEmpty() || showName.equals(assigned);
                if (needName) showName = assigned;
                open();
                // Only retain the display label. Audio never waits for the published field guide.
                if (needName) api(obj("action","packet"), (rc, guide) -> {
                    if (rc != 200) return;
                    JSONObject packet = guide.optJSONObject("packet");
                    String name = packet == null ? "" : str(packet.optJSONObject("data"),"show");
                    if (!name.isEmpty()) { showName = name; emit(); }
                });
            } else fail("Use a crew or planner account.");
        });
    }

    private void choose(String id) {
        JSONObject item = member(shows,id);
        if (item == null) { fail("Booking unavailable. Sign in without a booking ID to choose one."); return; }
        show = id;
        showName = str(item,"name");
        status = "connecting";
        emit();
        open();
    }

    private interface Result { void receive(int code, JSONObject result); }
    private void api(JSONObject body, Result callback) {
        int id = generation;
        Request request = new Request.Builder().url(origin + "/api")
                .header("Authorization", "Bearer " + key)
                .post(RequestBody.create(MediaType.get("application/json"), body.toString())).build();
        Call call = client.newCall(request);
        calls.add(call);
        call.enqueue(new Callback() {
            private void deliver(int code, JSONObject result) {
                main.post(() -> {
                    calls.remove(call);
                    if (generation != id) return;
                    if (code == 401) { fail("Crew key expired or invalid."); return; }
                    if (code == -1) { fail("Check the HTTPS name and trusted server certificate."); return; }
                    callback.receive(code,result);
                });
            }
            @Override public void onFailure(Call c, IOException e) { deliver(e instanceof SSLException ? -1 : 0, null); }
            @Override public void onResponse(Call c, Response r) {
                try (Response res = r) {
                    ResponseBody data = res.body();
                    if (!res.isSuccessful()) { deliver(res.code(),null); return; }
                    if (data == null || data.contentLength() > 8388608 || data.source().request(8388609)) {
                        deliver(413,null); return;
                    }
                    deliver(res.code(),new JSONObject(data.string()));
                } catch (IOException e) { deliver(0,null); }
                catch (JSONException malformed) { deliver(422,null); }
            }
        });
    }
    private boolean accepted(int code) {
        if (code == 200) return true;
        if (code == 0 || code >= 500) retry();
        else fail("Unable to open this booking. Check the server and crew key.");
        return false;
    }

    private void open() {
        Request request = new Request.Builder().url(origin + "/channels").header("Origin",origin).build();
        socket = client.newWebSocket(request, new WebSocketListener() {
            @Override public void onOpen(WebSocket ws, Response response) {
                main.post(() -> {
                    if (socket != ws) { ws.cancel(); return; }
                    send(obj("type","join","key",key,"show",show,"console",true,"studio",true,
                            "direct",true,"opus",false,"quickWhisper",true));
                });
            }
            @Override public void onMessage(WebSocket ws, ByteString bytes) {
                if (bytes.size() != 644) return;
                byte[] data = bytes.toByteArray();
                long stream = (data[0]&255L) | ((data[1]&255L)<<8) | ((data[2]&255L)<<16) | ((data[3]&255L)<<24);
                synchronized (media) {
                    if (socket == ws && permitted.contains(stream)) audio.receive(data);
                }
            }
            @Override public void onMessage(WebSocket ws, String text) {
                try {
                    if (text.length() > 2097152) { ws.cancel(); return; }
                    JSONObject event = new JSONObject(text);
                    main.post(() -> { if (socket == ws) handle(event); });
                } catch (JSONException malformed) { ws.cancel(); }
            }
            @Override public void onClosing(WebSocket ws, int code, String ignored) {
                ws.close(1000,null);
                main.post(() -> {
                    if (socket != ws) return;
                    if (code == 4003) fail("Access ended. Check your key and published field guide.");
                    else if (code == 4004) fail("Your crew key was opened on another device.");
                    else if (code == 1008) fail("The server rejected this session. Please reconnect.");
                    else retry();
                });
            }
            @Override public void onFailure(WebSocket ws, Throwable t, Response response) {
                main.post(() -> {
                    if (socket != ws) return;
                    if (t instanceof SSLException) fail("Verify the server name and trusted HTTPS certificate.");
                    else if (response != null && response.code() < 500) fail("Channel service unavailable at this address.");
                    else retry();
                });
            }
        });
        WebSocket active = socket;
        main.postDelayed(() -> { if (active == socket && !ready) retry(); },12000);
    }

    private boolean send(JSONObject command) {
        WebSocket ws = socket;
        if (ws != null && ws.send(command.toString())) return true;
        if (ws != null) main.post(() -> { if (ws == socket) retry(); });
        return false;
    }

    private boolean readingVideo;
    private long videoTicket;
    // Pull only while a monitor is visible. Video failures never change the audio or chat route.
    private void picture(JSONObject request) {
        long ticket = request.optLong("ticket");
        if (ticket <= 0 || readingVideo) return;
        videoTicket = ticket;
        readingVideo = true;
        api(obj("action","rehearsal69","op","read","show",show,"after",str(request,"after")), (code,r) -> {
            readingVideo = false;
            if (!ready || ticket != videoTicket) return;
            JSONObject data = code == 200 && r != null ? r : new JSONObject();
            String jpeg = str(data,"jpeg");
            boolean live = data.optBoolean("live") && jpeg.length() <= 700000;
            listener.onPicture(obj("ticket",ticket,"live",live,"stamp",str(data,"stamp"),
                    "program",str(data,"program"),"preview",str(data,"preview"),
                    "grid",data.optInt("grid",2),"jpeg",live ? jpeg : ""));
        });
    }
    private void disconnect() {
        readingVideo = false;
        videoTicket = 0;
        generation++;
        main.removeCallbacksAndMessages(null);
        for (Call call : calls) call.cancel();
        calls.clear();
        ready = false;
        stopMic();
        synchronized (media) { permitted = Collections.emptySet(); }
        WebSocket previous = socket;
        socket = null;
        if (previous != null) previous.cancel();
        audio.close();
        playing = canPriority = inviting = endingCall = pollBusy = threadPending = false;
        quickSupported = canWhisper = false;
        incoming.clear();
        whisper = ifb = signal = current = user = null;
        latency = -1;
        lastProbe = lastStation = lastBoard = tallyUntil = signalUntil = 0;
        boardVersion = -1;
        chatPending = peer = channel = "";
        roster = contacts = cues = messages = thread = shows = new JSONArray();
        channels.clear();
        talk.clear();
        reads.clear();
        programs.clear();
        tally = emptyTally();
    }
    private void clearSession() {
        disconnect();
        key = origin = null;
        show = showName = department = "";
        acceptIfb = initialized = false;
        receiveWhispers = true;
        retries = 0;
        listen.clear();
        volumes.clear();
        programGain = 1;
    }
    private void retry() {
        disconnect();
        status = "retrying";
        reason = "Connection lost. Reconnecting with the mic off.";
        int id = generation;
        main.postDelayed(() -> { if (generation == id) connect(); }, 1000L << Math.min(4,retries++));
        emit();
    }
    private void fail(String message) {
        clearSession();
        status = "error";
        reason = message;
        emit();
    }
    void close() {
        clearSession();
        status = "closed";
        reason = "";
        emit();
    }

    private String callState() { return str(whisper,"state"); }
    private boolean privateVoice() { return inviting || endingCall || "outgoing".equals(callState()) || "active".equals(callState()); }
    private void stopMic() {
        synchronized (media) { sendTag = -1; }
        if (live || pending) audio.talk(false);
        live = pending = priority = false;
        if (outgoing != null) {
            long call = outgoing.optLong("call");
            if (ready) send(obj("type","quickWhisper","op","end",
                    call > 0 ? "call" : "requestId",call > 0 ? call : outgoing.optInt("requestId")));
            outgoing = null;
        }
    }
    private void beginMic(long tag) {
        pending = false;
        live = true;
        synchronized (media) { sendTag = tag; }
        audio.talk(true);
    }
    void mute() {
        boolean transmitting = (live || pending) && outgoing == null;
        stopMic();
        if (transmitting && ready && !privateVoice()) route();
        emit();
    }
    void sendPcm(byte[] frame) {
        if (frame == null || frame.length != 640) return;
        synchronized (media) {
            WebSocket ws = socket;
            if (sendTag < 0 || ws == null || ws.queueSize() > 4096) return;
            if (sendTag == 0) ws.send(ByteString.of(frame));
            else {
                byte[] tagged = new byte[644];
                for (int i = 0; i < 4; i++) tagged[i] = (byte)(sendTag >>> (8*i));
                System.arraycopy(frame,0,tagged,4,640);
                ws.send(ByteString.of(tagged));
            }
        }
    }
    void audioStopped(String note) {
        if (!ready) return;
        stopMic();
        incoming.clear();
        playing = false;
        mix(true);
        audio.close();
        if (whisper != null) finishWhisper();
        else route();
        reason = note;
        emit();
    }
    private void startAudio() {
        if (!playing) playing = audio.start();
        if (!playing) reason = "Audio unavailable. You can still use messages.";
        route();
    }

    private void mix(boolean reset) {
        Map<Long,Float> levels = new HashMap<>();
        Set<Long> feeds = new HashSet<>();
        long interrupt = 0;
        if (playing && ready) {
            if ("active".equals(callState()) && !endingCall) {
                levels.put(whisper.optLong("stream"),1f);
            } else if (!privateVoice()) {
                for (JSONObject link : incoming.values()) levels.put(link.optLong("stream"),1f);
                if (ifb != null && acceptIfb) {
                    interrupt = ifb.optLong("stream");
                    levels.put(interrupt,1f);
                }
                for (int i = 0; i < roster.length(); i++) {
                    JSONObject person = roster.optJSONObject(i);
                    String uid = str(person,"id");
                    if (person == null || uid.equals(str(user,"id"))) continue;
                    long stream = person.optLong("stream");
                    JSONObject feed = person.optJSONObject("feed");
                    if (feed != null) {
                        if (programs.containsKey(uid) && feed.optBoolean("live")) {
                            levels.put(stream,1f);
                            feeds.add(stream);
                        }
                    } else {
                        float gain = -1;
                        JSONArray buses = array(person,"talk");
                        for (int j = 0; j < buses.length(); j++) {
                            String name = buses.optString(j);
                            if (listen.contains(name)) gain = Math.max(gain,volumes.getOrDefault(name,1f));
                        }
                        if (gain >= 0) levels.put(stream,gain);
                    }
                }
            }
        }
        synchronized (media) {
            // A source may have the same numeric ID in a private call and on crew buses.
            if (reset) audio.flush();
            permitted = levels.keySet();
            audio.levels(levels,feeds,interrupt,programGain);
        }
    }

    private void route() {
        mix(false);
        if (!ready || privateVoice()) return;
        int id = ++routeId;
        send(obj("type","route","requestId",id,"listen",playing ? new JSONArray(listen) : new JSONArray(),
                "talk",playing && outgoing == null && (live || pending) ? new JSONArray(talk) : new JSONArray(),
                "priority",priority,"programs",playing ? new JSONArray(programs.values()) : new JSONArray(),
                "quickWhisper",quickSupported && playing && receiveWhispers,
                "acceptIfb",playing && acceptIfb));
        if (pending && outgoing == null) main.postDelayed(() -> {
            if (pending && outgoing == null && routeId == id) {
                reason = "Talk route not confirmed. Try again.";
                mute();
            }
        },3500);
    }

    private JSONArray feed(String uid) {
        JSONObject m = member(roster,uid);
        JSONObject f = m == null ? null : m.optJSONObject("feed");
        return f == null || !channels.contains(str(f,"channel")) ? null :
                new JSONArray().put(uid).put(str(f,"channel")).put(str(f,"label"));
    }

    private void catalog(JSONObject e, boolean opening) {
        stopMic();
        if (!opening && privateVoice()) { retry(); return; }
        channels.clear();
        channels.addAll(names(array(e,"channels")));
        joinVersion = e.optLong("version");
        canPriority = e.optBoolean("canPriority");
        quickSupported = e.has("canWhisper");
        canWhisper = e.optBoolean("canWhisper", !quickSupported);
        if (opening || !quickSupported) incoming.clear();
        channel = str(e,"channel");
        if (opening || e.has("messages")) messages = array(e,"messages");
        peer = chatPending = "";
        signal = ifb = null;
        thread = contacts = new JSONArray();
        threadPending = false;
        programs.clear();
        listen.retainAll(channels);
        talk.retainAll(channels);
        volumes.keySet().retainAll(channels);
        if (!initialized && !channel.isEmpty()) {
            listen.add(channel);
            talk.add(channel);
        }
        initialized = true;
        if (opening) {
            ready = true;
            retries = 0;
            status = "connected";
            startAudio();
            heartbeat();
        } else {
            mix(true);
            route();
            reason = "Assignments changed. Check your channels before talking.";
        }
        send(obj("type","directory"));
    }

    private void heartbeat() {
        if (!ready) return;
        long time = now();
        if (lastProbe != 0 && time - lastProbe > 8000) { retry(); return; }
        if (lastProbe == 0) {
            lastProbe = time;
            send(obj("type","probe","seq",++probeId));
        }
        if (lastBoard != 0 && time - lastBoard > 9000 && (current != null || cues.length() != 0)) {
            lastBoard = 0;
            boardVersion = -1;
            current = null;
            cues = new JSONArray();
            emit();
        }
        if (!pollBusy) pollBoard();
        main.postDelayed(this::heartbeat,2000);
    }
    private void pollBoard() {
        boolean station = !department.isEmpty() && (lastStation == 0 || now()-lastStation > 7500);
        pollBusy = true;
        if (station) lastStation = now();
        api(obj("action","live","op",station ? "station" : "poll","show",show,"department",department,
                "version",boardVersion), (code,r) -> {
            pollBusy = false;
            if (code == 200) updateBoard(r);
            else if (code == 403 || code == 404) fail("Booking access changed. Sign in again.");
        });
    }
    private void updateBoard(JSONObject r) {
        long version = r.optLong("version",-1);
        if (version < boardVersion) return;
        lastBoard = now();
        JSONObject board = r.optJSONObject("board");
        if (board == null) return;
        boardVersion = version;
        String old = str(current,"sequence");
        JSONObject call = board.optJSONObject("current");
        current = null;
        if (call != null) {
            JSONObject targets = call.optJSONObject("targets"), answers = call.optJSONObject("answers");
            String id = str(user,"id"), phase = str(call,"phase");
            boolean canAck = targets != null && targets.has(id) && !"Cancel".equals(phase);
            String answer = answers == null ? "" : str(answers.optJSONObject(id),"answer");
            current = obj("title",str(call,"title"),"phase",phase,"sequence",str(call,"sequence"),
                    "canAck",canAck && answer.isEmpty(),"answer",answer,"departments",array(call,"departments"));
            if (!old.equals(str(current,"sequence")) && canAck && answer.isEmpty()) listener.onAlert("cue");
        }
        JSONArray queue = array(board,"cues");
        cues = new JSONArray();
        for (int i = 0; i < queue.length(); i++) {
            JSONObject cue = queue.optJSONObject(i);
            String path = str(cue,"path");
            if (cue != null && (path.isEmpty() || path.equals(str(board,"route")))) cues.put(cue);
        }
        emit();
    }

    private boolean eligible(String uid) {
        JSONObject target = member(roster,uid);
        return target != null && !uid.equals(str(user,"id")) && !uid.isEmpty()
                && target.optBoolean("quickWhisper") && target.optJSONObject("feed") == null;
    }
    private void quickStart(String uid, boolean latch) {
        // Close the hardware gate before even checking eligibility. Rejected
        // or stale requests must never leave the previous public route live.
        boolean publicMic = (live || pending) && outgoing == null;
        stopMic();
        if (privateVoice() || whisper != null) {
            reason = "Finish the private call first.";
            return;
        }
        // The listening route already has talk:[] unless we were on public mic.
        if (publicMic) route();
        if (!playing || !quickSupported || !canWhisper || !receiveWhispers || !eligible(uid)) {
            reason = "Whisper unavailable. The microphone is off.";
            return;
        }
        int id = ++quickSerial;
        outgoing = obj("peer",uid,"name",str(member(roster,uid),"name"),"requestId",id,"latch",latch);
        pending = true;
        send(obj("type","quickWhisper","op","start","peer",uid,"requestId",id,"version",joinVersion));
        main.postDelayed(() -> {
            if (pending && outgoing != null && id == outgoing.optInt("requestId")) {
                reason = "Whisper did not connect. Your mic is off.";
                mute();
            }
        },3500);
    }

    private void quickEvent(JSONObject event) {
        long call = event.optLong("call");
        if (call < 1 || call > 0xffffffffL) return;
        String uid = str(event,"peer");
        switch (str(event,"mode")) {
            case "listen":
                long stream = event.optLong("stream");
                if (!playing || !receiveWhispers || privateVoice() || !quickSupported ||
                        stream <= 0 || stream > 0xffffffffL) return;
                incoming.put(call,event);
                mix(false);
                break;
            case "talk":
                // A release, a later press or a disconnect invalidates a pending ack.
                if (!pending || outgoing == null || event.optInt("requestId",-1) != outgoing.optInt("requestId"))
                    return;
                if (!uid.equals(str(outgoing,"peer")) || !canWhisper || !eligible(uid) || !playing || privateVoice()) {
                    stopMic();
                    return;
                }
                outgoing = obj("peer",uid,"name",str(outgoing,"name"),"call",call,
                        "requestId",outgoing.optInt("requestId"),"latch",outgoing.optBoolean("latch"));
                beginMic(call);
                break;
            case "end":
                if (incoming.remove(call) != null) mix(false);
                if (outgoing != null && call == outgoing.optLong("call")) {
                    outgoing = null;
                    stopMic();
                    reason = "Whisper ended. Your mic is off.";
                }
                break;
        }
    }

    private void finishWhisper() {
        stopMic();
        endingCall = true;
        mix(true);
        send(obj("type","whisper","op","incoming".equals(callState()) ? "decline" : "end",
                "call",whisper.optLong("call")));
    }
    private void callEvent(JSONObject e) {
        String state = str(e,"state");
        stopMic();
        inviting = false;
        if ("ended".equals(state)) {
            whisper = null;
            endingCall = false;
            reason = str(e,"reason");
            mix(true);
            route();
        } else {
            whisper = e;
            if ("incoming".equals(state)) {
                route();
                listener.onAlert("whisper");
            } else {
                if (endingCall || !playing) finishWhisper();
                mix(true);
            }
        }
    }

    private static JSONArray append(JSONArray before, JSONObject message) {
        if (message == null) return before;
        JSONArray result = new JSONArray();
        for (int i = Math.max(0,before.length()-99); i < before.length(); i++) {
            JSONObject row = before.optJSONObject(i);
            if (row == null || row.optLong("seq") == message.optLong("seq")) return before;
            result.put(row);
        }
        return result.put(message);
    }
    private void handle(JSONObject e) {
        String type = str(e,"type");
        switch (type) {
            case "ready":
                catalog(e,true);
                break;
            case "catalog":
                catalog(e,false);
                break;
            case "replacement64":
                retry();
                return;
            case "routed":
                if (e.optInt("requestId") != routeId || !pending || privateVoice() || outgoing != null) return;
                if (playing && !talk.isEmpty() && talk.equals(names(array(e,"talk")))
                        && priority == e.optBoolean("priority")) beginMic(0);
                else { stopMic(); route(); }
                break;
            case "probe":
                if (lastProbe != 0 && probeId == e.optInt("seq")) {
                    latency = (int)(now()-lastProbe);
                    lastProbe = 0;
                }
                break;
            case "roster":
                roster = array(e,"members");
                if (outgoing != null && !eligible(str(outgoing,"peer"))) {
                    stopMic();
                    reason = "Recipient unavailable. Your mic is off.";
                }
                boolean changed = programs.entrySet().removeIf(entry -> {
                    JSONArray source = feed(entry.getKey());
                    return source == null || !source.toString().equals(entry.getValue().toString());
                });
                if (changed) route(); else mix(false);
                break;
            case "history":
                if (!chatPending.equals(str(e,"channel"))) return;
                channel = chatPending;
                chatPending = "";
                messages = array(e,"messages");
                break;
            case "message":
                if (channel.equals(str(e,"channel"))) messages = append(messages,e.optJSONObject("message"));
                break;
            case "contactsChanged":
                contacts = thread = new JSONArray();
                peer = "";
                threadPending = false;
                send(obj("type","directory"));
                break;
            case "directory":
                contacts = array(e,"contacts");
                if (member(contacts,peer) == null) { peer = ""; thread = new JSONArray(); threadPending = false; }
                break;
            case "thread":
                if (peer.equals(str(e,"peer"))) { thread = array(e,"messages"); threadPending = false; }
                break;
            case "direct":
                JSONObject message = e.optJSONObject("message");
                if (peer.equals(str(e,"peer"))) thread = append(thread,message);
                if (!str(user,"id").equals(str(message,"user"))) listener.onAlert("direct");
                send(obj("type","directory"));
                break;
            case "quickWhisper":
                quickEvent(e);
                break;
            case "whisper":
                callEvent(e);
                break;
            case "tally":
                tally = obj("program",str(e,"program"),"preview",str(e,"preview"));
                tallyUntil = now() + 5000;
                main.postDelayed(() -> { if (now() >= tallyUntil) { tally = emptyTally(); emit(); } },5000);
                break;
            case "signal":
                signal = e;
                signalUntil = now() + 60000;
                main.postDelayed(() -> { if (signal != null && now() >= signalUntil) { signal = null; emit(); } },60000);
                listener.onAlert("signal");
                break;
            case "ifb":
                if ("listen".equals(str(e,"mode")) && acceptIfb && !privateVoice()) {
                    ifb = e;
                    listener.onAlert("ifb");
                } else ifb = null;
                mix(false);
                break;
            case "error":
                reason = str(e,"message");
                switch (str(e,"request")) {
                    case "route":
                        if (e.optInt("requestId") != routeId) return;
                        stopMic();
                        listen.clear();
                        programs.clear();
                        acceptIfb = false;
                        incoming.clear();
                        mix(true);
                        break;
                    case "chat":
                        chatPending = "";
                        break;
                    case "thread":
                        threadPending = false;
                        break;
                    case "read":
                        reads.remove(str(e,"peer"));
                        break;
                    case "quickWhisper":
                        if (outgoing == null || e.optInt("requestId",-1) != outgoing.optInt("requestId"))
                            return;
                        outgoing = null;
                        stopMic();
                        break;
                    case "whisper":
                        stopMic();
                        if (endingCall || whisper != null) { retry(); return; }
                        inviting = false;
                        route();
                        break;
                }
                break;
            default:
                return;
        }
        emit();
    }

    void command(JSONObject c) {
        String type = str(c,"type"), bus = str(c,"channel"), uid = str(c,"peer");
        boolean on = c.optBoolean("on");
        if ("picture".equals(type)) { if (ready) picture(c); return; }
        if ("show".equals(type) && "choose".equals(status)) { choose(str(c,"id")); return; }
        if (!ready) return;
        reason = "";
        switch (type) {
            case "audio":
                startAudio();
                break;
            case "talkAll":
            case "listenAll": {
                if (privateVoice() || whisper != null) return;
                boolean arming = "talkAll".equals(type);
                if (arming) stopMic();
                Set<String> selected = arming ? talk : listen;
                selected.clear();
                if (on) selected.addAll(channels);
                route();
                break;
            }
            case "listen":
            case "talk":
                if (!channels.contains(bus) || privateVoice()) return;
                boolean target = "talk".equals(type);
                if (target) stopMic();
                Set<String> list = target ? talk : listen;
                if (on) list.add(bus); else list.remove(bus);
                route();
                break;
            case "mic":
                if (!on) { mute(); return; }
                if (c.has("whisperTo")) {
                    quickStart(str(c,"whisperTo"),c.optBoolean("latch"));
                    break;
                }
                if (live || pending) return;
                if (!playing) reason = "Enable audio first.";
                else if (inviting || endingCall) reason = "Wait for the current call to finish connecting.";
                else if (whisper != null) {
                    if ("active".equals(callState()) && whisper.optLong("call") == c.optLong("call",-1))
                        beginMic(whisper.optLong("call"));
                    else reason = "Check your Whisper call before speaking.";
                } else if (c.optLong("call") != 0) reason = "Whisper ended. Your mic is off.";
                else if (talk.isEmpty()) reason = "Select a Talk channel first.";
                else if (c.optBoolean("priority") && !canPriority) reason = "Priority is unavailable.";
                else { pending = true; priority = c.optBoolean("priority"); route(); }
                break;
            case "program":
                if (privateVoice()) return;
                JSONArray source = feed(uid);
                if (!on) programs.remove(uid);
                else if (source != null && programs.size() < 32) programs.put(uid,source);
                else { reason = "Program source unavailable."; break; }
                route();
                break;
            case "receiveWhispers":
                if (!quickSupported || privateVoice()) return;
                receiveWhispers = on;
                if (!on) {
                    if (outgoing != null) stopMic();
                    incoming.clear();
                }
                route();
                break;
            case "ifb":
                if (privateVoice()) return;
                acceptIfb = on;
                if (!on) ifb = null;
                route();
                break;
            case "gain":
                double value = c.optDouble("value",-1);
                if (!Double.isFinite(value) || value < 0 || value > 1) return;
                if (bus.isEmpty()) programGain = (float)value;
                else if (channels.contains(bus)) volumes.put(bus,(float)value);
                mix(false);
                break;
            case "chat":
                if (!channels.contains(bus) || channel.equals(bus) || !chatPending.isEmpty()) return;
                chatPending = bus;
                send(obj("type","chat","channel",bus));
                break;
            case "message":
            case "direct":
                String text = str(c,"text").trim();
                if (text.isEmpty() || text.length() > 1000) { reason = "Use 1 to 1,000 characters."; break; }
                if ("message".equals(type)) {
                    if (!chatPending.isEmpty() || !channels.contains(channel) || (!bus.isEmpty() && !bus.equals(channel))) {
                        reason = "Check the channel before sending."; break;
                    }
                    send(obj("type","message","id",uuid(),"channel",channel,"text",text));
                } else {
                    if (member(contacts,peer) == null || (!uid.isEmpty() && !uid.equals(peer))) {
                        reason = "Check the recipient before sending."; break;
                    }
                    send(obj("type","direct","id",uuid(),"peer",peer,"text",text));
                }
                break;
            case "thread":
                if (!uid.isEmpty() && member(contacts,uid) == null) return;
                peer = uid;
                thread = new JSONArray();
                threadPending = !uid.isEmpty();
                if (threadPending) send(obj("type","thread","peer",peer));
                break;
            case "read":
                if (!peer.isEmpty() && thread.length() > 0 && (uid.isEmpty() || uid.equals(peer))) {
                    JSONObject last = thread.optJSONObject(thread.length()-1);
                    long seq = last.optLong("seq");
                    if (seq <= reads.getOrDefault(peer,0L)) return;
                    reads.put(peer,seq);
                    send(obj("type","read","peer",peer,"seq",seq));
                    send(obj("type","directory"));
                }
                return;
            case "whisper":
                String op = str(c,"op");
                if ("invite".equals(op)) {
                    if (!canWhisper || outgoing != null || !incoming.isEmpty()) {
                        reason = "Private call unavailable. Check access and active Whispers.";
                        break;
                    }
                    if (inviting || whisper != null || member(roster,uid) == null || !playing || ifb != null) {
                        reason = "Select an online crew member with audio enabled."; break;
                    }
                    stopMic();
                    route();
                    inviting = true;
                    mix(true);
                    send(obj("type","whisper","op","invite","peer",uid,"version",joinVersion));
                } else if (whisper != null && (!c.has("call") || c.optLong("call") == whisper.optLong("call"))) {
                    if ("accept".equals(op) && "incoming".equals(callState())) {
                        if (!playing) { reason = "Enable audio first."; break; }
                        stopMic();
                        inviting = true;
                        mix(true);
                        send(obj("type","whisper","op","accept","call",whisper.optLong("call")));
                    } else if ("decline".equals(op) || "end".equals(op)) finishWhisper();
                }
                break;
            case "confirmSignal":
                if (signal != null && (!c.has("code") || signal.optLong("code") == c.optLong("code"))) {
                    send(obj("type",type,"heard",c.optBoolean("heard"),"code",signal.optLong("code")));
                    signal = null;
                }
                break;
            case "department":
                String selected = str(c,"value");
                if (!Arrays.asList("Stage","Audio","Lighting","Camera","Video","Warehouse","Director").contains(selected)) return;
                if ("Director".equals(selected) && !Arrays.asList("planner","admin").contains(str(user,"role"))) return;
                department = selected;
                lastStation = 0;
                if (!pollBusy) pollBoard();
                break;
            case "ack":
                if (current == null || !current.optBoolean("canAck")
                        || !str(current,"sequence").equals(str(c,"sequence"))) return;
                api(obj("action","live","op","ack","show",show,"nonce",uuid(),"sequence",str(current,"sequence")),
                        (code,r) -> {
                            if (code == 200) updateBoard(r);
                            else { reason = "Cue changed or unavailable. Check the current call."; emit(); }
                        });
                break;
            default:
                return;
        }
        emit();
    }
}
