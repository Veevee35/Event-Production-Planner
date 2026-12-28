package com.tenthson.crew;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.graphics.*;
import android.net.Uri;
import android.os.*;
import android.view.*;
import android.webkit.*;
import java.io.*;
import java.util.*;
import org.json.*;

public final class MainActivity extends Activity implements CrewService.Observer {
    private static final String HOME = "https://appassets.androidplatform.net";
    private static final Set<String> FILES = new HashSet<>(Arrays.asList("index.html","crew.css","crew.js","monitor.css","monitor.js","jsQR.js","demo.js","AppIcon.png","licenses.txt"));
    private static final int CAMERA=1, VOICE=2, ALERTS=3, HEADSET=4;
    private CrewService service;
    private WebView web;
    private PermissionRequest scan;
    private boolean bound, resumed, loaded, requesting;
    private final ServiceConnection link = new ServiceConnection() {
        @Override public void onServiceConnected(ComponentName name, IBinder binder) {
            service=((CrewService.Local)binder).get();
            if (loaded) attach();
        }
        @Override public void onServiceDisconnected(ComponentName name) {
            service=null;
            js("crew.disconnected()");
        }
    };
    private void attach() {
        if (service!=null) service.observe(this);
        refresh();
    }
    private void js(String script) {
        if (loaded && web!=null) web.evaluateJavascript(script,null);
    }
    private void message(String text) { js("crew.notice("+JSONObject.quote(text)+")"); }
    private boolean has(String permission) { return checkSelfPermission(permission)==PackageManager.PERMISSION_GRANTED; }
    private void refresh() {
        if (!loaded) return;
        try {
            JSONObject p=new JSONObject();
            p.put("bound",service!=null).put("mic",has(Manifest.permission.RECORD_AUDIO));
            p.put("bluetooth",Build.VERSION.SDK_INT<31 || has(Manifest.permission.BLUETOOTH_CONNECT));
            p.put("alerts",getSystemService(NotificationManager.class).areNotificationsEnabled());
            p.put("battery",getSystemService(BatteryManager.class).getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY));
            js("crew.device("+p+")");
        } catch (JSONException ignored) { }
    }
    @Override public void picture(JSONObject frame) {
        if (resumed) js("CrewMonitor.picture("+frame.toString()+")");
    }
    @Override public void update(JSONObject snapshot) {
        js("crew.receive(JSON.parse("+JSONObject.quote(snapshot.toString())+"))");
    }
    private void request(int code,String permission) {
        if (requesting || !resumed) return;
        requesting=true;
        requestPermissions(new String[]{permission},code);
    }
    private void respond(PermissionRequest pending) {
        if (pending==null) return;
        if (resumed && has(Manifest.permission.CAMERA))
            pending.grant(new String[]{PermissionRequest.RESOURCE_VIDEO_CAPTURE});
        else pending.deny();
    }
    @Override public void onRequestPermissionsResult(int code,String[] permissions,int[] grants) {
        super.onRequestPermissionsResult(code,permissions,grants);
        requesting=false;
        boolean granted=grants.length>0 && grants[0]==PackageManager.PERMISSION_GRANTED;
        if (code==CAMERA) {
            if (granted && !resumed) return;
            PermissionRequest pending=scan;
            scan=null;
            respond(pending);
        } else if (!granted) message("Permission is off. You can change it in Settings > Apps > EPP Crew > Permissions.");
        else if (code==VOICE) message("Microphone ready. Hold Talk or tap Latch to speak.");
        else if (code==HEADSET) message("Headset access enabled. Reconnect the headset to refresh the route.");
        refresh();
    }
    private class CameraOnly extends WebChromeClient {
        @Override public void onPermissionRequest(PermissionRequest p) {
            if (!resumed || scan!=null || requesting || !HOME.equals(p.getOrigin().toString().replaceAll("/$",""))
                    || !Arrays.asList(p.getResources()).contains(PermissionRequest.RESOURCE_VIDEO_CAPTURE)) {
                p.deny(); return;
            }
            if (has(Manifest.permission.CAMERA)) respond(p);
            else { scan=p; request(CAMERA,Manifest.permission.CAMERA); }
        }
        @Override public void onPermissionRequestCanceled(PermissionRequest p) { if (p==scan) scan=null; }
    }
    private class LocalClient extends WebViewClient {
        @Override public boolean shouldOverrideUrlLoading(WebView v,WebResourceRequest r) { return true; }
        @Override public WebResourceResponse shouldInterceptRequest(WebView v,WebResourceRequest r) {
            Uri uri=r.getUrl();
            if ("https".equals(uri.getScheme()) && "appassets.androidplatform.net".equals(uri.getAuthority())) {
                String file=uri.getPath().substring(1);
                if (FILES.contains(file) && (!r.isForMainFrame() || file.equals("index.html"))) try {
                    String mime=file.endsWith(".js")?"application/javascript":file.endsWith(".css")?"text/css":
                        file.endsWith(".png")?"image/png":file.endsWith(".html")?"text/html":"text/plain";
                    return new WebResourceResponse(mime,"UTF-8",200,"OK",Collections.singletonMap("Cache-Control","no-store"),getAssets().open(file));
                } catch (IOException missing) { }
            } else if (!r.isForMainFrame() && "https".equals(uri.getScheme())) return null;
            return new WebResourceResponse("text/plain","UTF-8",403,"Blocked",Collections.emptyMap(),new ByteArrayInputStream(new byte[0]));
        }
        @Override public void onPageFinished(WebView v,String url) {
            if ((HOME+"/index.html").equals(url)) { loaded=true; attach(); }
        }
        @Override public boolean onRenderProcessGone(WebView v,RenderProcessGoneDetail detail) {
            if (service!=null) service.leave();
            loaded=false;
            finish();
            return true;
        }
    }
    // Only invoked by Paste pairing info in the bundled, foreground login page.
    // Never resolve content URIs or hand surrounding emails to the WebView.
    private void pastePairing() {
        String invite = "";
        if (hasWindowFocus() && (service==null || !service.connected())) {
            try {
                ClipData clip = getSystemService(ClipboardManager.class).getPrimaryClip();
                if (clip!=null && clip.getItemCount()==1) {
                    CharSequence raw = clip.getItemAt(0).getText();
                    if (raw!=null && raw.length()<=32768) {
                        String text = raw.toString();
                        int first = text.indexOf('{'), last = text.lastIndexOf('}');
                        if (first>=0 && last>first) invite = text.substring(first,last+1);
                    }
                }
            } catch (RuntimeException unavailable) { /* use the in-app paste fallback */ }
        }
        js("crew.pasted("+JSONObject.quote(invite)+")");
    }
    private final class Bridge {
        @JavascriptInterface public void send(String text) {
            if (text==null || text.length()>16384) return;
            runOnUiThread(() -> {
                if (web==null || !loaded || !(HOME+"/index.html").equals(web.getUrl())) return;
                try {
                    JSONObject cmd=new JSONObject(text);
                    String type=cmd.getString("type");
                    if ("leave".equals(type)) { if (service!=null) service.leave(); return; }
                    if ("mic".equals(type) && !cmd.optBoolean("on")) { if (service!=null) service.silence(); return; }
                    if (!resumed) return;
                    switch (type) {
                        case "refresh": refresh(); return;
                        case "pastePair": pastePairing(); return;
                        case "hide": moveTaskToBack(true); return;
                        case "keep":
                            if (cmd.optBoolean("on")) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                            else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                            return;
                        case "alerts":
                            if (Build.VERSION.SDK_INT>=33 && !has(Manifest.permission.POST_NOTIFICATIONS))
                                request(ALERTS,Manifest.permission.POST_NOTIFICATIONS);
                            else refresh();
                            return;
                        case "bluetooth":
                            if (Build.VERSION.SDK_INT>=31 && !has(Manifest.permission.BLUETOOTH_CONNECT))
                                request(HEADSET,Manifest.permission.BLUETOOTH_CONNECT);
                            return;
                        case "buzz": if (service!=null && service.connected()) service.vibrate(); return;
                        case "permission":
                        case "mic":
                            if (!has(Manifest.permission.RECORD_AUDIO)) {
                                request(VOICE,Manifest.permission.RECORD_AUDIO);
                                return;
                            }
                            if ("permission".equals(type)) { refresh(); return; }
                            break;
                    }
                    if (service==null) { message("Audio service is starting. Try again."); return; }
                    if ("join".equals(type)) {
                        try { service.join(cmd); }
                        catch (Exception invalid) { service.leave(); message("Pairing failed. Check the invitation, certificate and phone time."); }
                    } else service.dispatch(cmd);
                } catch (Exception invalid) {
                    if (service!=null) service.silence();
                    message("Command unavailable. Check your connection and permissions.");
                }
            });
        }
    }

    @SuppressLint("SetJavaScriptEnabled")
    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        android.widget.FrameLayout container=new android.widget.FrameLayout(this);
        container.setBackgroundColor(Color.rgb(10,16,26));
        if (Build.VERSION.SDK_INT>=30) {
            getWindow().setDecorFitsSystemWindows(false);
            container.setOnApplyWindowInsetsListener((v,ins)->{
                Insets i=ins.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()|WindowInsets.Type.ime());
                v.setPadding(i.left,i.top,i.right,i.bottom);
                return WindowInsets.CONSUMED;
            });
        }
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(0,this::onBackPressed);
        }
        web=new WebView(this);
        web.setBackgroundColor(Color.rgb(10,16,26));
        web.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        container.addView(web,new ViewGroup.LayoutParams(-1,-1));
        setContentView(container);
        WebSettings s=web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        s.setDomStorageEnabled(false);
        s.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
        s.setCacheMode(WebSettings.LOAD_NO_CACHE);
        s.setMediaPlaybackRequiresUserGesture(false);
        CookieManager.getInstance().setAcceptCookie(false);
        web.setWebViewClient(new LocalClient());
        web.setWebChromeClient(new CameraOnly());
        web.addJavascriptInterface(new Bridge(),"Epp");
        bound=bindService(new Intent(this,CrewService.class),link,Context.BIND_AUTO_CREATE);
        web.loadUrl(HOME+"/index.html");
    }
    @Override protected void onResume() {
        super.onResume();
        resumed=true;
        web.onResume();
        if (scan!=null && !requesting) { PermissionRequest p=scan; scan=null; respond(p); }
        refresh();
        js("crew.visibility(true)");
    }
    @Override protected void onPause() {
        resumed=false;
        if (service!=null) service.hidden();
        js("crew.visibility(false)");
        web.onPause();
        super.onPause();
    }
    @Override public void onBackPressed() {
        if (!loaded) { super.onBackPressed(); return; }
        js("crew.back()");
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (e.getKeyCode()==KeyEvent.KEYCODE_HEADSETHOOK && service!=null && service.connected()) {
            if (e.getAction()==KeyEvent.ACTION_UP) service.silence();
            else if (e.getAction()==KeyEvent.ACTION_DOWN && e.getRepeatCount()==0 && resumed)
                service.headsetDown();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }
    @Override protected void onDestroy() {
        loaded=false;
        if (service!=null) { service.detach(this); if (isFinishing()) service.leave(); }
        if (bound) unbindService(link);
        if (scan!=null) { scan.deny(); scan=null; }
        web.removeJavascriptInterface("Epp");
        ((ViewGroup)web.getParent()).removeView(web);
        web.destroy();
        web=null;
        super.onDestroy();
    }
}
